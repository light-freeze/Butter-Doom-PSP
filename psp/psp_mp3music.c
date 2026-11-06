//
// DoomPSP MP3 music. See psp_mp3music.h.
//
// A small thread owns the decoder: it reads the file, lets the Media Engine
// decode one MP3 frame at a time (sceMp3Decode) and outputs the PCM on a
// hardware audio channel of its own, which the PSP mixes with SDL's channel
// in hardware. The game thread only posts requests (play, stop, pause,
// volume) and never blocks on the decoder.
//
// The output channel is reserved once and kept between songs. Releasing a
// channel fails while it still has samples queued, and an unchecked failed
// release left the channel taken, so the next song couldn't reserve it.
//

#ifdef __PSP__

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include <pspaudio.h>
#include <pspiofilemgr.h>
#include <pspkernel.h>
#include <pspmp3.h>
#include <psputility.h>

#include "i_sound.h"
#include "psp_mp3music.h"
#include "psp_perf.h"   // PERF-LOG

#define MP3_BUF_SIZE    (16 * 1024)
#define PCM_BUF_SIZE    (16 * (1152 / 2))   // sceMp3 wants >= 9216 bytes

// sceMp3Decode's "end of stream" status.
#define MP3_END_OF_STREAM   0x80671402

static SceUChar8 mp3_buf[MP3_BUF_SIZE] __attribute__((aligned(64)));
static SceShort16 pcm_buf[PCM_BUF_SIZE] __attribute__((aligned(64)));

// Requests from the game thread, guarded by req_lock.
static SceUID req_lock = -1;
static char req_path[256];
static int req_play;
static int req_loop;
static volatile unsigned int req_serial;

static volatile int paused;
static volatile int volume = PSP_AUDIO_VOLUME_MAX;
static volatile int playing;        // a song is open and hasn't ended
static volatile int thread_quit;

static SceUID thread_id = -1;
static int module_ok;

// State owned by the music thread.
static SceUID fd = -1;
static SceInt32 handle = -1;
static int mp3_rate;
static int mp3_channels;
static char cur_path[256];
static unsigned int frames_decoded, frames_played;

// The output channel, kept between songs.
typedef enum { CH_NONE, CH_NORMAL, CH_SRC } channel_type_t;
static channel_type_t ch_type = CH_NONE;
static int ch_id = -1;              // normal channel number
static int ch_samples, ch_rate, ch_count;
static int output_error_logged;

// Size of an ID3v2 tag at the start of the file, or 0.
static int ID3v2Size(SceUID f)
{
    unsigned char h[10];

    sceIoLseek32(f, 0, PSP_SEEK_SET);
    if (sceIoRead(f, h, sizeof(h)) != sizeof(h)
     || memcmp(h, "ID3", 3) != 0)
    {
        return 0;
    }

    // Synchsafe size, plus the header, plus a footer if flagged.
    return 10 + ((h[6] & 0x7F) << 21 | (h[7] & 0x7F) << 14
                 | (h[8] & 0x7F) << 7 | (h[9] & 0x7F))
              + ((h[5] & 0x10) ? 10 : 0);
}

// Hand the decoder the file data it asks for. Returns bytes read, 0 at the
// end of the file or when nothing is needed, -1 on error.
static int FillStream(void)
{
    SceUChar8 *dst;
    SceInt32 towrite, srcpos;
    int got, ret;

    ret = sceMp3GetInfoToAddStreamData(handle, &dst, &towrite, &srcpos);
    if (ret < 0)
    {
        printf("MP3 music: GetInfoToAddStreamData failed (0x%08x)\n", ret);
        return -1;
    }

    if (towrite <= 0)
    {
        return 0;
    }

    sceIoLseek32(fd, srcpos, PSP_SEEK_SET);
    got = sceIoRead(fd, dst, towrite);
    if (got < 0)
    {
        printf("MP3 music: read failed (0x%08x)\n", got);
        return -1;
    }

    ret = sceMp3NotifyAddStreamData(handle, got);
    if (ret < 0)
    {
        printf("MP3 music: NotifyAddStreamData failed (0x%08x)\n", ret);
        return -1;
    }

    return got;
}

