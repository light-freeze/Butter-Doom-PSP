//
// DoomPSP native video: draws Doom's 8-bit frame with the GPU.
// See psp_video.h.
//
// Per frame: the 320x200 8-bit frame is copied into VRAM by the GPU's DMA
// (sceGuCopyImage), then drawn as a T8 texture with the palette as its CLUT,
// in vertical strips 32 texels wide. Sampling an unswizzled texture straight
// from main RAM across the whole width thrashed the GPU's small texture
// cache: one 363x272 sprite took ~7.6 ms on a PSP-1001.
//
// Native widescreen adds a second layer under the 2D frame: the 3D view,
// rendered at the full 480x272 into its own 8-bit buffer and drawn 1:1. The
// 2D frame then uses a second CLUT in which the transparent index has alpha
// 0, and is alpha-blended on top. Beside the 4:3 2D picture, the screen
// sides can be filled with the border flat (next to the status bar).
//

#ifdef __PSP__

#include <malloc.h>
#include <stdio.h>
#include <string.h>

#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <pspkernel.h>
#include <sys/stat.h>

#include "psp_hud.h"
#include "psp_launcher.h"
#include "psp_video.h"

#define FRAME_W     320
#define FRAME_H     200

#define SCREEN_W    480
#define SCREEN_H    272
#define BUF_W       512     // VRAM line stride in pixels

// VRAM: two 32-bit framebuffers (2 x 512 x 272 x 4 = 1.1 MB of the 2 MB),
// then the 64000-byte copy of the 2D frame, then the 3D layer (up to
// 480 x 272 = 130560 bytes), then a copy of the outgoing screen for the
// melt wipe (512 x 272 x 4 = 557056 bytes), then the second 3D layer
// (rendering into VRAM: the CPU draws one while the GPU shows the other;
// 1.99 MB in all).
#define FB_BYTES        (BUF_W * SCREEN_H * 4)
#define TEX_OFFSET      (2 * FB_BYTES)
#define TEX3D_OFFSET    (TEX_OFFSET + FRAME_W * FRAME_H)
#define MELT_OFFSET     (TEX3D_OFFSET + SCREEN_W * SCREEN_H)
#define TEX3D_B_OFFSET  (MELT_OFFSET + BUF_W * SCREEN_H * 4)

// Melt wipe columns: 320/2 classic columns are 2.27 pixels wide on screen,
// so the 480-pixel screen gets 212 of the same width.
#define MELT_COLS   212

// Width in texels of each strip a layer is drawn in.
#define SLICE_W     32

#define FLAT_SIZE   64

typedef struct
{
    float u, v;
    float x, y, z;
} vertex_t;

// The melt alone needs 212 sprites' worth of vertices from the list.
// Two lists: a frame's list may still be running on the GPU while the next
// frame is drawn and its list built (see Present). gu_list is the one the
// next list is built in.
static unsigned int __attribute__((aligned(16))) gu_lists[2][16384];
static int list_index;
#define gu_list (gu_lists[list_index])

// The palette as set by Doom, and the copies each list loads from (so a
// palette change can't reach a frame the GPU is still drawing).
static unsigned int __attribute__((aligned(16))) clut[256];
static unsigned int __attribute__((aligned(16))) clut2d[256];
static unsigned int __attribute__((aligned(16))) clut_gpu[2][256];
static unsigned int __attribute__((aligned(16))) clut2d_gpu[2][256];

// A frame's list has been submitted and the GPU may still be drawing it.
// The swap thread waits for the GPU and swaps the buffers as soon as it is
// done; Present (and anything else that sends the GPU a list) first waits
// for that (CompletePending).
static int gpu_pending;
static SceUID swap_thread = -1, sema_submitted = -1, sema_swapped = -1;
static volatile int swap_quit;
static void StartSwapThread(void);
static unsigned char __attribute__((aligned(16))) side_flat[FLAT_SIZE * FLAT_SIZE];

static unsigned char *frame;
static void *vram_tex;
static int dest_x, dest_y, dest_w, dest_h;
static int filter;
static unsigned int last_swap_vcount;
static int initialized;

// Native widescreen layers.
static unsigned char *layer3d;      // NULL: classic mode
static int layer3d_w, layer3d_h;
// The 3D layer's VRAM texture(s). Rendering into VRAM, there are two: the
// CPU renders into vram_tex3d_buf[tex3d_cpu] while the GPU may still be
// reading the other one, tex3d_shown, the last one rendered. They only
// trade places after a frame in which a new 3D view was rendered
// (layer3d_fresh): the melt wipe presents many frames without one, and
// flipping for those showed an old view every other frame.
static void *vram_tex3d_buf[2];
static int tex3d_cpu, tex3d_shown;
static int layer3d_fresh;
#define vram_tex3d (vram_tex3d_buf[tex3d_cpu])
static int layer3d_in_vram;         // layer3d is vram_tex3d (uncached)
static int transparent_index = -1;
static int show3d;
static int side_row = -1;           // 2D row the side fill starts at, -1: none
static int have_side_flat;

