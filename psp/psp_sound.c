//
// DoomPSP sound effects mixer. See psp_sound.h.
//
// Why: chocolate-doom's SDL module expands every sound 16x (8-bit 11 kHz mono
// to 16-bit 44.1 kHz stereo) into a 4 MB cache, and SDL_mixer pans each
// channel with a floating-point effect on every sample. On a PSP-1001 that
// mixing thread used up to 28% of the CPU in busy fights.
//
// Here: each sound is the WAD lump itself (PU_STATIC in the zone, 1.2 MB for
// all of DOOM.WAD's sounds). A thread mixes 512-sample blocks: per channel it
// steps through the 8-bit data at rate/44100 (16.16 fixed point, linear
// interpolation), applies left/right volume with two integer multiplies, and
// sums into 32-bit accumulators that are clamped once per block. The block
// goes out on a normal hardware channel; the PSP mixes it with the music
// channel in hardware.
//

#ifdef __PSP__

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <pspaudio.h>
#include <pspkernel.h>

#include "deh_str.h"
#include "doomtype.h"
#include "i_sound.h"
#include "m_misc.h"
#include "w_wad.h"
#include "z_zone.h"

#include "psp_sound.h"
#include "psp_perf.h"   // PERF-LOG

#define OUTPUT_RATE     44100
#define MIX_SAMPLES     512             // per block: 11.6 ms at 44100 Hz
#define NUM_CHANNELS    16

// A sound effect as found in the WAD (DMX format), cached in the zone.
typedef struct
{
    const byte *samples;        // unsigned 8-bit mono
    unsigned int length;        // in samples
    unsigned int rate;          // Hz
} psp_sfx_t;

typedef struct
{
    const psp_sfx_t *sfx;       // NULL when idle
    unsigned int index;         // integer sample position
    unsigned int frac;          // fractional position, 16 bits
    unsigned int step_int;      // per output sample: integer part
    unsigned int step_frac;     //                    fraction, 16 bits
    int left, right;            // 0-255
} mix_channel_t;

static mix_channel_t channels[NUM_CHANNELS];

static SceUID lock = -1;        // guards channels[]
static SceUID thread_id = -1;
static int hw_channel = -1;
static volatile int thread_quit;
static boolean sound_initialized;
static boolean use_sfx_prefix;

static int accum[MIX_SAMPLES * 2];
static short out_buf[2][MIX_SAMPLES * 2] __attribute__((aligned(64)));

static void Lock(void)
{
    sceKernelWaitSema(lock, 1, NULL);
}

static void Unlock(void)
{
    sceKernelSignalSema(lock, 1);
}

// Mix one channel into accum[] for count output samples. Returns false
// when the sound has finished.
static boolean MixChannel(mix_channel_t *c, int count)
{
    const byte *data = c->sfx->samples;
    unsigned int length = c->sfx->length;
    unsigned int index = c->index;
    unsigned int frac = c->frac;
    unsigned int step_int = c->step_int;
    unsigned int step_frac = c->step_frac;
    int left = c->left;
    int right = c->right;
    int *acc = accum;
    int i;

    for (i = 0; i < count; ++i)
    {
        int a, b, s;

        if (index >= length)
        {
            return false;
        }

        // Linear interpolation, in 16-bit sample units:
        // a * 256 + (b - a) * (fraction in 1/256ths).
        a = data[index] - 128;
        b = (index + 1 < length) ? data[index + 1] - 128 : a;
        s = (a << 8) + (b - a) * (int) (frac >> 8);

        acc[0] += (s * left) >> 8;
        acc[1] += (s * right) >> 8;
        acc += 2;

        frac += step_frac;
        index += step_int + (frac >> 16);
        frac &= 0xFFFF;
    }

    c->index = index;
    c->frac = frac;
    return index < length;
}

static void MixBlock(short *out)
{
    int i;

    memset(accum, 0, sizeof(accum));

    Lock();
    for (i = 0; i < NUM_CHANNELS; ++i)
    {
        if (channels[i].sfx != NULL && !MixChannel(&channels[i], MIX_SAMPLES))
        {
            channels[i].sfx = NULL;
        }
    }
    Unlock();

    for (i = 0; i < MIX_SAMPLES * 2; ++i)
    {
        int v = accum[i];

        if (v > 32767)
        {
            v = 32767;
        }
        else if (v < -32768)
        {
            v = -32768;
        }
        out[i] = (short) v;
    }
}

