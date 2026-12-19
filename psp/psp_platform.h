//
// DoomPSP platform layer: module setup, exit callback, logging, memory.
//

#ifndef PSP_PLATFORM_H
#define PSP_PLATFORM_H

#ifdef __PSP__

#include <stddef.h>

// The release version (BUTTER_VERSION in the Makefile).
#ifndef BUTTER_VERSION
#define BUTTER_VERSION "dev"
#endif

// Call first thing in main(): registers the HOME-button exit callback,
// redirects stdout/stderr to a log file in the EBOOT's folder and changes
// into that folder.
void PSP_Init(int argc, char **argv);

// The EBOOT's own path ("ms0:/PSP/GAME/BUTTERDOOM/EBOOT.PBP"), or "EBOOT.PBP"
// (in the current folder) if argv[0] didn't give one.
const char *PSP_EbootPath(void);

// Makes I_Quit start the EBOOT again (back to the game picker) instead of
// returning to the XMB. Falls back to the XMB if that fails.
void PSP_RequestRestart(void);

// Called by I_Quit after its exit functions: relaunches the EBOOT if a
// restart was requested. Returns only if not requested or if it failed.
void PSP_RestartIfRequested(void);

// Append raw text to the log file with a single open/write/close.
void PSP_LogAppend(const char *buf, int len);

// Log a startup step with the current largest free block.
void PSP_Trace(const char *step);

// Show a fatal error on screen and wait for a button press.
void PSP_ShowError(const char *msg);

// Milliseconds from the kernel's timer, for the game clock. Not SDL_GetTicks:
// it goes by gettimeofday, and one wrong reading can stop the game for good
// (its tics wait for the clock to get there again).
unsigned int PSP_Ticks(void);

// PSP_Ticks() value minus the time spent suspended (frozen while
// suspended), so the game doesn't race to catch up after a resume.
unsigned int PSP_AdjustTicks(unsigned int ticks);

// Number of resumes from suspend so far.
unsigned int PSP_ResumeCount(void);

// Size in bytes of the largest block malloc() can currently return.
size_t PSP_LargestFreeBlock(void);

// Bytes the zone allocator must leave free for SDL, the GPU frame buffer,
// thread stacks and other mallocs. Sound effects live in the zone
// (psp/psp_sound.c), so this no longer covers SDL_mixer's 4 MB sound cache.
// On a PSP-1001 (17 MB free at startup) this gives a 13 MB zone.
#define PSP_ZONE_RESERVE (3 * 1024 * 1024)

#endif // __PSP__

#endif // PSP_PLATFORM_H
