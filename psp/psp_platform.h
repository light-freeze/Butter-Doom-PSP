//
// DoomPSP platform layer: module setup, exit callback, logging, memory.
//

#ifndef PSP_PLATFORM_H
#define PSP_PLATFORM_H

#ifdef __PSP__

#include <stddef.h>

// Call first thing in main(): registers the HOME-button exit callback,
// redirects stdout/stderr to a log file in the EBOOT's folder and changes
// into that folder.
void PSP_Init(int argc, char **argv);

// Append raw text to the log file with a single open/write/close.
void PSP_LogAppend(const char *buf, int len);

// Log a startup step with the current largest free block.
void PSP_Trace(const char *step);

// Show a fatal error on screen and wait for a button press.
void PSP_ShowError(const char *msg);

// SDL_GetTicks() value minus the time spent suspended (frozen while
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
