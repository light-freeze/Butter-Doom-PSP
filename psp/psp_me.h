//
// DoomPSP: running work on the PSP's second CPU, the Media Engine.
//
// The Media Engine decodes the MP3 music packs and is otherwise idle. The
// AdLib and Ultrasound players (psp_opl.c, psp_gussynth.c) render on it
// through PSPMe_Run, which falls back to the calling CPU whenever the Media
// Engine can't be used: then the same code runs as before.
//
// Code run there may not call the system (no printf, malloc, files, threads,
// floating point, errno), and it may only write the memory it is given as
// ranges: 64-byte aligned, a multiple of 64 bytes long, and used by nothing
// else while it runs. It may read anything the main CPU wrote before the
// call.
//

#ifndef PSP_ME_H
#define PSP_ME_H

#define PSPME_ALIGN __attribute__((aligned(64)))

typedef struct
{
    void *start;
    unsigned int size;
} pspme_range_t;

// 1 (the default): use the Media Engine where its program has been tested
// (PSP-1000, which has no menu row for it); 2: also on later models
// (analysed, not yet run on one; saved only once the player has kept it on
// after a trial, m_menu.c); 0: never. If a later model freezes with 2,
// setting 1 or 0 in chocolate-doom.cfg turns it off.
extern int psp_media_engine;

// At start-up (I_InitSound, before any music plays): PSPMe_Enable(1) if
// psp_media_engine asks for it on this model.
int PSPMe_Start(void);

// Start or stop using the Media Engine. Its program is restarted when it is
// first set up, so no music may play then (S_PSPRestartMusicAround). Logs
// and returns 0 if it can't be used; PSPMe_Run then uses the main CPU.
int PSPMe_Enable(int on);

// Whether PSPMe_Run uses the Media Engine.
int PSPMe_Active(void);

// This PSP's Media Engine program: 1 tested (PSP-1000), 0 known but not yet
// run on one (PSP-2000 and later), -1 unknown.
int PSPMe_Program(void);

// Run func(arg) on the Media Engine and wait (asleep) for it, or run it here.
// ranges: everything func writes.
void PSPMe_Run(void (*func)(void *), void *arg,
               const pspme_range_t *ranges, int num_ranges);

// The power switch (psp_platform.c's power callback).
void PSPMe_Suspend(void);
void PSPMe_Resume(void);

#endif