// Melt wipe (native widescreen): per column, how far (in classic 200-row
// units) the outgoing screen has slid down; negative = not started yet.
static int melt_active;
static int melt_y[MELT_COLS];
static unsigned int melt_rng = 1;

// Which VRAM buffer the GPU draws into next: 0 or FB_BYTES. sceGuSwapBuffers
// swaps them; we track it to re-send the draw buffer every frame.
static unsigned int draw_offset;

// GE command 0xD2 (FPF) holds the framebuffer pixel format.
#define GE_CMD_FRAMEBUF_PIXEL_FORMAT 0xD2

// Last pixel formats reported by CheckState, to log only on changes.
static int logged_ge_format = GU_PSM_8888;
static int logged_disp_format = PSP_DISPLAY_PIXEL_FORMAT_8888;
static unsigned int frame_count;

// Log when the GPU's or the display's pixel format is not what we set.
// The GPU's format register is only set at init by pspsdk; on hardware it
// read 565 at frame 0 although init set 8888 (two half-size, purple copies
// of the picture for a whole run). Present() re-sends it every frame; this
// tells us whether, and when, something outside our code changes it.
static void CheckState(void)
{
    int ge_format = sceGeGetCmd(GE_CMD_FRAMEBUF_PIXEL_FORMAT) & 0x3;
    void *top;
    int width, disp_format;
    static int lines_logged;

    sceDisplayGetFrameBuf(&top, &width, &disp_format, 0);

    if ((ge_format != logged_ge_format || disp_format != logged_disp_format)
     && lines_logged < 20)
    {
        ++lines_logged;
        printf("Video: frame %u: GPU framebuffer format %d, display format "
               "%d (we use %d / %d)%s\n", frame_count, ge_format,
               disp_format, GU_PSM_8888, PSP_DISPLAY_PIXEL_FORMAT_8888,
               ge_format == GU_PSM_8888
                 && disp_format == PSP_DISPLAY_PIXEL_FORMAT_8888
                   ? "" : " - changed outside our code, restoring");
        logged_ge_format = ge_format;
        logged_disp_format = disp_format;
    }
}

unsigned char *PSPVideo_Init(int x, int y, int w, int h, int linear)
{
    // DMA source rows must be 16-byte aligned; 64 keeps whole cache lines.
    frame = memalign(64, FRAME_W * FRAME_H);
    if (frame == NULL)
    {
        return NULL;
    }
    memset(frame, 0, FRAME_W * FRAME_H);
    memset(clut, 0, sizeof(clut));
    memset(clut2d, 0, sizeof(clut2d));

    vram_tex = (unsigned char *) sceGeEdramGetAddr() + TEX_OFFSET;
    vram_tex3d_buf[0] = (unsigned char *) sceGeEdramGetAddr() + TEX3D_OFFSET;
    vram_tex3d_buf[1] = (unsigned char *) sceGeEdramGetAddr() + TEX3D_B_OFFSET;
    tex3d_cpu = 0;

    dest_x = x;
    dest_y = y;
    dest_w = w;
    dest_h = h;
    filter = linear ? GU_LINEAR : GU_NEAREST;

    sceGuInit();
    guSwapBuffersBehaviour(PSP_DISPLAY_SETBUF_NEXTFRAME);
    sceGuStart(GU_DIRECT, gu_list);
    sceGuDrawBuffer(GU_PSM_8888, (void *) 0, BUF_W);
    sceGuDispBuffer(SCREEN_W, SCREEN_H, (void *) FB_BYTES, BUF_W);
    sceGuOffset(2048 - SCREEN_W / 2, 2048 - SCREEN_H / 2);
    sceGuViewport(2048, 2048, SCREEN_W, SCREEN_H);
    sceGuScissor(0, 0, SCREEN_W, SCREEN_H);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_BLEND);
    sceGuDisable(GU_CULL_FACE);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuClearColor(0xFF000000);
    sceGuClear(GU_COLOR_BUFFER_BIT);
    sceGuFinish();
    sceGuSync(0, 0);

    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);
    last_swap_vcount = sceDisplayGetVcount();
    draw_offset = 0;

    StartSwapThread();

    initialized = 1;
    return frame;
}

unsigned char *PSPVideo_VramRenderBuffer(void)
{
    // 0x40000000: the uncached view of the same memory. CPU writes go
    // straight out (no cache line fetched per pixel, nothing to write back)
    // and the GPU sees them without a copy. Which of the two buffers this
    // is changes after each Present that showed the 3D layer.
    return (unsigned char *) vram_tex3d + 0x40000000;
}