// Release the output channel. A release fails while samples are still
// queued, so retry for up to ~0.5 s.
static void ReleaseChannel(void)
{
    int tries, ret = 0;

    if (ch_type == CH_NONE)
    {
        return;
    }

    for (tries = 0; tries < 500; ++tries)
    {
        ret = ch_type == CH_SRC ? sceAudioSRCChRelease()
                                : sceAudioChRelease(ch_id);
        if (ret >= 0)
        {
            break;
        }
        sceKernelDelayThread(1000);
    }

    if (ret < 0)
    {
        printf("MP3 music: can't release the audio channel (0x%08x)\n", ret);
    }

    ch_type = CH_NONE;
    ch_id = -1;
}

// Make sure a channel for this format is reserved. 44100 Hz uses one of the
// eight normal channels; other rates need the single SRC channel.
static int EnsureChannel(int samples, int rate, int count)
{
    int ret;

    if (ch_type != CH_NONE && ch_samples == samples && ch_rate == rate
     && ch_count == count)
    {
        return 1;
    }

    ReleaseChannel();

    if (rate == 44100)
    {
        ret = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, samples,
                                count == 1 ? PSP_AUDIO_FORMAT_MONO
                                           : PSP_AUDIO_FORMAT_STEREO);
        if (ret < 0)
        {
            printf("MP3 music: can't reserve an audio channel (0x%08x)\n",
                   ret);
            return 0;
        }
        ch_type = CH_NORMAL;
        ch_id = ret;
    }
    else
    {
        ret = sceAudioSRCChReserve(samples, rate, count);
        if (ret < 0)
        {
            printf("MP3 music: can't reserve the SRC channel for %d Hz "
                   "(0x%08x)\n", rate, ret);
            return 0;
        }
        ch_type = CH_SRC;
    }

    ch_samples = samples;
    ch_rate = rate;
    ch_count = count;
    output_error_logged = 0;

    printf("MP3 music: %s channel %d reserved (%d samples, %d Hz, %d ch)\n",
           ch_type == CH_SRC ? "SRC" : "normal", ch_id, samples, rate,
           count);
    return 1;
}

static void CloseStream(const char *reason)
{
    if (handle >= 0 || fd >= 0)
    {
        printf("MP3 music: %s %s after %u frames decoded, %u played\n",
               cur_path, reason, frames_decoded, frames_played);
    }

    playing = 0;

    if (handle >= 0)
    {
        sceMp3ReleaseMp3Handle(handle);
        handle = -1;
    }

    if (fd >= 0)
    {
        sceIoClose(fd);
        fd = -1;
    }
}

static int OpenStream(const char *path, int loop)
{
    SceMp3InitArg args;
    int size, start, end;
    char tag[3];
    int ret;
    PERF_BEGIN(PERF_MUSICOPEN); // PERF-LOG

    snprintf(cur_path, sizeof(cur_path), "%s", path);
    frames_decoded = 0;
    frames_played = 0;

    fd = sceIoOpen(path, PSP_O_RDONLY, 0777);
    if (fd < 0)
    {
        printf("MP3 music: can't open %s (0x%08x)\n", path, fd);
        return 0;
    }

    size = sceIoLseek32(fd, 0, PSP_SEEK_END);
    start = ID3v2Size(fd);
    end = size;

    // Leave out an ID3v1 tag at the end, too.
    if (size > 128)
    {
        sceIoLseek32(fd, size - 128, PSP_SEEK_SET);
        if (sceIoRead(fd, tag, 3) == 3 && memcmp(tag, "TAG", 3) == 0)
        {
            end = size - 128;
        }
    }

    memset(&args, 0, sizeof(args));
    args.mp3StreamStart = start;
    args.mp3StreamEnd = end;
    args.mp3Buf = mp3_buf;
    args.mp3BufSize = sizeof(mp3_buf);
    args.pcmBuf = (SceUChar8 *) pcm_buf;
    args.pcmBufSize = sizeof(pcm_buf);

    handle = sceMp3ReserveMp3Handle(&args);
    if (handle < 0)
    {
        printf("MP3 music: sceMp3ReserveMp3Handle failed (0x%08x)\n",
               (unsigned int) handle);
        CloseStream("failed");
        return 0;
    }

    if (FillStream() < 0)
    {
        CloseStream("failed");
        return 0;
    }

    ret = sceMp3Init(handle);
    if (ret < 0)
    {
        printf("MP3 music: sceMp3Init failed (0x%08x)\n", ret);
        CloseStream("failed");
        return 0;
    }

    // -1 loops forever, 0 plays once.
    sceMp3SetLoopNum(handle, loop ? -1 : 0);

    mp3_rate = sceMp3GetSamplingRate(handle);
    mp3_channels = sceMp3GetMp3ChannelNum(handle);
    playing = 1;

    printf("MP3 music: playing %s (%d Hz, %d ch, %d kbps, data %d-%d, %s, "
           "volume %d/%d)\n", path, mp3_rate, mp3_channels,
           (int) sceMp3GetBitRate(handle), start, end,
           loop ? "looping" : "once", volume, PSP_AUDIO_VOLUME_MAX);

    PERF_END(PERF_MUSICOPEN); // PERF-LOG
    return 1;
}

