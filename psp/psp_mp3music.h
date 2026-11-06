//
// DoomPSP MP3 music: plays music pack .mp3 files with the PSP's hardware
// decoder (sceMp3 on the Media Engine) on a hardware audio channel of its
// own, so the main CPU neither decodes nor mixes music.
//

#ifndef PSP_MP3MUSIC_H
#define PSP_MP3MUSIC_H

#ifdef __PSP__

#include "i_sound.h"

extern const music_module_t music_psp_mp3_module;

// Called from the power callback (psp_platform.c). Suspend closes the song
// (remembering where it was) and waits up to ~0.5 s for that; Resume
// reopens it on the music thread.
void PSPMp3_Suspend(void);
void PSPMp3_Resume(void);

// Implemented in i_musicpack.c: the music pack file for a MUS/MIDI lump, or
// NULL. Only valid after the music pack module has been initialised.
const char *I_MP_FindSubstituteFile(void *data, size_t len);

#endif // __PSP__

#endif // PSP_MP3MUSIC_H