static int MixerThread(SceSize args, void *argp)
{
    int buf = 0;

    while (!thread_quit)
    {
        PERF_BEGIN(PERF_SFXMIX); // PERF-LOG
        MixBlock(out_buf[buf]);
        PERF_END(PERF_SFXMIX); // PERF-LOG

        // The audio hardware reads main memory, not the CPU cache.
        sceKernelDcacheWritebackRange(out_buf[buf], sizeof(out_buf[buf]));

        // Returns once the previous block is playing: this paces the thread
        // and lets us fill the other buffer meanwhile.
        sceAudioOutputPannedBlocking(hw_channel, PSP_AUDIO_VOLUME_MAX,
                                     PSP_AUDIO_VOLUME_MAX, out_buf[buf]);
        buf ^= 1;
    }

    return 0;
}

static void GetSfxLumpName(sfxinfo_t *sfx, char *buf, size_t buf_len)
{
    // Linked sfx lumps? Get the lump number for the sound linked to.
    if (sfx->link != NULL)
    {
        sfx = sfx->link;
    }

    // Doom adds a DS* prefix to sound lumps; Heretic and Hexen don't.
    if (use_sfx_prefix)
    {
        M_snprintf(buf, buf_len, "ds%s", DEH_String(sfx->name));
    }
    else
    {
        M_StringCopy(buf, DEH_String(sfx->name), buf_len);
    }
}

// Load a sound lump and check it, the same way as i_sdlsound.c's CacheSFX.
static psp_sfx_t *CacheSfx(sfxinfo_t *sfxinfo)
{
    psp_sfx_t *sfx;
    byte *data;
    unsigned int lumplen, length, rate;

    if (sfxinfo->driver_data != NULL)
    {
        return sfxinfo->driver_data;
    }

    if (sfxinfo->lumpnum < 0)
    {
        return NULL;
    }

    data = W_CacheLumpNum(sfxinfo->lumpnum, PU_STATIC);
    lumplen = W_LumpLength(sfxinfo->lumpnum);

    // Format 3, 16-bit sample rate, 32-bit length.
    if (lumplen < 8 || data[0] != 0x03 || data[1] != 0x00)
    {
        W_ReleaseLumpNum(sfxinfo->lumpnum);
        return NULL;
    }

    rate = (data[3] << 8) | data[2];
    length = (data[7] << 24) | (data[6] << 16) | (data[5] << 8) | data[4];

    // Like DMX: reject sounds longer than the lump or of 48 samples or
    // fewer, and skip the first and last 16 samples.
    if (length > lumplen - 8 || length <= 48 || rate == 0)
    {
        W_ReleaseLumpNum(sfxinfo->lumpnum);
        return NULL;
    }

    sfx = Z_Malloc(sizeof(psp_sfx_t), PU_STATIC, NULL);
    sfx->samples = data + 8 + 16;
    sfx->length = length - 32;
    sfx->rate = rate;

    sfxinfo->driver_data = sfx;
    return sfx;
}

static boolean PSP_InitSound(GameMission_t mission)
{
    int i;

    use_sfx_prefix = (mission == doom || mission == strife);

    for (i = 0; i < NUM_CHANNELS; ++i)
    {
        channels[i].sfx = NULL;
    }

    hw_channel = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, MIX_SAMPLES,
                                   PSP_AUDIO_FORMAT_STEREO);
    if (hw_channel < 0)
    {
        printf("PSP sound: can't reserve an audio channel (0x%08x)\n",
               hw_channel);
        return false;
    }

    lock = sceKernelCreateSema("SfxMixLock", 0, 1, 1, NULL);
    thread_quit = 0;
    // Above the game (0x20) and the music thread (0x12): a late block is an
    // audible click. It sleeps in the blocking output most of the time.
    thread_id = sceKernelCreateThread("SfxMixer", MixerThread, 0x11, 0x4000,
                                      PSP_THREAD_ATTR_USER, NULL);
    if (lock < 0 || thread_id < 0
     || sceKernelStartThread(thread_id, 0, NULL) < 0)
    {
        printf("PSP sound: can't start the mixer thread\n");
        sceAudioChRelease(hw_channel);
        return false;
    }

    printf("PSP sound: mixer on hardware channel %d (%d Hz, %d-sample "
           "blocks, %d channels)\n", hw_channel, OUTPUT_RATE, MIX_SAMPLES,
           NUM_CHANNELS);

    sound_initialized = true;
    return true;
}