void PSPVideo_SetRenderLayer(unsigned char *buf, int w, int h,
                             int transparent)
{
    layer3d_in_vram = buf == PSPVideo_VramRenderBuffer();
    layer3d = buf;
    if (layer3d_in_vram)
    {
        // Both buffers start black.
        memset((unsigned char *) vram_tex3d_buf[0] + 0x40000000, 0, w * h);
        memset((unsigned char *) vram_tex3d_buf[1] + 0x40000000, 0, w * h);
    }
    layer3d_w = w;
    layer3d_h = h;
    transparent_index = transparent;
    clut2d[transparent_index] = 0;
}

void PSPVideo_SetLayers(int show, int row)
{
    show3d = show;
    layer3d_fresh = show;
    side_row = row;
}

void PSPVideo_SetSideFlat(const unsigned char *flat)
{
    if (flat != NULL)
    {
        memcpy(side_flat, flat, sizeof(side_flat));
        have_side_flat = 1;
    }
}

// The panel: set during the frame into panel_next, copied into panel_flat
// (which the GPU reads) by Present once the previous list is done.
static unsigned char __attribute__((aligned(16))) panel_flat[FLAT_SIZE * FLAT_SIZE];
static unsigned char panel_next[FLAT_SIZE * FLAT_SIZE];
static int panel_width;

void PSPVideo_SetPanel(const unsigned char *flat, int width)
{
    memcpy(panel_next, flat, sizeof(panel_next));
    panel_width = width;
}

// The side label, the same way: label_next during the frame, label_pix
// (read by the GPU) once the previous list is done.
static unsigned char __attribute__((aligned(16)))
    label_pix[PSPVIDEO_LABEL_W * PSPVIDEO_LABEL_H];
static unsigned char label_next[PSPVIDEO_LABEL_W * PSPVIDEO_LABEL_H];
static int label_w, label_h, label_right, label_gap, label_bottom_gap;
static int label_set, label_shown;

void PSPVideo_SetSideLabel(const unsigned char *pix, int w, int h, int right,
                           int gap, int bottom_gap, int transparent)
{
    int y;

    if (w <= 0 || h <= 0 || w > PSPVIDEO_LABEL_W || h > PSPVIDEO_LABEL_H)
    {
        return;
    }
    // Classic mode has no 2D transparency (its 2D layer uses the plain
    // CLUT), so the 2D CLUT is free to take the label's.
    if (transparent_index < 0)
    {
        transparent_index = transparent;
        clut2d[transparent_index] = 0;
    }
    memset(label_next, transparent_index, sizeof(label_next));
    for (y = 0; y < h; ++y)
    {
        memcpy(label_next + y * PSPVIDEO_LABEL_W, pix + y * w, w);
    }
    label_w = w;
    label_h = h;
    label_right = right;
    label_gap = gap;
    label_bottom_gap = bottom_gap;
    label_set = 1;
}

// Draw the label (its pixels already in label_pix) with the 2D CLUT.
static void DrawLabel(void)
{
    vertex_t *v = sceGuGetMemory(2 * sizeof(vertex_t));
    float sw = (float) label_w * dest_w / FRAME_W;
    float sh = (float) label_h * dest_h / FRAME_H;
    float x = label_right ? dest_x + dest_w + label_gap
                          : dest_x - label_gap - sw;
    float y = dest_y + dest_h - label_bottom_gap - sh;

    if (x < 0.0f)
    {
        x = 0.0f;
    }
    if (x + sw > SCREEN_W)
    {
        x = SCREEN_W - sw;
    }

    sceGuClutLoad(256 / 8, clut2d_gpu[list_index]);
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGBA);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuTexMode(GU_PSM_T8, 0, 0, 0);
    sceGuTexImage(0, PSPVIDEO_LABEL_W, PSPVIDEO_LABEL_H, PSPVIDEO_LABEL_W,
                  label_pix);
    sceGuTexFilter(filter, filter);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuTexFlush();

    v[0].u = 0.0f;
    v[0].v = 0.0f;
    v[0].x = x;
    v[0].y = y;
    v[0].z = 0.0f;
    v[1].u = (float) label_w;
    v[1].v = (float) label_h;
    v[1].x = x + sw;
    v[1].y = y + sh;
    v[1].z = 0.0f;
    sceGuDrawArray(GU_SPRITES,
                   GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                   2, 0, v);
    sceGuDisable(GU_BLEND);
}

// The HUD's pictures, the same way as the label: hud_next is drawn into
// during the frame, hud_pix is what the GPU reads.
#define HUD_TEX_H       64
#define HUD_SIDE_GAP    8       // screen pixels from the screen's edges
#define HUD_BOTTOM_GAP  6
static unsigned char __attribute__((aligned(16)))
    hud_pix[2][PSP_HUD_STRIDE * HUD_TEX_H];
