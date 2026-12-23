//
// DoomPSP: Ultrasound music (psp_gus.h). The player is in psp_gussynth.c.
//
// Two threads: one renders and plays, on a hardware channel of its own like
// the other sound modules; one loads a song's patches (up to a second from
// the memory stick) so that the game doesn't wait for them.
//

#ifdef __PSP__

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <pspaudio.h>
#include <pspkernel.h>

#include "SDL_mutex.h"

#include "doomtype.h"
#include "w_wad.h"
#include "z_zone.h"

#include "psp_gus.h"
#include "psp_gussynth.h"
#include "psp_mid2mus.h"
#include "psp_platform.h"

#define OUTPUT_RATE     44100
#define OUTPUT_SAMPLES  512         // 11.6 ms
#define FADE_BLOCKS     3           // until a volume change is through
#define PATCH_FOLDER    "ultrasound"

int psp_ultrasound_rate = 22050;

static const char *picker_map;          // PSPGus_SetMap
static int picker_map_len;
static int own_map;                     // the folder has a map.txt

enum { SONG_NONE, SONG_LOADING, SONG_READY, SONG_FAILED };

// Guards the player and the variables below.
static SDL_mutex *lock;

static volatile int song_state = SONG_NONE;
static const unsigned char *song_data;
static int song_len;
// A MIDI song converted to MUS (load thread only; kept while it plays).
static unsigned char *converted;
static int play_wanted, play_looping;   // PlaySong came
static int sounding;                    // the player has something to render
static int paused;
static int stopping;                    // fading out for good
static int fade;                        // blocks until it may stop
static int music_volume = 127;
static int half_rate;

static volatile int cancel;             // the loader should give up
static volatile int quit;

static SceUID play_thread = -1, load_thread = -1;
static SceUID load_request = -1;        // semaphore
static int hw_channel = -1;

static short half_buf[OUTPUT_SAMPLES];
static short out_buf[2][OUTPUT_SAMPLES * 2] __attribute__((aligned(64)));
static int last_left, last_right;

static void GetFolder(char *path, size_t size)
{
    const char *eboot = PSP_EbootPath();
    const char *slash = strrchr(eboot, '/');

    snprintf(path, size, "%.*s" PATCH_FOLDER,
             slash != NULL ? (int) (slash + 1 - eboot) : 0, eboot);
}

boolean PSPGus_Available(void)
{
    static int available = -1;
    SceIoDirent ent;
    char path[160];
    SceUID dir;

    if (available >= 0)
    {
        return available;
    }

    available = 0;
    GetFolder(path, sizeof(path));
    dir = sceIoDopen(path);
    if (dir >= 0)
    {
        memset(&ent, 0, sizeof(ent));
        while (!available && sceIoDread(dir, &ent) > 0)
        {
            const char *dot = strrchr(ent.d_name, '.');

            available = dot != NULL && strcasecmp(dot, ".pat") == 0;
            memset(&ent, 0, sizeof(ent));
        }
        sceIoDclose(dir);
    }
    return available;
}

boolean PSPGus_Failed(void)
{
    return song_state == SONG_FAILED;
}

// --- Threads -----------------------------------------------------------

// Called with the lock held, once the song is loaded and wanted.
static void StartSong(void)
{
    Gus_SetVolume(paused ? 0 : music_volume);
    half_rate = psp_ultrasound_rate != OUTPUT_RATE;
    Gus_Start(half_rate ? OUTPUT_RATE / 2 : OUTPUT_RATE, play_looping);
    last_left = last_right = 0;
    fade = FADE_BLOCKS;
    stopping = 0;
    sounding = 1;
}

static int LoadThread(SceSize args, void *argp)
{
    for (;;)
    {
        int ok, bad_midi;

        sceKernelWaitSema(load_request, 1, NULL);
        if (quit)
        {
            return 0;
        }

        // The song before fades out first.
        while (sounding && !cancel)
        {
            sceKernelDelayThread(5000);
        }

        // Nothing is rendered until StartSong, so no lock is needed here.
        // The player reads only MUS: a MIDI song is converted first.
        bad_midi = 0;
        if (!cancel)
        {
            const unsigned char *mus = song_data;
            int mus_len = song_len;

            free(converted);
            converted = NULL;
            if (memcmp(song_data, "MThd", 4) == 0)
            {
                converted = MidToMus(song_data, song_len, &mus_len);
                mus = converted;
                bad_midi = converted == NULL;
            }
            ok = mus != NULL && Gus_LoadSong(mus, mus_len, &cancel)
              && gus_stats.no_memory == 0;
        }
        else
        {
            ok = 0;
        }

        SDL_LockMutex(lock);
        if (cancel)
        {
            song_state = SONG_NONE;
        }
        else if (ok)
        {
            song_state = SONG_READY;
            if (play_wanted)
            {
                StartSong();
            }
        }
        else
        {
            printf("Ultrasound music: can't play this song: %s\n",
                   bad_midi ? "its MIDI data can't be read" :
                   gus_stats.no_memory > 0 ? "not enough memory"
                                           : "no patches for it");
            song_state = SONG_FAILED;
        }
        SDL_UnlockMutex(lock);
    }
}