static void PSP_ShutdownSound(void)
{
    SceUInt timeout = 500 * 1000;
    int tries;

    if (!sound_initialized)
    {
        return;
    }

    thread_quit = 1;
    sceKernelWaitThreadEnd(thread_id, &timeout);
    sceKernelDeleteThread(thread_id);
    sceKernelDeleteSema(lock);

    // A channel can't be released while samples are still queued.
    for (tries = 0; tries < 500 && sceAudioChRelease(hw_channel) < 0; ++tries)
    {
        sceKernelDelayThread(1000);
    }

    sound_initialized = false;
}

static int PSP_GetSfxLumpNum(sfxinfo_t *sfx)
{
    char namebuf[9];

    GetSfxLumpName(sfx, namebuf, sizeof(namebuf));
    return W_GetNumForName(namebuf);
}

static void PSP_UpdateSound(void)
{
}

// Same volume/separation mapping as i_sdlsound.c.
static void SetParams(mix_channel_t *c, int vol, int sep)
{
    int left = ((254 - sep) * vol) / 127;
    int right = (sep * vol) / 127;

    c->left = left < 0 ? 0 : left > 255 ? 255 : left;
    c->right = right < 0 ? 0 : right > 255 ? 255 : right;
}

static void PSP_UpdateSoundParams(int channel, int vol, int sep)
{
    if (!sound_initialized || channel < 0 || channel >= NUM_CHANNELS)
    {
        return;
    }

    Lock();
    SetParams(&channels[channel], vol, sep);
    Unlock();
}

static int PSP_StartSound(sfxinfo_t *sfxinfo, int channel, int vol, int sep,
                          int pitch)
{
    const psp_sfx_t *sfx;
    mix_channel_t *c;
    double speed;
    unsigned int step;

    if (!sound_initialized || channel < 0 || channel >= NUM_CHANNELS)
    {
        return -1;
    }

    sfx = CacheSfx(sfxinfo);
    if (sfx == NULL)
    {
        return -1;
    }

    // Playback speed: the sound's rate against ours, and when pitch
    // shifting is on, the same factor i_sdlsound.c uses (its PitchShift
    // resizes the sound to (2 - pitch / NORM_PITCH) times its length).
    speed = (double) sfx->rate / OUTPUT_RATE;
    if (snd_pitchshift && pitch != NORM_PITCH)
    {
        speed /= 2.0 - (double) pitch / NORM_PITCH;
    }
    step = (unsigned int) (speed * 65536.0 + 0.5);

    c = &channels[channel];

    Lock();
    c->sfx = sfx;
    c->index = 0;
    c->frac = 0;
    c->step_int = step >> 16;
    c->step_frac = step & 0xFFFF;
    SetParams(c, vol, sep);
    Unlock();

    return channel;
}

static void PSP_StopSound(int channel)
{
    if (!sound_initialized || channel < 0 || channel >= NUM_CHANNELS)
    {
        return;
    }

    Lock();
    channels[channel].sfx = NULL;
    Unlock();
}

static boolean PSP_SoundIsPlaying(int channel)
{
    if (!sound_initialized || channel < 0 || channel >= NUM_CHANNELS)
    {
        return false;
    }

    return channels[channel].sfx != NULL;
}

// Load every sound up front (1.2 MB for DOOM.WAD) so play never waits on
// the memory stick.
static void PSP_CacheSounds(sfxinfo_t *sounds, int num_sounds)
{
    char namebuf[9];
    int i, loaded = 0;

    for (i = 0; i < num_sounds; ++i)
    {
        GetSfxLumpName(&sounds[i], namebuf, sizeof(namebuf));
        sounds[i].lumpnum = W_CheckNumForName(namebuf);
        if (sounds[i].lumpnum != -1 && CacheSfx(&sounds[i]) != NULL)
        {
            ++loaded;
        }
    }

    printf("PSP sound: %d sound effects loaded\n", loaded);
}

static const snddevice_t sound_psp_devices[] =
{
    SNDDEVICE_SB,
    SNDDEVICE_PAS,
    SNDDEVICE_GUS,
    SNDDEVICE_WAVEBLASTER,
    SNDDEVICE_SOUNDCANVAS,
    SNDDEVICE_AWE32,
};

const sound_module_t sound_psp_module =
{
    sound_psp_devices,
    arrlen(sound_psp_devices),
    PSP_InitSound,
    PSP_ShutdownSound,
    PSP_GetSfxLumpNum,
    PSP_UpdateSound,
    PSP_UpdateSoundParams,
    PSP_StartSound,
    PSP_StopSound,
    PSP_SoundIsPlaying,
    PSP_CacheSounds,
};

#endif // __PSP__