static unsigned char hud_next[2][PSP_HUD_STRIDE * PSP_HUD_H];
static int hud_changed, hud_shown;

unsigned char *PSPVideo_HudPicture(int side)
{
    hud_changed = 1;
    return hud_next[side];
}

void PSPVideo_ShowHud(int show)
{
    hud_shown = show;
}

// With the 2D layer's state (its CLUT and blending) set.
static void DrawHud(void)
{
    float sw = (float) PSP_HUD_W * dest_w / FRAME_W;
    float sh = (float) PSP_HUD_H * dest_h / FRAME_H;
    int side;

    for (side = 0; side < 2; ++side)
    {
        vertex_t *v = sceGuGetMemory(2 * sizeof(vertex_t));
        float x = side == 0 ? HUD_SIDE_GAP : SCREEN_W - HUD_SIDE_GAP - sw;
        float y = SCREEN_H - HUD_BOTTOM_GAP - sh;

        sceGuTexImage(0, PSP_HUD_STRIDE, HUD_TEX_H, PSP_HUD_STRIDE,
                      hud_pix[side]);
        sceGuTexFilter(filter, filter);
        sceGuTexWrap(GU_CLAMP, GU_CLAMP);
        sceGuTexFlush();

        v[0].u = 0.0f;
        v[0].v = 0.0f;
        v[0].x = x;
        v[0].y = y;
        v[0].z = 0.0f;
        v[1].u = (float) PSP_HUD_W;
        v[1].v = (float) PSP_HUD_H;
        v[1].x = x + sw;
        v[1].y = y + sh;
        v[1].z = 0.0f;
        sceGuDrawArray(GU_SPRITES,
                       GU_TEXTURE_32BITF | GU_VERTEX_32BITF
                         | GU_TRANSFORM_2D, 2, 0, v);
    }
}

// The submitted frame is drawn: show it from the next vertical blank
// (PSP_DISPLAY_SETBUF_NEXTFRAME, set at init; pspsdk's default swaps at
// once, mid-scan, which tears).
static void FinishFrame(void)
{
    sceGuSwapBuffers();
    last_swap_vcount = sceDisplayGetVcount();
    draw_offset = draw_offset == 0 ? FB_BYTES : 0;
}

// Waits for each submitted frame and swaps as soon as the GPU is done, so
// the swap catches the next vertical blank even while the game thread is
// busy. Only the game thread builds GU lists, and only after
// CompletePending, so the two never touch pspsdk's GU state at once.
static int SwapThread(SceSize args, void *argp)
{
    for (;;)
    {
        sceKernelWaitSema(sema_submitted, 1, NULL);
        if (swap_quit)
        {
            break;
        }
        sceGuSync(GU_SYNC_FINISH, GU_SYNC_WAIT);
        FinishFrame();
        sceKernelSignalSema(sema_swapped, 1);
    }
    return 0;
}

static void StartSwapThread(void)
{
    sema_submitted = sceKernelCreateSema("VideoSubmitted", 0, 0, 1, NULL);
    sema_swapped = sceKernelCreateSema("VideoSwapped", 0, 0, 1, NULL);
    // Above the game thread (0x20) and the audio threads (0x11-0x12 are
    // higher still): it only wakes to swap.
    swap_thread = sceKernelCreateThread("VideoSwap", SwapThread, 0x14,
                                        0x1000, PSP_THREAD_ATTR_USER, NULL);
    if (sema_submitted < 0 || sema_swapped < 0 || swap_thread < 0
     || sceKernelStartThread(swap_thread, 0, NULL) < 0)
    {
        printf("Video: no swap thread, the CPU waits for the GPU each "
               "frame\n");
        swap_thread = -1;
    }
}

// Wait until the submitted frame is drawn and swapped (normally long done).
static void CompletePending(void)
{
    if (!gpu_pending)
    {
        return;
    }

    sceKernelWaitSema(sema_swapped, 1, NULL);
    gpu_pending = 0;
}

static int MeltRandom(void)
{
    melt_rng = melt_rng * 1103515245u + 12345u;
    return (melt_rng >> 16) & 0x7FFF;
}

