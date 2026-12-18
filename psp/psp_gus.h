//
// DoomPSP: Ultrasound music, the WAD's MUS songs on Gravis Ultrasound
// patches from the ultrasound folder next to the game.
//

#ifndef PSP_GUS_H
#define PSP_GUS_H

#include "i_sound.h"

extern const music_module_t music_psp_gus_module;

// Output rate: 22050 (default) or 44100 for twice the CPU time.
extern int psp_ultrasound_rate;

// True if there are patches to play with.
boolean PSPGus_Available(void);

// True if the registered song turned out not to be playable (patches
// missing, or not enough memory for them).
boolean PSPGus_Failed(void);

// For the game picker, where no WAD is loaded yet: the DMXGUS lump to use
// (only read during the call and Init), or NULL for the WAD's again. No song
// may be registered.
void PSPGus_SetMap(const char *map, int len);

// Free the patches kept for the next song.
void PSPGus_FreePatches(void);

#endif // PSP_GUS_H