// Decode one frame and play it. Returns 0 when the song has ended.
static int DecodeAndPlay(void)
{
    SceShort16 *pcm;
    int bytes, samples, ret;

    if (sceMp3CheckStreamDataNeeded(handle) > 0 && FillStream() < 0)
    {
        CloseStream("stopped (read error)");
        return 0;
    }

    bytes = sceMp3Decode(handle, &pcm);

    if (bytes == 0 || bytes == (int) MP3_END_OF_STREAM)
    {
        CloseStream("ended");
        return 0;
    }

    if (bytes < 0)
    {
        // Usually more data is needed; try again after refilling.
        if (sceMp3CheckStreamDataNeeded(handle) <= 0 || FillStream() <= 0)
        {
            printf("MP3 music: decode error 0x%08x\n", bytes);
            CloseStream("stopped (decode error)");
            return 0;
        }
        return 1;
    }

    ++frames_decoded;
    samples = bytes / (2 * mp3_channels);

    if (!EnsureChannel(samples, mp3_rate, mp3_channels))
    {
        CloseStream("stopped (no audio channel)");
        return 0;
    }

    // Blocks until the hardware has room: this paces the thread.
    if (ch_type == CH_SRC)
    {
        ret = sceAudioSRCOutputBlocking(volume, pcm);
    }
    else
    {
        ret = sceAudioOutputPannedBlocking(ch_id, volume, volume, pcm);
    }

    if (ret < 0)
    {
        if (!output_error_logged)
        {
            printf("MP3 music: audio output failed (0x%08x)\n", ret);
            output_error_logged = 1;
        }
        // Don't spin: wait about one frame's worth of time.
        sceKernelDelayThread(samples * 1000 / 44);
    }
    else
    {
        ++frames_played;
    }

    return 1;
}

static int MusicThread(SceSize args, void *argp)
{
    unsigned int seen = 0;
    char path[sizeof(req_path)];
    int play, loop;

    while (!thread_quit)
    {
        if (req_serial != seen)
        {
            sceKernelWaitSema(req_lock, 1, NULL);
            seen = req_serial;
            memcpy(path, req_path, sizeof(path));
            play = req_play;
            loop = req_loop;
            sceKernelSignalSema(req_lock, 1);

            CloseStream("stopped");
            if (play)
            {
                OpenStream(path, loop);
            }
        }

        if (!playing || paused)
        {
            sceKernelDelayThread(10 * 1000);
            continue;
        }

        DecodeAndPlay();
    }

    CloseStream("stopped");
    ReleaseChannel();
    return 0;
}

static void PostRequest(const char *path, int play, int loop)
{
    sceKernelWaitSema(req_lock, 1, NULL);
    if (path != NULL)
    {
        snprintf(req_path, sizeof(req_path), "%s", path);
    }
    req_play = play;
    req_loop = loop;
    ++req_serial;
    sceKernelSignalSema(req_lock, 1);
}