// Same column pattern as f_wipe.c's wipe_initMelt, over 212 columns.
void PSPVideo_MeltStart(void)
{
    unsigned char *base = sceGeEdramGetAddr();
    unsigned int shown = draw_offset == 0 ? FB_BYTES : 0;
    int i;

    if (!initialized)
    {
        return;
    }

    // The last presented frame must be complete and shown.
    CompletePending();

    // The last presented frame is the outgoing screen: copy it (VRAM to
    // VRAM) before the incoming one is drawn over it.
    sceGuStart(GU_DIRECT, gu_list);
    sceGuCopyImage(GU_PSM_8888, 0, 0, SCREEN_W, SCREEN_H, BUF_W,
                   base + shown, 0, 0, BUF_W, base + MELT_OFFSET);
    sceGuTexSync();
    sceGuFinish();
    sceGuSync(0, 0);

    melt_y[0] = -(MeltRandom() % 16);
    for (i = 1; i < MELT_COLS; ++i)
    {
        melt_y[i] = melt_y[i - 1] + (MeltRandom() % 3) - 1;
        if (melt_y[i] > 0)
        {
            melt_y[i] = 0;
        }
        else if (melt_y[i] == -16)
        {
            melt_y[i] = -15;
        }
    }

    melt_active = 1;
}

// Same motion as f_wipe.c's wipe_doMelt. Returns 1 when the wipe is done.
int PSPVideo_MeltStep(int tics)
{
    int done = 1;
    int i;

    while (tics-- > 0)
    {
        for (i = 0; i < MELT_COLS; ++i)
        {
            if (melt_y[i] < 0)
            {
                ++melt_y[i];
                done = 0;
            }
            else if (melt_y[i] < FRAME_H)
            {
                int dy = melt_y[i] < 16 ? melt_y[i] + 1 : 8;

                if (melt_y[i] + dy >= FRAME_H)
                {
                    dy = FRAME_H - melt_y[i];
                }
                melt_y[i] += dy;
                done = 0;
            }
        }
    }

    if (done)
    {
        melt_active = 0;
    }

    return done;
}

// Draw the outgoing screen's columns slid down by their melt offsets.
static void DrawMelt(void)
{
    vertex_t *v = sceGuGetMemory(MELT_COLS * 2 * sizeof(vertex_t));
    float sy = (float) dest_h / FRAME_H;
    int n = 0;
    int i;

    sceGuDisable(GU_BLEND);
    sceGuTexMode(GU_PSM_8888, 0, 0, 0);
    sceGuTexImage(0, 512, 512, BUF_W,
                  (unsigned char *) sceGeEdramGetAddr() + MELT_OFFSET);
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuTexFlush();

    for (i = 0; i < MELT_COLS; ++i)
    {
        float shift = melt_y[i] > 0 ? melt_y[i] * sy : 0.0f;
        float x0 = (float) (i * SCREEN_W / MELT_COLS);
        float x1 = (float) ((i + 1) * SCREEN_W / MELT_COLS);

        if (shift >= SCREEN_H)
        {
            continue;
        }

        v[n].u = x0;
        v[n].v = 0.0f;
        v[n].x = x0;
        v[n].y = shift;
        v[n].z = 0.0f;
        v[n + 1].u = x1;
        v[n + 1].v = SCREEN_H - shift;
        v[n + 1].x = x1;
        v[n + 1].y = (float) SCREEN_H;
        v[n + 1].z = 0.0f;
        n += 2;
    }

    if (n > 0)
    {
        sceGuDrawArray(GU_SPRITES,
                       GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                       n, 0, v);
    }
}

void PSPVideo_SetPalette(const SDL_Color *palette)
{
    int i;

    // GU_PSM_8888 CLUT entries are 0xAABBGGRR.
    for (i = 0; i < 256; ++i)
    {
        clut[i] = 0xFF000000u
                | ((unsigned int) palette[i].b << 16)
                | ((unsigned int) palette[i].g << 8)
                | (unsigned int) palette[i].r;
        clut2d[i] = clut[i];
    }

    // Fully transparent black: with linear filtering, edges next to it
    // fade instead of picking up a colour.
    if (transparent_index >= 0)
    {
        clut2d[transparent_index] = 0;
    }
}

// Draw a w x h T8 texture (already set up) to the screen rectangle
// (x, y, sw, sh) in strips of SLICE_W texels.
static void DrawStrips(int w, int h, float x, float y, float sw, float sh)
{
    int slices = (w + SLICE_W - 1) / SLICE_W;
    vertex_t *v = sceGuGetMemory(slices * 2 * sizeof(vertex_t));
    int i;

    for (i = 0; i < slices; ++i)
    {
        vertex_t *s = &v[i * 2];
        float u0 = (float) (i * SLICE_W);
        float u1 = (float) ((i + 1) * SLICE_W < w ? (i + 1) * SLICE_W : w);

        s[0].u = u0;
        s[0].v = 0.0f;
        s[0].x = x + u0 * sw / w;
        s[0].y = y;
        s[0].z = 0.0f;
        s[1].u = u1;
        s[1].v = (float) h;
        s[1].x = x + u1 * sw / w;
        s[1].y = y + sh;
        s[1].z = 0.0f;
    }

    sceGuDrawArray(GU_SPRITES,
                   GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                   slices * 2, 0, v);
}

