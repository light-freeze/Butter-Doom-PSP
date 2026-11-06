//
// PERF-LOG: temporary performance instrumentation. See psp_perf.h.
//

#if defined(__PSP__) && defined(DOOMPSP_PERF)

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <pspkernel.h>
#include <psppower.h>
#include <pspthreadman.h>

#include "psp_perf.h"
#include "psp_platform.h"

#define PERF_REPORT_SECONDS 5
#define MAX_THREADS 32

typedef struct
{
    const char *name;
    SceUInt64 start;        // 0 when not inside a section
    SceUInt64 total_us;     // since the last report
    SceUInt64 max_us;
    unsigned int calls;
    SceUInt64 bytes;
    SceUInt64 last_total_us;    // total_us of the last report interval
    // Totals since startup (loading summary).
    SceUInt64 all_us;
    SceUInt64 all_bytes;
    unsigned int all_calls;
} perf_section_t;

static perf_section_t sections[PERF_COUNT] = {
    [PERF_TIC]       = { "tic (game logic)" },
    [PERF_DISPLAY]   = { "display (all drawing)" },
    [PERF_RENDER]    = { "  3D view (in display)" },
    [PERF_SOUNDS]    = { "S_UpdateSounds" },
    [PERF_EVENTS]    = { "input/events" },
    [PERF_BLIT]      = { "frame upload" },
    [PERF_COPY]      = { "frame draw (build list)" },
    [PERF_GPUWAIT]   = { "GPU wait (sceGuSync)" },
    [PERF_PRESENT]   = { "present / vblank wait" },
    [PERF_WADREAD]   = { "WAD reads" },
    [PERF_SFXEXPAND] = { "sfx convert" },
    [PERF_OPL]       = { "OPL emulation" },
    [PERF_MUSICOPEN] = { "MP3 song open" },
    [PERF_SFXMIX]    = { "sfx mix (512 samples)" },
};

static SceUInt64 boot_us, last_stamp_us, report_start_us;
static unsigned int frames;
static SceUInt64 last_frame_us, max_frame_us;

// From the last ReportThreads: CPU time of this (main) thread and of all
// threads over the report interval.
static SceUInt64 main_thread_us, all_threads_us;
static int first_frame_done;

typedef struct
{
    SceUID id;
    SceUInt64 last_clocks;
} thread_clock_t;

static thread_clock_t thread_clocks[MAX_THREADS];
static int num_thread_clocks;
static SceUInt64 last_idle_clocks;

// Text is collected here and written with a single open/append/close
// (PSP_LogAppend), so a report costs one memory stick write, not one per line.
static char outbuf[4096];
static int outlen;
static int batching;

static SceUInt64 Now(void)
{
    return sceKernelGetSystemTimeWide();
}

unsigned int Perf_NowMs(void)
{
    return (unsigned int) ((Now() - boot_us) / 1000);
}

static void Flush(void)
{
    if (outlen > 0)
    {
        fflush(stdout);     // keep ordering with ordinary printf output
        PSP_LogAppend(outbuf, outlen);
        outlen = 0;
    }
}

void Perf_Printf(const char *fmt, ...)
{
    va_list args;
    int n;

    va_start(args, fmt);
    n = vsnprintf(outbuf + outlen, sizeof(outbuf) - outlen, fmt, args);
    va_end(args);

    if (n > 0)
    {
        outlen += n;
        if (outlen > (int) sizeof(outbuf) - 1)
        {
            outlen = sizeof(outbuf) - 1;
        }
    }

    if (!batching)
    {
        Flush();
    }
}

void Perf_Init(void)
{
    boot_us = Now();
    last_stamp_us = boot_us;
    Perf_Printf("[perf] instrumentation on. CPU %d MHz, bus %d MHz\n",
                scePowerGetCpuClockFrequency(),
                scePowerGetBusClockFrequency());
}

void Perf_Begin(perf_id_t id)
{
    sections[id].start = Now();
}

void Perf_End(perf_id_t id)
{
    perf_section_t *s = &sections[id];
    SceUInt64 d;

    if (s->start == 0)
    {
        return;
    }

    d = Now() - s->start;
    s->start = 0;
    s->total_us += d;
    s->all_us += d;
    if (d > s->max_us)
    {
        s->max_us = d;
    }
    ++s->calls;
    ++s->all_calls;
}