// Returns 0 if there is nothing to play.
static int RenderBlock(short *out)
{
    int i;

    SDL_LockMutex(lock);

    // Stopped or paused: until the fade is through.
    if (sounding && (paused || stopping) && --fade < 0)
    {
        if (stopping)
        {
            sounding = stopping = 0;
        }
        fade = 0;
        SDL_UnlockMutex(lock);
        return 0;
    }
    if (!sounding)
    {
        SDL_UnlockMutex(lock);
        return 0;
    }

    if (half_rate)
    {
        sounding = Gus_Render(half_buf, OUTPUT_SAMPLES / 2);
    }
    else
    {
        sounding = Gus_Render(out, OUTPUT_SAMPLES);
    }
    SDL_UnlockMutex(lock);

    if (half_rate)
    {
        int l0 = last_left, r0 = last_right;

        for (i = 0; i < OUTPUT_SAMPLES; i += 2)
        {
            int l = half_buf[i], r = half_buf[i + 1];

            out[0] = (l0 + l) >> 1;
            out[1] = (r0 + r) >> 1;
            out[2] = l0 = l;
            out[3] = r0 = r;
            out += 4;
        }
        last_left = l0;
        last_right = r0;
    }

    return 1;
}

static int PlayThread(SceSize args, void *argp)
{
    int buf = 0;

    while (!quit)
    {
        if (!RenderBlock(out_buf[buf]))
        {
            sceKernelDelayThread(10 * 1000);
            continue;
        }

        // The audio hardware reads main memory, not the CPU cache.
        sceKernelDcacheWritebackRange(out_buf[buf], sizeof(out_buf[buf]));
        sceAudioOutputPannedBlocking(hw_channel, PSP_AUDIO_VOLUME_MAX,
                                     PSP_AUDIO_VOLUME_MAX, out_buf[buf]);
        buf ^= 1;
    }

    return 0;
}

// Have the loader give up, if it is at work, and wait until it has.
static void CancelLoad(void)
{
    cancel = 1;
    while (song_state == SONG_LOADING)
    {
        sceKernelDelayThread(1000);
    }
    cancel = 0;
}

// --- The module --------------------------------------------------------

static void EndThread(SceUID *id)
{
    SceUInt timeout = 1000 * 1000;

    if (*id >= 0)
    {
        sceKernelWaitThreadEnd(*id, &timeout);
        sceKernelTerminateDeleteThread(*id);
        *id = -1;
    }
}

static void I_GUS_Shutdown(void)
{
    int tries;

    if (load_thread >= 0)
    {
        CancelLoad();
    }
    quit = 1;
    if (load_request >= 0)
    {
        sceKernelSignalSema(load_request, 1);
    }
    EndThread(&load_thread);
    EndThread(&play_thread);
    free(converted);
    converted = NULL;

    if (load_request >= 0)
    {
        sceKernelDeleteSema(load_request);
        load_request = -1;
    }

    // A channel can't be released while samples are still queued.
    if (hw_channel >= 0)
    {
        for (tries = 0;
             tries < 500 && sceAudioChRelease(hw_channel) < 0;
             ++tries)
        {
            sceKernelDelayThread(1000);
        }
        hw_channel = -1;
    }

    Gus_Unload();
    if (lock != NULL)
    {
        SDL_DestroyMutex(lock);
        lock = NULL;
    }
    sounding = stopping = 0;
    song_state = SONG_NONE;
}

