//
// DoomPSP AdLib music: the OPL driver (opl/opl_internal.h) that i_oplmusic.c
// plays the WAD's own songs through, in place of upstream's opl_sdl.c.
//
// Upstream's driver renders with the Nuked emulator inside SDL_mixer, which
// starved the game on a PSP-1001. This one uses DOSBox's DBOPL (opl/dbopl.cpp),
// about nine times faster: a second of sound with all nine voices takes 57 ms
// of CPU time. It has a thread and a hardware audio channel of its own, like the
// sound effects (psp_sound.c) and the MP3 music (psp_mp3music.c), and renders
// only while a song plays.
//
// i_oplmusic.c asks to be called back when the next note is due; the thread
// renders up to that moment, calls it, and goes on.
//
// The emulator runs on the Media Engine when it can (psp_me.h): register
// writes and render requests are collected in a job, which the Media Engine
// works through once a block, while this thread sleeps. Without it the
// same job runs here.
//

#ifdef __PSP__

#include <stdint.h>
#include <stdio.h>

#include <pspaudio.h>
#include <pspkernel.h>

#include "SDL_mutex.h"

#include "opl.h"
#include "opl_internal.h"
#include "opl_queue.h"

#include "psp_me.h"

#define OUTPUT_RATE     44100
#define BLOCK_SAMPLES   512         // 11.6 ms

// Louder than the emulator's own level, to match MP3 music packs (tuned by
// ear on a PSP-1001).
#define VOLUME_PERCENT  150

// Blocks rendered after the last callback or a pause, so notes die away.
#define TAIL_BLOCKS     (2 * OUTPUT_RATE / BLOCK_SAMPLES)

// opl/dbopl.cpp
void DBOPL_Init(unsigned int rate);
void DBOPL_WriteReg(unsigned int reg, unsigned int value);
void DBOPL_Generate(int *output, unsigned int samples);
void DBOPL_State(void **start, unsigned int *size);

// Guards everything below, and is OPL_Lock: held while a block is rendered.
// Recursive, as callbacks use the other functions.
static SDL_mutex *lock;

static opl_callback_queue_t *queue;
static uint64_t samples_played;     // the clock; stands still when paused
static int paused;
static int tail;                    // blocks left to render without a song
static unsigned int register_num;

static SceUID thread_id = -1;
static int hw_channel = -1;
static volatile int thread_quit;

// Register writes (register << 8 | value) and render requests
// (OP_GENERATE | samples) not yet done, and where the samples go.
#define MAX_OPS         4096
#define OP_GENERATE     0x80000000u

typedef struct
{
    unsigned int num_ops;
    int *mix;
    unsigned int ops[MAX_OPS];
} job_t;

static job_t job;
static unsigned int mixed;          // samples of this block done
static unsigned int queued;         // samples of this block in the job

// Written by the Media Engine.
static int mix[BLOCK_SAMPLES] PSPME_ALIGN;
static short out_buf[2][BLOCK_SAMPLES * 2] __attribute__((aligned(64)));

static uint64_t Now(void)
{
    return samples_played * OPL_SECOND / OUTPUT_RATE;
}

// On the Media Engine or here.
static void RunJob(void *arg)
{
    const job_t *j = arg;
    int *m = j->mix;
    unsigned int i;

    for (i = 0; i < j->num_ops; ++i)
    {
        unsigned int op = j->ops[i];

        if (op & OP_GENERATE)
        {
            DBOPL_Generate(m, op & 0xFFFF);
            m += op & 0xFFFF;
        }
        else
        {
            DBOPL_WriteReg(op >> 8, op & 0xFF);
        }
    }
}

static void Flush(void)
{
    pspme_range_t ranges[2];

    if (job.num_ops == 0)
    {
        return;
    }

    DBOPL_State(&ranges[0].start, &ranges[0].size);
    ranges[1].start = mix;
    ranges[1].size = sizeof(mix);
    job.mix = mix + mixed;
    PSPMe_Run(RunJob, &job, ranges, 2);

    mixed += queued;
    queued = 0;
    job.num_ops = 0;
}

static void AddOp(unsigned int op)
{
    if (job.num_ops == MAX_OPS)
    {
        Flush();
    }
    job.ops[job.num_ops++] = op;
}