// Tile the border flat over the screen rectangle (x0, y0)-(x1, y1), scaled
// like the 2D picture and aligned with its tiling.
static void DrawSideFill(float x0, float y0, float x1, float y1)
{
    vertex_t *v;
    float sx = (float) dest_w / FRAME_W;
    float sy = (float) dest_h / FRAME_H;
    // Keep texture coordinates positive: the pattern repeats every 64.
    float bias = 8.0f * FLAT_SIZE;

    if (x1 <= x0 || y1 <= y0)
    {
        return;
    }

    v = sceGuGetMemory(2 * sizeof(vertex_t));
    v[0].u = (x0 - dest_x) / sx + bias;
    v[0].v = (y0 - dest_y) / sy + bias;
    v[0].x = x0;
    v[0].y = y0;
    v[0].z = 0.0f;
    v[1].u = (x1 - dest_x) / sx + bias;
    v[1].v = (y1 - dest_y) / sy + bias;
    v[1].x = x1;
    v[1].y = y1;
    v[1].z = 0.0f;
    sceGuDrawArray(GU_SPRITES,
                   GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                   2, 0, v);
}

// The panel band either side of the 4:3 picture (the main palette's CLUT
// must be loaded, texture function REPLACE).
static void DrawPanel(void)
{
    sceGuTexImage(0, FLAT_SIZE, FLAT_SIZE, FLAT_SIZE, panel_flat);
    sceGuTexFilter(filter, filter);
    sceGuTexWrap(GU_REPEAT, GU_REPEAT);
    sceGuTexFlush();
    DrawSideFill((float) (dest_x - panel_width), (float) dest_y,
                 (float) dest_x, (float) (dest_y + dest_h));
    DrawSideFill((float) (dest_x + dest_w), (float) dest_y,
                 (float) (dest_x + dest_w + panel_width),
                 (float) (dest_y + dest_h));
}

static void PresentFrame(void (*overlay)(void));

void PSPVideo_Present(void)
{
    PresentFrame(NULL);
}

int PSPVideo_Active(void)
{
    return initialized;
}

int PSPVideo_PresentOverlay(void (*overlay)(void))
{
    if (!initialized)
    {
        return 0;
    }
    PresentFrame(overlay);
    return 1;
}

