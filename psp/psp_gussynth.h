//
// DoomPSP: the Ultrasound music player. Plays MUS songs with Gravis
// Ultrasound patch files (.pat). Portable C: psp_gus.c adds the threads and
// the audio channel.
//
// Not thread safe: the caller keeps Gus_Render apart from everything else.
//

#ifndef PSP_GUSSYNTH_H
#define PSP_GUSSYNTH_H

// What the last Gus_LoadSong did, and since Gus_Start.
typedef struct
{
    int bytes;                  // sample memory held
    int patches;                // patches the song uses
    int missing;                // patches it wants that couldn't be loaded
    int no_memory;              // ... for lack of memory
    int peak_voices;
    unsigned int voice_samples; // samples x voices rendered
} gus_stats_t;

extern gus_stats_t gus_stats;

// Choose the patches: their folder and the instrument map, in the format of
// the DMXGUS lump ("instrument, 256K, 512K, 768K, 1024K, file name").
void Gus_SetPatches(const char *dir, const char *map, int map_len);

// Load what a MUS song needs. Patches the song before it used too are kept.
// mus must stay in place while the song plays. Returns 0 if it isn't a MUS
// song, has no instrument at all, or *cancel became non-zero.
int Gus_LoadSong(const unsigned char *mus, int len, const volatile int *cancel);

// Free all patches.
void Gus_Unload(void);

void Gus_Start(int rate, int loop);

// No more notes; what sounds goes on until it is faded or rendered to its
// end. The MUS data isn't needed any longer.
void Gus_Stop(void);

// 0-127. Moves there within a few milliseconds.
void Gus_SetVolume(int volume);

// Render stereo samples. Returns 0 once a song that doesn't loop is over.
int Gus_Render(short *out, int samples);

#endif // PSP_GUSSYNTH_H