// Render one block into out. Returns 0 if there is nothing to play.
static int RenderBlock(short *out)
{
    unsigned int filled = 0, count, i;

    SDL_LockMutex(lock);

    if (!paused && !OPL_Queue_IsEmpty(queue))
    {
        tail = TAIL_BLOCKS;
    }
    else if (tail > 0)
    {
        --tail;
    }
    else
    {
        SDL_UnlockMutex(lock);
        return 0;
    }

    while (filled < BLOCK_SAMPLES)
    {
        count = BLOCK_SAMPLES - filled;

        if (!paused)
        {
            opl_callback_t callback;
            void *data;

            // Everything that is due, then up to the next one.
            while (!OPL_Queue_IsEmpty(queue)
                && OPL_Queue_Peek(queue) <= Now())
            {
                OPL_Queue_Pop(queue, &callback, &data);
                callback(data);
            }

            if (!OPL_Queue_IsEmpty(queue))
            {
                uint64_t wait = OPL_Queue_Peek(queue) - Now();

                wait = (wait * OUTPUT_RATE + OPL_SECOND - 1) / OPL_SECOND;
                if (wait < count)
                {
                    count = (unsigned int) wait;
                }
            }

            samples_played += count;
        }

        AddOp(OP_GENERATE | count);
        queued += count;
        filled += count;
    }

    Flush();
    mixed = 0;

    SDL_UnlockMutex(lock);

    for (i = 0; i < BLOCK_SAMPLES; ++i)
    {
        int v = mix[i] * VOLUME_PERCENT / 100;

        if (v > 32767)
        {
            v = 32767;
        }
        else if (v < -32768)
        {
            v = -32768;
        }
        out[i * 2] = (short) v;
        out[i * 2 + 1] = (short) v;
    }

    return 1;
}

static int OplThread(SceSize args, void *argp)
{
    int buf = 0;

    while (!thread_quit)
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

static void OPL_PSP_Shutdown(void)
{
    SceUInt timeout = 500 * 1000;
    int tries;

    if (thread_id >= 0)
    {
        thread_quit = 1;
        sceKernelWaitThreadEnd(thread_id, &timeout);
        sceKernelDeleteThread(thread_id);
        thread_id = -1;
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

    if (queue != NULL)
    {
        OPL_Queue_Destroy(queue);
        queue = NULL;
    }

    if (lock != NULL)
    {
        SDL_DestroyMutex(lock);
        lock = NULL;
    }
}

static int OPL_PSP_Init(unsigned int port_base)
{
    samples_played = 0;
    paused = 0;
    tail = 0;
    thread_quit = 0;
    job.num_ops = 0;
    mixed = queued = 0;

    DBOPL_Init(OUTPUT_RATE);

    lock = SDL_CreateMutex();
    queue = OPL_Queue_Create();

    hw_channel = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, BLOCK_SAMPLES,
                                   PSP_AUDIO_FORMAT_STEREO);
    if (hw_channel < 0)
    {
        printf("AdLib music: can't reserve an audio channel (0x%08x)\n",
               hw_channel);
        OPL_PSP_Shutdown();
        return 0;
    }

    // As the MP3 music: above the game (0x20), below the sound effects.
    thread_id = sceKernelCreateThread("OplMusic", OplThread, 0x12, 0x4000,
                                      PSP_THREAD_ATTR_USER, NULL);
    if (lock == NULL || queue == NULL || thread_id < 0
     || sceKernelStartThread(thread_id, 0, NULL) < 0)
    {
        printf("AdLib music: can't start the music thread\n");
        if (thread_id >= 0)
        {
            sceKernelDeleteThread(thread_id);
            thread_id = -1;
        }
        OPL_PSP_Shutdown();
        return 0;
    }

    return 1;
}

// Only used to detect a chip, which opl.c skips on the PSP.
static unsigned int OPL_PSP_PortRead(opl_port_t port)
{
    return 0;
}

static void OPL_PSP_PortWrite(opl_port_t port, unsigned int value)
{
    if (port == OPL_REGISTER_PORT)
    {
        register_num = value;
    }
    else if (port == OPL_REGISTER_PORT_OPL3)
    {
        register_num = value | 0x100;
    }
    else if (port == OPL_DATA_PORT)
    {
        SDL_LockMutex(lock);
        AddOp(register_num << 8 | (value & 0xFF));
        SDL_UnlockMutex(lock);
    }
}

static void OPL_PSP_SetCallback(uint64_t us, opl_callback_t callback,
                                void *data)
{
    SDL_LockMutex(lock);
    OPL_Queue_Push(queue, callback, data, Now() + us);
    SDL_UnlockMutex(lock);
}

static void OPL_PSP_ClearCallbacks(void)
{
    SDL_LockMutex(lock);
    OPL_Queue_Clear(queue);
    SDL_UnlockMutex(lock);
}

static void OPL_PSP_Lock(void)
{
    SDL_LockMutex(lock);
}

static void OPL_PSP_Unlock(void)
{
    SDL_UnlockMutex(lock);
}

static void OPL_PSP_SetPaused(int now_paused)
{
    SDL_LockMutex(lock);
    paused = now_paused;
    SDL_UnlockMutex(lock);
}

static void OPL_PSP_AdjustCallbacks(float factor)
{
    SDL_LockMutex(lock);
    OPL_Queue_AdjustCallbacks(queue, Now(), factor);
    SDL_UnlockMutex(lock);
}

opl_driver_t opl_psp_driver =
{
    "PSP",
    OPL_PSP_Init,
    OPL_PSP_Shutdown,
    OPL_PSP_PortRead,
    OPL_PSP_PortWrite,
    OPL_PSP_SetCallback,
    OPL_PSP_ClearCallbacks,
    OPL_PSP_Lock,
    OPL_PSP_Unlock,
    OPL_PSP_SetPaused,
    OPL_PSP_AdjustCallbacks,
};

#endif // __PSP__
