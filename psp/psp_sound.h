//
// DoomPSP sound effects mixer.
//
// Replaces the SDL_mixer sound module on the PSP. Sound effects stay in the
// WAD's own 8-bit format (in the zone) and are resampled while mixing, in
// fixed point, on a hardware audio channel of their own.
//

#ifndef PSP_SOUND_H
#define PSP_SOUND_H

#ifdef __PSP__

#include "i_sound.h"

extern const sound_module_t sound_psp_module;

#endif // __PSP__

#endif // PSP_SOUND_H
