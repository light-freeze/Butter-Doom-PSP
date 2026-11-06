//
// DoomPSP MP3 music. See psp_mp3music.h.
//
// A small thread owns the decoder: it reads the file, lets the Media Engine
// decode one MP3 frame at a time (sceMp3Decode) and outputs the PCM on the
// SRC hardware channel, which the PSP mixes with SDL's channel in hardware.
// SDL opens its channel at 44100 Hz, which uses a normal channel, so the SRC
// channel is free for us. The game thread only posts requests (play, stop,
// pause, volume) and never blocks on the decoder.
//

#ifdef __PSP__

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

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
static int src_channel_samples;     // 0 = SRC channel not reserved
static int src_rate;
static int src_channels;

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
// end of the file, -1 on error.
static int FillStream(void)
{
    SceUChar8 *dst;
    SceInt32 towrite, srcpos;
    int got;

    if (sceMp3GetInfoToAddStreamData(handle, &dst, &towrite, &srcpos) < 0)
    {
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
        return -1;
    }

    if (sceMp3NotifyAddStreamData(handle, got) < 0)
    {
        return -1;
    }

    return got;
}

static void ReleaseChannel(void)
{
    if (src_channel_samples != 0)
    {
        sceAudioSRCChRelease();
        src_channel_samples = 0;
    }
}

static void CloseStream(void)
{
    playing = 0;
    ReleaseChannel();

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
        CloseStream();
        return 0;
    }

    if (FillStream() < 0 || (ret = sceMp3Init(handle)) < 0)
    {
        printf("MP3 music: can't start %s\n", path);
        CloseStream();
        return 0;
    }

    // -1 loops forever, 0 plays once.
    sceMp3SetLoopNum(handle, loop ? -1 : 0);

    src_rate = sceMp3GetSamplingRate(handle);
    src_channels = sceMp3GetMp3ChannelNum(handle);
    playing = 1;

    PERF_END(PERF_MUSICOPEN); // PERF-LOG
    PERF_PRINTF("[perf] music: %s playing (MP3 %d Hz, %d ch, %d kbps)\n", path, src_rate, src_channels, (int) sceMp3GetBitRate(handle)); // PERF-LOG
    return 1;
}

// Decode one frame and play it. Returns 0 when the song has ended.
static int DecodeAndPlay(void)
{
    SceShort16 *pcm;
    int bytes;
    int samples;

    if (sceMp3CheckStreamDataNeeded(handle) > 0 && FillStream() < 0)
    {
        return 0;
    }

    bytes = sceMp3Decode(handle, &pcm);

    if (bytes == 0 || bytes == (int) MP3_END_OF_STREAM)
    {
        return 0;
    }

    if (bytes < 0)
    {
        // Usually more data is needed; try once more after refilling.
        if (sceMp3CheckStreamDataNeeded(handle) <= 0 || FillStream() <= 0)
        {
            printf("MP3 music: decode error 0x%08x\n", bytes);
            return 0;
        }
        return 1;
    }

    samples = bytes / (2 * src_channels);

    if (samples != src_channel_samples)
    {
        ReleaseChannel();
        if (sceAudioSRCChReserve(samples, src_rate, src_channels) < 0)
        {
            printf("MP3 music: can't reserve the SRC audio channel\n");
            return 0;
        }
        src_channel_samples = samples;
    }

    // Blocks until the hardware has room: this paces the thread.
    sceAudioSRCOutputBlocking(volume, pcm);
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

            CloseStream();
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

        if (!DecodeAndPlay())
        {
            CloseStream();
        }
    }

    CloseStream();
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
