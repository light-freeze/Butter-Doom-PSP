//
// DoomPSP native video: draws Doom's 8-bit frame with the GPU.
// See psp_video.h.
//

#ifdef __PSP__

#include <malloc.h>
#include <string.h>

#include <pspdisplay.h>
#include <pspgu.h>
#include <pspkernel.h>

#include "psp_video.h"
#include "psp_perf.h"   // PERF-LOG

#define FRAME_W     320
#define FRAME_H     200

#define SCREEN_W    480
#define SCREEN_H    272
#define BUF_W       512     // VRAM line stride in pixels

// Two 32-bit buffers: 2 x 512 x 272 x 4 = 1.1 MB of the 2 MB VRAM.
#define FB_BYTES    (BUF_W * SCREEN_H * 4)

typedef struct
{
    unsigned short u, v;
    short x, y, z;
} vertex_t;

static unsigned int __attribute__((aligned(16))) gu_list[1024];
static unsigned int __attribute__((aligned(16))) clut[256];

static unsigned char *frame;
static int dest_x, dest_y, dest_w, dest_h;
static int filter;
static unsigned int last_swap_vcount;
static int initialized;

unsigned char *PSPVideo_Init(int x, int y, int w, int h, int linear)
{
    // Texture rows must be 16-byte aligned; 64 keeps whole cache lines.
    frame = memalign(64, FRAME_W * FRAME_H);
    if (frame == NULL)
    {
        return NULL;
    }
    memset(frame, 0, FRAME_W * FRAME_H);
    memset(clut, 0, sizeof(clut));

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

    sceGuStart(GU_DIRECT, gu_list);

    sceGuClearColor(0xFF000000);
    sceGuClear(GU_COLOR_BUFFER_BIT);

    sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
    sceGuClutLoad(256 / 8, clut);

    sceGuTexMode(GU_PSM_T8, 0, 0, 0);
    // A 512x256 texture whose rows are 320 bytes apart; only the top-left
    // 320x200 is sampled.
    sceGuTexImage(0, 512, 256, FRAME_W, frame);
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
    sceGuTexFilter(filter, filter);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuTexFlush();   // same address every frame: drop cached texels

    v = sceGuGetMemory(2 * sizeof(vertex_t));
    v[0].u = 0;
    v[0].v = 0;
    v[0].x = dest_x;
    v[0].y = dest_y;
    v[0].z = 0;
    v[1].u = FRAME_W;
    v[1].v = FRAME_H;
    v[1].x = dest_x + dest_w;
    v[1].y = dest_y + dest_h;
    v[1].z = 0;
    sceGuDrawArray(GU_SPRITES,
                   GU_TEXTURE_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_2D,
                   2, 0, v);

    sceGuFinish();
    // Wait for the GPU before Doom starts drawing the next frame into the
    // same buffer it is reading.
    sceGuSync(0, 0);

    sceGuSwapBuffers();
    last_swap_vcount = sceDisplayGetVcount();

    PERF_END(PERF_COPY); // PERF-LOG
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