static void PresentFrame(void (*overlay)(void))
{
    int native = layer3d != NULL;

    if (!initialized)
    {
        return;
    }

    // The previous frame: normally Poll has already shown it; if not, wait
    // for the GPU now.
    CompletePending();

    // The GPU is idle now: the panel for this frame can be put in place.
    if (panel_width > 0)
    {
        memcpy(panel_flat, panel_next, sizeof(panel_flat));
        sceKernelDcacheWritebackRange(panel_flat, sizeof(panel_flat));
    }
    label_shown = label_set;
    if (label_shown)
    {
        memcpy(label_pix, label_next, sizeof(label_pix));
        sceKernelDcacheWritebackRange(label_pix, sizeof(label_pix));
    }
    if (hud_changed)
    {
        int side;

        for (side = 0; side < 2; ++side)
        {
            // The texture's rows below the picture stay transparent (a
            // filtered bottom row may touch the first).
            memset(hud_pix[side], transparent_index, sizeof(hud_pix[side]));
            memcpy(hud_pix[side], hud_next[side], sizeof(hud_next[side]));
        }
        sceKernelDcacheWritebackRange(hud_pix, sizeof(hud_pix));
        hud_changed = 0;
    }


    // This list's own copy of the palette.
    memcpy(clut_gpu[list_index], clut, sizeof(clut));
    memcpy(clut2d_gpu[list_index], clut2d, sizeof(clut2d));

    // The GPU reads the frames and CLUTs from main memory, not the CPU cache.
    sceKernelDcacheWritebackRange(frame, FRAME_W * FRAME_H);
    sceKernelDcacheWritebackRange(clut_gpu[list_index], sizeof(clut));
    if (native || label_shown)
    {
        sceKernelDcacheWritebackRange(clut2d_gpu[list_index], sizeof(clut2d));
    }
    if (native)
    {
        sceKernelDcacheWritebackRange(side_flat, sizeof(side_flat));
        if (show3d && !layer3d_in_vram)
        {
            sceKernelDcacheWritebackRange(layer3d, layer3d_w * layer3d_h);
        }
    }


    // Swaps take effect at the next vertical blank. If the last one hasn't
    // happened yet, the buffer we're about to draw into is still on screen.
    if (sceDisplayGetVcount() == last_swap_vcount)
    {
        sceDisplayWaitVblankStart();
    }


    CheckState();
    ++frame_count;

    // First a short list that copies the frames into VRAM, waited for:
    // Doom draws its next 2D frame (and, rendering into main RAM, the next
    // 3D view) into the buffers copied here as soon as Present returns.
    sceGuStart(GU_DIRECT, gu_list);

    // Copy the frames into VRAM as 16-bit "pixels" (same bytes, half width).
    sceGuCopyImage(GU_PSM_4444, 0, 0, FRAME_W / 2, FRAME_H, FRAME_W / 2,
                   frame, 0, 0, FRAME_W / 2, vram_tex);
    if (native && show3d && !layer3d_in_vram)
    {
        sceGuCopyImage(GU_PSM_4444, 0, 0, layer3d_w / 2, layer3d_h,
                       layer3d_w / 2, layer3d, 0, 0, layer3d_w / 2,
                       vram_tex3d);
    }
    sceGuTexSync();
    sceGuFinish();
    sceGuSync(GU_SYNC_FINISH, GU_SYNC_WAIT);

    // Then the drawing, which the GPU does while Doom works on the next
    // frame.
    sceGuStart(GU_DIRECT, gu_list);

    // Re-send all drawing state each frame instead of trusting what was set
    // at init: the GPU's registers can be changed between our frames.
    sceGuDrawBufferList(GU_PSM_8888, (void *) draw_offset, BUF_W);
    sceGuOffset(2048 - SCREEN_W / 2, 2048 - SCREEN_H / 2);
    sceGuViewport(2048, 2048, SCREEN_W, SCREEN_H);
    sceGuScissor(0, 0, SCREEN_W, SCREEN_H);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_BLEND);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuDisable(GU_STENCIL_TEST);
    sceGuDisable(GU_CULL_FACE);
    sceGuDisable(GU_COLOR_LOGIC_OP);
    sceGuDisable(GU_FOG);
    sceGuDisable(GU_LIGHTING);
    sceGuEnable(GU_TEXTURE_2D);

    sceGuClearColor(0xFF000000);
    sceGuClear(GU_COLOR_BUFFER_BIT);

    sceGuTexMode(GU_PSM_T8, 0, 0, 0);
    sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);

    if (native)
    {
        sceGuClutLoad(256 / 8, clut_gpu[list_index]);
        sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);

        // The 3D view, 1:1 over the whole screen.
        if (show3d)
        {
            sceGuTexImage(0, 512, 512, layer3d_w,
                          layer3d_in_vram
                            ? vram_tex3d_buf[layer3d_fresh ? tex3d_cpu
                                                           : tex3d_shown]
                            : vram_tex3d);
            sceGuTexFilter(GU_NEAREST, GU_NEAREST);
            sceGuTexWrap(GU_CLAMP, GU_CLAMP);
            sceGuTexFlush();
            DrawStrips(layer3d_w, layer3d_h, 0.0f, 0.0f,
                       (float) layer3d_w, (float) layer3d_h);
        }

        // The border flat beside the 4:3 picture.
        if (side_row >= 0 && have_side_flat)
        {
            float top = dest_y + (float) side_row * dest_h / FRAME_H;

            sceGuTexImage(0, FLAT_SIZE, FLAT_SIZE, FLAT_SIZE, side_flat);
            sceGuTexFilter(filter, filter);
            sceGuTexWrap(GU_REPEAT, GU_REPEAT);
            sceGuTexFlush();
            DrawSideFill(0.0f, top, (float) dest_x, (float) SCREEN_H);
            DrawSideFill((float) (dest_x + dest_w), top, (float) SCREEN_W,
                         (float) SCREEN_H);
        }
        if (panel_width > 0)
        {
            DrawPanel();
        }

        // The 2D layer on top, with the transparent index see-through.
        sceGuClutLoad(256 / 8, clut2d_gpu[list_index]);
        sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGBA);
        sceGuEnable(GU_BLEND);
        sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
        if (hud_shown)
        {
            DrawHud();
        }
    }
    else
    {
        sceGuClutLoad(256 / 8, clut_gpu[list_index]);
        sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
        if (panel_width > 0)
        {
            DrawPanel();
        }
    }

    // A 512x256 texture whose rows are 320 bytes apart; only the top-left
    // 320x200 is sampled.
    sceGuTexImage(0, 512, 256, FRAME_W, vram_tex);
    sceGuTexFilter(filter, filter);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuTexFlush();   // same address every frame: drop cached texels
    DrawStrips(FRAME_W, FRAME_H, (float) dest_x, (float) dest_y,
               (float) dest_w, (float) dest_h);

    sceGuDisable(GU_BLEND);

    if (melt_active)
    {
        DrawMelt();
    }

    if (label_shown)
    {
        DrawLabel();
    }

    sceGuFinish();


    // No wait here: the GPU draws while Doom goes on, and the swap thread
    // shows the frame when it is done. The next list is built in the other
    // buffer, and the next 3D view is rendered into the other VRAM texture
    // (this one is read by the list just sent).
    list_index ^= 1;
    if (native && show3d && layer3d_in_vram && layer3d_fresh)
    {
        tex3d_shown = tex3d_cpu;
        tex3d_cpu ^= 1;
        layer3d = PSPVideo_VramRenderBuffer();
    }
    layer3d_fresh = 0;
    panel_width = 0;            // set again by the next frame that wants it
    label_set = 0;

    if (overlay != NULL)
    {
        // A system dialog (on-screen keyboard) draws over this frame: our
        // drawing first, then the dialog's, then show both, as the pspsdk
        // utility samples do.
        sceGuSync(GU_SYNC_FINISH, GU_SYNC_WAIT);
        overlay();
        sceDisplayWaitVblankStart();
        FinishFrame();
    }
    else if (swap_thread >= 0)
    {
        gpu_pending = 1;
        sceKernelSignalSema(sema_submitted, 1);
    }
    else
    {
        sceGuSync(GU_SYNC_FINISH, GU_SYNC_WAIT);
        FinishFrame();
    }

}