static int LoadAvModule(int id)
{
    int ret = sceUtilityLoadModule(id);

    // 0x80111102: already loaded.
    return ret >= 0 || ret == (int) 0x80111102;
}

static boolean MP3_Init(void)
{
    int ret;

    if (!LoadAvModule(PSP_MODULE_AV_AVCODEC)
     || !LoadAvModule(PSP_MODULE_AV_MP3))
    {
        printf("MP3 music: can't load the system MP3 modules\n");
        return false;
    }

    ret = sceMp3InitResource();
    if (ret < 0)
    {
        printf("MP3 music: sceMp3InitResource failed (0x%08x)\n", ret);
        return false;
    }

    req_lock = sceKernelCreateSema("Mp3MusicLock", 0, 1, 1, NULL);
    thread_quit = 0;
    // Higher priority than the game (0x20): it mostly sleeps in the blocking
    // audio output, and must not starve when the game is busy.
    thread_id = sceKernelCreateThread("Mp3Music", MusicThread, 0x12,
                                      0x4000, PSP_THREAD_ATTR_USER, NULL);
    if (req_lock < 0 || thread_id < 0
     || sceKernelStartThread(thread_id, 0, NULL) < 0)
    {
        printf("MP3 music: can't start the music thread\n");
        sceMp3TermResource();
        return false;
    }

    module_ok = 1;
    printf("MP3 music: hardware decoder ready\n");
    return true;
}

static void MP3_Shutdown(void)
{
    SceUInt timeout = 500 * 1000;

    if (!module_ok)
    {
        return;
    }

    thread_quit = 1;
    sceKernelWaitThreadEnd(thread_id, &timeout);
    sceKernelDeleteThread(thread_id);
    sceKernelDeleteSema(req_lock);
    sceMp3TermResource();
    module_ok = 0;
}

static void MP3_SetMusicVolume(int vol)
{
    // Doom: 0-127. Hardware: 0-0x8000.
    volume = vol * PSP_AUDIO_VOLUME_MAX / 127;
}

static void MP3_PauseMusic(void)
{
    paused = 1;
}

static void MP3_ResumeMusic(void)
{
    paused = 0;
}

static void *MP3_RegisterSong(void *data, int len)
{
    const char *path;
    size_t n;

    if (!module_ok)
    {
        return NULL;
    }

    path = I_MP_FindSubstituteFile(data, len);
    if (path == NULL)
    {
        return NULL;
    }

    n = strlen(path);
    if (n < 4 || strcasecmp(path + n - 4, ".mp3") != 0)
    {
        return NULL;
    }

    // The music thread opens files with sceIoOpen, which rejects relative
    // paths (0x8002032c, SCE_KERNEL_ERROR_NOCWD): only the C library knows
    // our working directory. Make the path absolute ("ms0:/...").
    if (strchr(path, ':') == NULL)
    {
        char cwd[256];
        char *full;

        if (getcwd(cwd, sizeof(cwd)) == NULL)
        {
            return NULL;
        }

        full = malloc(strlen(cwd) + 1 + n + 1);
        if (full != NULL)
        {
            sprintf(full, "%s/%s", cwd, path);
        }
        return full;
    }

    return strdup(path);
}

static void MP3_UnRegisterSong(void *h)
{
    free(h);
}

static void MP3_PlaySong(void *h, boolean looping)
{
    if (h != NULL)
    {
        playing = 1;    // until the thread has opened it (MusicIsPlaying)
        PostRequest((const char *) h, 1, looping);
    }
}

static void MP3_StopSong(void)
{
    PostRequest(NULL, 0, 0);
}

static boolean MP3_MusicIsPlaying(void)
{
    return playing != 0;
}

const music_module_t music_psp_mp3_module =
{
    NULL,
    0,
    MP3_Init,
    MP3_Shutdown,
    MP3_SetMusicVolume,
    MP3_PauseMusic,
    MP3_ResumeMusic,
    MP3_RegisterSong,
    MP3_UnRegisterSong,
    MP3_PlaySong,
    MP3_StopSong,
    MP3_MusicIsPlaying,
    NULL,
};

#endif // __PSP__