void Perf_AddBytes(perf_id_t id, unsigned int bytes)
{
    sections[id].bytes += bytes;
    sections[id].all_bytes += bytes;
}

void Perf_Stamp(const char *step)
{
    SceUInt64 now = Now();

    Perf_Printf("[perf] t=%6u ms (+%5u ms) %s, largest free block %u KiB\n",
                (unsigned int) ((now - boot_us) / 1000),
                (unsigned int) ((now - last_stamp_us) / 1000), step,
                (unsigned int) (PSP_LargestFreeBlock() / 1024));
    last_stamp_us = now;
}

static SceUInt64 *ThreadLastClocks(SceUID id)
{
    int i;

    for (i = 0; i < num_thread_clocks; ++i)
    {
        if (thread_clocks[i].id == id)
        {
            return &thread_clocks[i].last_clocks;
        }
    }

    if (num_thread_clocks < MAX_THREADS)
    {
        thread_clocks[num_thread_clocks].id = id;
        thread_clocks[num_thread_clocks].last_clocks = 0;
        return &thread_clocks[num_thread_clocks++].last_clocks;
    }

    return NULL;
}

static SceUInt64 IdleClocks(void)
{
    SceKernelSystemStatus status;

    memset(&status, 0, sizeof(status));
    status.size = sizeof(status);
    if (sceKernelReferSystemStatus(&status) < 0)
    {
        return 0;
    }

    return ((SceUInt64) status.idleClocks.hi << 32) | status.idleClocks.low;
}

// CPU time per thread since the last report, from the kernel's run clocks,
// plus the system idle time. With print == 0 this only records the clocks.
static void ReportThreads(SceUInt64 interval_us, int print)
{
    SceUID ids[MAX_THREADS];
    int count = 0, i;
    char line[512];
    int len;
    SceUInt64 used = 0;
    SceUInt64 idle = IdleClocks();

    if (print && idle != 0 && last_idle_clocks != 0)
    {
        Perf_Printf("[perf]  CPU idle %u%%\n",
                    (unsigned int) ((idle - last_idle_clocks) * 100
                                    / interval_us));
    }
    last_idle_clocks = idle;

    if (sceKernelGetThreadmanIdList(SCE_KERNEL_TMID_Thread, ids, MAX_THREADS,
                                    &count) < 0)
    {
        // May not be allowed from user mode: at least measure ourselves.
        count = 1;
        ids[0] = sceKernelGetThreadId();
    }

    len = snprintf(line, sizeof(line), "[perf]  CPU per thread:");

    for (i = 0; i < count && i < MAX_THREADS; ++i)
    {
        SceKernelThreadInfo info;
        SceUInt64 clocks, *last, delta;

        memset(&info, 0, sizeof(info));
        info.size = sizeof(info);
        if (sceKernelReferThreadStatus(ids[i], &info) < 0)
        {
            continue;
        }

        clocks = ((SceUInt64) info.runClocks.hi << 32) | info.runClocks.low;
        last = ThreadLastClocks(ids[i]);
        if (last == NULL)
        {
            continue;
        }

        delta = (*last == 0) ? 0 : clocks - *last;
        *last = clocks;
        used += delta;

        if (ids[i] == sceKernelGetThreadId())
        {
            main_thread_us = delta;
        }

        // Only threads using at least 0.5% are listed.
        if (print && delta * 200 >= interval_us
         && len < (int) sizeof(line) - 48)
        {
            len += snprintf(line + len, sizeof(line) - len, " %s %u%%",
                            info.name,
                            (unsigned int) (delta * 100 / interval_us));
        }
    }

    all_threads_us = used;

    if (print)
    {
        snprintf(line + len, sizeof(line) - len, " | listed total %u%%\n",
                 (unsigned int) (used * 100 / interval_us));
        Perf_Printf("%s", line);
    }
}