// Screenshots: screenshots/<name>_NNNN.bmp beside the EBOOT, numbered on
// from the last one there.
#define SHOT_ROWS   16      // rows written at a time

const char *PSPVideo_SaveScreen(const unsigned int *front, const char *name,
                                int *next)
{
    static char path[96];
    static unsigned char rows[SHOT_ROWS * SCREEN_W * 3];
    unsigned char header[54];
    unsigned int data_bytes = SCREEN_W * SCREEN_H * 3;
    struct stat st;
    FILE *f;
    int x, y, n;

    mkdir("screenshots", 0777);
    for (; *next < 10000; ++*next)
    {
        snprintf(path, sizeof(path), "screenshots/%s_%04d.bmp", name, *next);
        if (stat(path, &st) != 0)
        {
            break;
        }
    }
    f = *next < 10000 ? fopen(path, "wb") : NULL;
    if (f == NULL)
    {
        printf("Screenshot: can't create %s\n", path);
        return NULL;
    }

    // A 24-bit BMP: rows from the bottom up, blue-green-red.
    memset(header, 0, sizeof(header));
    header[0] = 'B';
    header[1] = 'M';
#define PUT32(at, v) (header[at] = (v) & 0xFF, header[(at) + 1] = ((v) >> 8) & 0xFF, \
                      header[(at) + 2] = ((v) >> 16) & 0xFF, header[(at) + 3] = (v) >> 24)
    PUT32(2, sizeof(header) + data_bytes);
    PUT32(10, sizeof(header));
    PUT32(14, 40);
    PUT32(18, SCREEN_W);
    PUT32(22, SCREEN_H);
    PUT32(26, 1 | (24 << 16));      // planes, bits per pixel
    PUT32(34, data_bytes);
    PUT32(38, 2835);                // 72 dpi
    PUT32(42, 2835);
#undef PUT32
    fwrite(header, 1, sizeof(header), f);

    for (y = SCREEN_H - 1; y >= 0; y -= n)
    {
        unsigned char *out = rows;
        int i;

        n = y + 1 < SHOT_ROWS ? y + 1 : SHOT_ROWS;
        for (i = 0; i < n; ++i)
        {
            const unsigned int *line = front + (y - i) * BUF_W;

            for (x = 0; x < SCREEN_W; ++x)
            {
                unsigned int c = line[x];       // 0xAABBGGRR

                *out++ = c >> 16;
                *out++ = c >> 8;
                *out++ = c;
            }
        }
        fwrite(rows, 1, n * SCREEN_W * 3, f);
    }

    if (fclose(f) != 0)
    {
        printf("Screenshot: writing %s failed\n", path);
        return NULL;
    }
    ++*next;
    return path;
}

const char *PSPVideo_Screenshot(void)
{
    static int next = 1;
    const char *game = PSP_GameName();

    if (!initialized)
    {
        printf("Screenshot: needs the native video (psp_native_video 1)\n");
        return NULL;
    }

    // The frame on screen: the last one presented, finished and swapped.
    // Nothing draws into it before the next Present.
    CompletePending();
    return PSPVideo_SaveScreen((const unsigned int *)
        (((unsigned int) sceGeEdramGetAddr()
          + (draw_offset == 0 ? FB_BYTES : 0)) | 0x40000000),
        game != NULL ? game : "doom", &next);
}

void PSPVideo_Shutdown(void)
{
    if (initialized)
    {
        CompletePending();
        if (swap_thread >= 0)
        {
            SceUInt timeout = 100 * 1000;

            swap_quit = 1;
            sceKernelSignalSema(sema_submitted, 1);
            sceKernelWaitThreadEnd(swap_thread, &timeout);
            swap_thread = -1;
        }
        sceGuTerm();
        initialized = 0;
    }
}

#endif // __PSP__
