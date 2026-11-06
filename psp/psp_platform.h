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

// Size in bytes of the largest block malloc() can currently return.
size_t PSP_LargestFreeBlock(void);

// Bytes the zone allocator must leave free for SDL, SDL_mixer's sound
// cache and the rest of the program.
#define PSP_ZONE_RESERVE (6 * 1024 * 1024)

#endif // __PSP__

#endif // PSP_PLATFORM_H