// The folder's own map.txt if it has one, else the WAD's map for the
// original Gravis patches.
static boolean FindPatches(void)
{
    char dir[160], path[180];
    const char *lump;
    FILE *f;

    GetFolder(dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s/map.txt", dir);
    f = fopen(path, "rb");
    own_map = f != NULL;
    if (f != NULL)
    {
        char *map = malloc(16 * 1024);
        int len = map != NULL ? fread(map, 1, 16 * 1024, f) : 0;

        fclose(f);
        if (len > 0)
        {
            Gus_SetPatches(dir, map, len);
        }
        free(map);
        return len > 0;
    }

    if (picker_map != NULL)
    {
        Gus_SetPatches(dir, picker_map, picker_map_len);
        return true;
    }

    lump = W_CheckNumForName("DMXGUSC") >= 0 ? "DMXGUSC" : "DMXGUS";
    if (W_CheckNumForName(lump) < 0)
    {
        return false;
    }
    Gus_SetPatches(dir, W_CacheLumpName(lump, PU_STATIC),
                   W_LumpLength(W_GetNumForName(lump)));
    W_ReleaseLumpName(lump);
    return true;
}

static boolean I_GUS_Init(void)
{
    if (!PSPGus_Available() || !FindPatches())
    {
        return false;
    }

    quit = cancel = 0;
    lock = SDL_CreateMutex();
    load_request = sceKernelCreateSema("GusLoad", 0, 0, 1, NULL);
    hw_channel = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, OUTPUT_SAMPLES,
                                   PSP_AUDIO_FORMAT_STEREO);
    if (lock == NULL || load_request < 0 || hw_channel < 0)
    {
        printf("Ultrasound music: can't reserve an audio channel (0x%08x)\n",
               hw_channel);
        I_GUS_Shutdown();
        return false;
    }

    // Playing as the MP3 music: above the game (0x20), below the sound
    // effects. Loading just above the game: it mostly waits for the memory
    // stick, and must get its turn when the game uses all the CPU time.
    play_thread = sceKernelCreateThread("GusMusic", PlayThread, 0x12, 0x4000,
                                        PSP_THREAD_ATTR_USER, NULL);
    load_thread = sceKernelCreateThread("GusLoad", LoadThread, 0x1f, 0x4000,
                                        PSP_THREAD_ATTR_USER, NULL);
    if (play_thread < 0 || load_thread < 0
     || sceKernelStartThread(play_thread, 0, NULL) < 0
     || sceKernelStartThread(load_thread, 0, NULL) < 0)
    {
        printf("Ultrasound music: can't start its threads\n");
        I_GUS_Shutdown();
        return false;
    }

    return true;
}

static void I_GUS_SetMusicVolume(int volume)
{
    SDL_LockMutex(lock);
    music_volume = volume;
    if (!paused && !stopping)
    {
        Gus_SetVolume(volume);
    }
    SDL_UnlockMutex(lock);
}

static void I_GUS_PauseSong(void)
{
    SDL_LockMutex(lock);
    paused = 1;
    fade = FADE_BLOCKS;
    Gus_SetVolume(0);
    SDL_UnlockMutex(lock);
}

static void I_GUS_ResumeSong(void)
{
    SDL_LockMutex(lock);
    paused = 0;
    Gus_SetVolume(music_volume);
    SDL_UnlockMutex(lock);
}

static void I_GUS_StopSong(void)
{
    SDL_LockMutex(lock);
    play_wanted = 0;
    if (sounding && !stopping)
    {
        stopping = 1;
        fade = FADE_BLOCKS;
        Gus_Stop();
        Gus_SetVolume(0);
    }
    SDL_UnlockMutex(lock);
}

static void *I_GUS_RegisterSong(void *data, int len)
{
    if (len < 16 || (memcmp(data, "MUS\x1a", 4) != 0
                  && memcmp(data, "MThd", 4) != 0))
    {
        return NULL;
    }

    CancelLoad();
    song_data = data;
    song_len = len;
    play_wanted = 0;
    paused = 0;
    song_state = SONG_LOADING;
    sceKernelSignalSema(load_request, 1);
    return data;
}

static void I_GUS_UnRegisterSong(void *handle)
{
    I_GUS_StopSong();
    CancelLoad();
    song_state = SONG_NONE;
}

static void I_GUS_PlaySong(void *handle, boolean looping)
{
    if (handle == NULL)
    {
        return;
    }

    SDL_LockMutex(lock);
    play_wanted = 1;
    play_looping = looping;
    paused = 0;
    if (song_state == SONG_READY)
    {
        StartSong();
    }
    SDL_UnlockMutex(lock);
}

static boolean I_GUS_MusicIsPlaying(void)
{
    return play_wanted && (sounding || song_state == SONG_LOADING);
}

void PSPGus_SetMap(const char *map, int len)
{
    picker_map = map;
    picker_map_len = len;
    if (lock != NULL && map != NULL && !own_map)
    {
        SDL_LockMutex(lock);
        sounding = stopping = 0;
        FindPatches();
        SDL_UnlockMutex(lock);
    }
}

void PSPGus_FreePatches(void)
{
    if (lock == NULL || song_state != SONG_NONE)
    {
        return;
    }
    SDL_LockMutex(lock);
    sounding = stopping = 0;
    Gus_Unload();
    SDL_UnlockMutex(lock);
}

const music_module_t music_psp_gus_module =
{
    NULL,
    0,
    I_GUS_Init,
    I_GUS_Shutdown,
    I_GUS_SetMusicVolume,
    I_GUS_PauseSong,
    I_GUS_ResumeSong,
    I_GUS_RegisterSong,
    I_GUS_UnRegisterSong,
    I_GUS_PlaySong,
    I_GUS_StopSong,
    I_GUS_MusicIsPlaying,
    NULL,  // Poll
};

#endif // __PSP__