static void Report(SceUInt64 now)
{
    SceUInt64 interval = now - report_start_us;
    int i;

    batching = 1;

    Perf_Printf("[perf] ---- %u.%u s: %u frames = %u.%u fps, "
                "largest free block %u KiB\n",
                (unsigned int) (interval / 1000000),
                (unsigned int) (interval / 100000 % 10),
                frames,
                (unsigned int) (frames * 1000000ULL / interval),
                (unsigned int) (frames * 10000000ULL / interval % 10),
                (unsigned int) (PSP_LargestFreeBlock() / 1024));

    for (i = 0; i < PERF_COUNT; ++i)
    {
        perf_section_t *s = &sections[i];

        if (s->calls == 0)
        {
            s->last_total_us = 0;
            continue;
        }

        Perf_Printf("[perf]  %-24s %5u calls  avg %6u us  max %7u us  "
                    "%3u%% of time",
                    s->name, s->calls,
                    (unsigned int) (s->total_us / s->calls),
                    (unsigned int) s->max_us,
                    (unsigned int) (s->total_us * 100 / interval));
        if (s->bytes)
        {
            Perf_Printf("  %u KiB", (unsigned int) (s->bytes / 1024));
        }
        Perf_Printf("\n");

        s->last_total_us = s->total_us;
        s->total_us = 0;
        s->max_us = 0;
        s->calls = 0;
        s->bytes = 0;
    }

    ReportThreads(interval, 1);

    // Frame budget. Doom runs 35 game tics per second and chocolate-doom
    // draws one frame per tic, so 35 fps is the cap today. "Cost" is the CPU
    // time of all threads per frame plus the time the main thread sleeps
    // waiting for the GPU; the frame rate it allows is what we could reach
    // without the cap. 60 fps needs a cost under 16.7 ms.
    if (frames > 0)
    {
        SceUInt64 gpu_us = sections[PERF_GPUWAIT].last_total_us;
        SceUInt64 cost_us = (all_threads_us + gpu_us) / frames;

        Perf_Printf("[perf]  frame budget: main thread %u.%u ms + other "
                    "threads %u.%u ms + GPU wait %u.%u ms = %u.%u ms per "
                    "frame -> ~%u fps possible; slowest frame %u ms\n",
                    (unsigned int) (main_thread_us / frames / 1000),
                    (unsigned int) (main_thread_us / frames / 100 % 10),
                    (unsigned int) ((all_threads_us - main_thread_us)
                                    / frames / 1000),
                    (unsigned int) ((all_threads_us - main_thread_us)
                                    / frames / 100 % 10),
                    (unsigned int) (gpu_us / frames / 1000),
                    (unsigned int) (gpu_us / frames / 100 % 10),
                    (unsigned int) (cost_us / 1000),
                    (unsigned int) (cost_us / 100 % 10),
                    cost_us > 0 ? (unsigned int) (1000000ULL / cost_us) : 0,
                    (unsigned int) (max_frame_us / 1000));
    }
    max_frame_us = 0;

    batching = 0;
    Flush();
}

void Perf_Frame(void)
{
    SceUInt64 now = Now();

    if (!first_frame_done)
    {
        perf_section_t *w = &sections[PERF_WADREAD];
        perf_section_t *x = &sections[PERF_SFXEXPAND];

        first_frame_done = 1;
        Perf_Stamp("first frame presented");
        Perf_Printf("[perf] loading totals: WAD reads %u calls, %u KiB, "
                    "%u ms; sfx convert %u sounds, %u ms\n",
                    w->all_calls, (unsigned int) (w->all_bytes / 1024),
                    (unsigned int) (w->all_us / 1000),
                    x->all_calls, (unsigned int) (x->all_us / 1000));
        report_start_us = now;
        last_frame_us = now;
        frames = 0;
        ReportThreads(1, 0);   // record starting clocks only
        return;
    }

    ++frames;

    if (last_frame_us != 0 && now - last_frame_us > max_frame_us)
    {
        max_frame_us = now - last_frame_us;
    }
    last_frame_us = now;

    if (now - report_start_us >= PERF_REPORT_SECONDS * 1000000ULL)
    {
        Report(now);
        report_start_us = now;
        frames = 0;
    }
}

#endif // __PSP__ && DOOMPSP_PERF
