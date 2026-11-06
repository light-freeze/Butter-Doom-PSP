//
// PERF-LOG: temporary performance instrumentation for the PSP bring-up.
//
// To remove it: delete psp/psp_perf.{h,c} and every line tagged PERF-LOG
// (grep -rn PERF-LOG; includes two lines in the Makefile).
// Without DOOMPSP_PERF defined, every macro below compiles to nothing.
//
// Output goes to doompsp_log.txt:
//   [perf] t=...      startup timeline (elapsed, step duration, free memory)
//   [perf] ----       a report every PERF_REPORT_SECONDS of play: frame rate,
//                     time per section, CPU use per thread
//   [perf] music/sfx  one line per song load and the sound precache totals
//

#ifndef PSP_PERF_H
#define PSP_PERF_H

#ifdef DOOMPSP_PERF

typedef enum
{
    PERF_TIC,         // game logic (G_Ticker), per tic
    PERF_DISPLAY,     // D_Display: all drawing into the 8-bit frame
    PERF_RENDER,      // R_RenderPlayerView: the 3D view (part of DISPLAY)
    PERF_R_BSP,       //   BSP walk + walls (R_RenderBSPNode, part of RENDER)
    PERF_R_PLANES,    //   floors and ceilings (R_DrawPlanes)
    PERF_R_SKY,       //     the sky (part of R_PLANES)
    PERF_R_MASKED,    //   sprites, weapon, masked walls (R_DrawMasked)
    PERF_SOUNDS,      // S_UpdateSounds
    PERF_EVENTS,      // I_StartTic: SDL event and gamepad polling
    PERF_BLIT,        // frame upload: SDL 8->32 blit, or native cache writeback
    PERF_COPY,        // drawing the frame: SDL RenderClear+Copy, or native GU list
    PERF_GPUWAIT,     // native: waiting for the GPU to finish (sceGuSync)
    PERF_PRESENT,     // SDL_RenderPresent (vsync), or native vblank wait
    PERF_WADREAD,     // W_Read: memory stick reads of WAD data
    PERF_SFXEXPAND,   // converting a sound effect to the mixer format
    PERF_OPL,         // OPL emulator sample generation (audio thread)
    PERF_MUSICOPEN,   // opening an MP3 song (music thread)
    PERF_SFXMIX,      // mixing one 512-sample block of sound effects
    PERF_COUNT
} perf_id_t;

void Perf_Init(void);
void Perf_Begin(perf_id_t id);
void Perf_End(perf_id_t id);
void Perf_AddBytes(perf_id_t id, unsigned int bytes);
void Perf_Stamp(const char *step);
void Perf_Frame(void);
void Perf_Printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
unsigned int Perf_NowMs(void);
// Logs how long a 480x272 frame of wall-like column writes and floor-like
// row writes takes into cached main RAM (plus writeback) and into the
// uncached VRAM at vram (overwritten).
void Perf_BenchTargets(unsigned char *vram);

#define PERF_INIT()              Perf_Init()
#define PERF_BEGIN(id)           Perf_Begin(id)
#define PERF_END(id)             Perf_End(id)
#define PERF_ADD_BYTES(id, n)    Perf_AddBytes(id, n)
#define PERF_STAMP(step)         Perf_Stamp(step)
#define PERF_FRAME()             Perf_Frame()
#define PERF_PRINTF(...)         Perf_Printf(__VA_ARGS__)
#define PERF_BENCH_TARGETS(vram) Perf_BenchTargets(vram)

#else

#define PERF_INIT()
#define PERF_BEGIN(id)
#define PERF_END(id)
#define PERF_ADD_BYTES(id, n)
#define PERF_STAMP(step)
#define PERF_FRAME()
#define PERF_PRINTF(...)
#define PERF_BENCH_TARGETS(vram)

#endif // DOOMPSP_PERF

#endif // PSP_PERF_H
