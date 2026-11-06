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

#ifdef __PSP__

#include <malloc.h>
#include <stdio.h>
#include <string.h>

#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <pspkernel.h>

#include "psp_video.h"
#include "psp_perf.h"   // PERF-LOG

#define FRAME_W     320
#define FRAME_H     200

#define SCREEN_W    480
#define SCREEN_H    272
#define BUF_W       512     // VRAM line stride in pixels

// Two 32-bit buffers: 2 x 512 x 272 x 4 = 1.1 MB of the 2 MB VRAM,
// then the 64000-byte texture copy of the frame.
#define FB_BYTES    (BUF_W * SCREEN_H * 4)
#define TEX_OFFSET  (2 * FB_BYTES)

// Width in texels of each strip the frame is drawn in.
#define SLICE_W     32
#define NUM_SLICES  (FRAME_W / SLICE_W)

typedef struct
{
    float u, v;
    float x, y, z;
} vertex_t;

static unsigned int __attribute__((aligned(16))) gu_list[2048];
static unsigned int __attribute__((aligned(16))) clut[256];

static unsigned char *frame;
static void *vram_tex;
static int dest_x, dest_y, dest_w, dest_h;
static int filter;
static unsigned int last_swap_vcount;
static int initialized;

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
// once ended up 16-bit while the display stayed 32-bit (two half-size,
// purple copies of the picture). Present() now re-sends it every frame;
// this tells us whether, and when, something outside our code changes it.
static void CheckState(void)
{
    int ge_format = sceGeGetCmd(GE_CMD_FRAMEBUF_PIXEL_FORMAT) & 0x3;
    void *top;
    int width, disp_format;

    sceDisplayGetFrameBuf(&top, &width, &disp_format, 0);

    static int lines_logged;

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

    vram_tex = (unsigned char *) sceGeEdramGetAddr() + TEX_OFFSET;

    dest_x = x;
    dest_y = y;
    dest_w = w;
    dest_h = h;
    filter = linear ? GU_LINEAR : GU_NEAREST;

    sceGuInit();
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

    initialized = 1;
    return frame;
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
    }
}

void PSPVideo_Present(void)
{
    vertex_t *v;
    int i;

    if (!initialized)
    {
        return;
    }

    PERF_BEGIN(PERF_BLIT); // PERF-LOG

    // The GPU reads the frame and CLUT from main memory, not the CPU cache.
    sceKernelDcacheWritebackRange(frame, FRAME_W * FRAME_H);
    sceKernelDcacheWritebackRange(clut, sizeof(clut));

    PERF_END(PERF_BLIT); // PERF-LOG
    PERF_BEGIN(PERF_PRESENT); // PERF-LOG

    // Swaps take effect at the next vertical blank. If the last one hasn't
    // happened yet, the buffer we're about to draw into is still on screen.
    if (sceDisplayGetVcount() == last_swap_vcount)
    {
        sceDisplayWaitVblankStart();
    }

    PERF_END(PERF_PRESENT); // PERF-LOG
    PERF_BEGIN(PERF_COPY); // PERF-LOG

    CheckState();
    ++frame_count;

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

    // Copy the frame into VRAM as 160x200 16-bit "pixels" (same bytes).
    sceGuCopyImage(GU_PSM_4444, 0, 0, FRAME_W / 2, FRAME_H, FRAME_W / 2,
                   frame, 0, 0, FRAME_W / 2, vram_tex);
    sceGuTexSync();

    sceGuClearColor(0xFF000000);
    sceGuClear(GU_COLOR_BUFFER_BIT);

    sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
    sceGuClutLoad(256 / 8, clut);

    sceGuTexMode(GU_PSM_T8, 0, 0, 0);
    // A 512x256 texture whose rows are 320 bytes apart; only the top-left
    // 320x200 is sampled.
    sceGuTexImage(0, 512, 256, FRAME_W, vram_tex);
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
    sceGuTexFilter(filter, filter);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuTexFlush();   // same address every frame: drop cached texels

    v = sceGuGetMemory(NUM_SLICES * 2 * sizeof(vertex_t));
    for (i = 0; i < NUM_SLICES; ++i)
    {
        vertex_t *s = &v[i * 2];
        float u0 = (float) (i * SLICE_W);
        float u1 = (float) ((i + 1) * SLICE_W);

        s[0].u = u0;
        s[0].v = 0.0f;
        s[0].x = dest_x + u0 * dest_w / FRAME_W;
        s[0].y = (float) dest_y;
        s[0].z = 0.0f;
        s[1].u = u1;
        s[1].v = (float) FRAME_H;
        s[1].x = dest_x + u1 * dest_w / FRAME_W;
        s[1].y = (float) (dest_y + dest_h);
        s[1].z = 0.0f;
    }
    sceGuDrawArray(GU_SPRITES,
                   GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                   NUM_SLICES * 2, 0, v);

    sceGuFinish();

    PERF_END(PERF_COPY); // PERF-LOG
    PERF_BEGIN(PERF_GPUWAIT); // PERF-LOG

    // Wait for the GPU before Doom starts drawing the next frame into the
    // buffer it copies from.
    sceGuSync(0, 0);

    PERF_END(PERF_GPUWAIT); // PERF-LOG

    sceGuSwapBuffers();
    last_swap_vcount = sceDisplayGetVcount();
    draw_offset = draw_offset == 0 ? FB_BYTES : 0;

    PERF_FRAME(); // PERF-LOG
}

void PSPVideo_Shutdown(void)
{
    if (initialized)
    {
        sceGuTerm();
        initialized = 0;
    }
}

#endif // __PSP__
