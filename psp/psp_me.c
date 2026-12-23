//
// DoomPSP: running work on the Media Engine (psp_me.h).
//
// Derived in part from psp-media-engine-mist and
// psp-media-engine-custom-core, Copyright (c) 2025-2026 mcidclan (m-c/d,
// m-cid), MIT License:
//
//   Permission is hereby granted, free of charge, to any person obtaining a
//   copy of this software and associated documentation files (the
//   "Software"), to deal in the Software without restriction, including
//   without limitation the rights to use, copy, modify, merge, publish,
//   distribute, sublicense, and/or sell copies of the Software, and to
//   permit persons to whom the Software is furnished to do so, subject to
//   the following conditions:
//
//   The above copyright notice and this permission notice shall be included
//   in all copies or substantial portions of the Software.
//
//   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
//   OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
//   MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
//   IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
//   CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
//   TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
//   SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
//
// How it works (tried first in the test program ../metest, on a PSP-1001):
// Sony's Media Engine program waits for a call number, looks the function up
// in a table in its own memory, runs it and signals the main CPU; Sony's
// driver (me_wrapper) sends those calls for the MP3 decoder. PSPMe_Start
// restarts that program with the DMA clock on (MIST's idea), reads the
// table, sets one entry (13: empty on a PSP-1000) to MeTask and reads it
// back. PSPMe_Run then calls entry 13 through me_wrapper's own call routine,
// which takes Sony's lock (so it never collides with MP3 decoding) and puts
// the calling thread to sleep until the answer comes.
//
// Sony's Media Engine programs, from the 6.61 update (decrypted with
// pspdecrypt): meimg.img on the PSP-1000, me_t2img.img on all later models.
// Their start-up code, restart path and call dispatcher are the same apart
// from addresses and memory size (2 or 4 MB); each has its table in its
// own memory, entry 13 empty, and nothing in them writes the table (only
// the dispatcher reads it, and it skips empty entries). The PSP-1000's is
// tested on a PSP-1001; the later models' is used only with
// psp_media_engine 2 until it has run on one. Functions named K... run in
// kernel mode through ARK-4's kubridge.
//

#ifdef __PSP__

#include <stdio.h>
#include <string.h>

#include <kubridge.h>
#include <pspkernel.h>

#include "psp_me.h"

void *sctrlHENFindFunction(const char *module, const char *library,
                           unsigned int nid);       // psp_sysctrl.S

#define HW(addr)        (*(volatile u32 *) (addr))
#define SYNC()          asm volatile("sync" ::: "memory")

#define ME_IMAGE        0x88300000u
#define TABLE_WORDS     64

// The program's word at ME_IMAGE + 0x18 (its addiu gp), and where its
// function table is in the Media Engine's own memory (gp - 31540 / 31500).
static const struct
{
    u32 word, table;
    int tested;                         // run on hardware
} programs[] =
{
    { 0x279c1d44u, 0x0018a210u, 1 },    // meimg.img: PSP-1000
    { 0x279c637cu, 0x003ce870u, 0 },    // me_t2img.img: PSP-2000 and later
};

static u32 table_addr;
#define TASK_INDEX      13

#define TASK_MAGIC      0x4D455431u
#define TASK_OK         0x600D600Du

int psp_media_engine = 1;          // psp_me.h

typedef struct
{
    void (*func)(void *);
    void *arg;
    volatile u32 counter;               // the Media Engine adds one
} PSPME_ALIGN job_t;

static job_t job;
static volatile int me_ready;          // installed and answering
static volatile int me_active;         // and wanted (PSPMe_Enable)
static int install_tried;
static int program_found = -2;         // PSPMe_Program; -2: not looked yet
static int program_index;
static u32 call_func;                   // me_wrapper's call routine
static u32 task;                        // MeTask, as the table holds it
static SceUID sema = -1;                // one call at a time; held asleep
static int suspend_held;

static u32 table[TABLE_WORDS] PSPME_ALIGN;
static u32 word_out[16] PSPME_ALIGN;

// --- On the Media Engine -------------------------------------------------

// Write back and drop everything in the Media Engine's data cache (16 KB,
// two ways; each index twice, as MIST and me-core do).
static void MeDcacheAll(void)
{
    int i;

    SYNC();
    for (i = 0; i < 8192; i += 64)
    {
        asm volatile("cache 0x14, 0(%0)\n"
                     "cache 0x14, 0(%0)\n" :: "r"(i) : "memory");
    }
    SYNC();
}

// Called by Sony's Media Engine program in place of its entry 13. Nothing
// stale is read (the cache is emptied first), and everything written is in
// main memory when it returns.
static int MeTask(u32 magic, job_t *j)
{
    if (magic != TASK_MAGIC || j == NULL)
    {
        return -1;
    }

    MeDcacheAll();
    if (j->func != NULL)
    {
        j->func(j->arg);
    }
    ++j->counter;
    MeDcacheAll();
    return (int) TASK_OK;
}

// --- Kernel helpers ------------------------------------------------------

static u32 KernelCall(void *func, u32 a1, u32 a2, u32 a3, u32 a4)
{
    struct KernelCallArg args;
    int ret;

    memset(&args, 0, sizeof(args));
    args.arg1 = a1;
    args.arg2 = a2;
    args.arg3 = a3;
    args.arg4 = a4;
    ret = kuKernelCall((void *) ((u32) func | 0x80000000u), &args);
    return ret < 0 ? (u32) ret : args.ret1;
}

static int KCopyWords(u32 *dst, const u32 *src, int words)
{
    while (words-- > 0)
    {
        *dst++ = *(const volatile u32 *) src++;
    }
    return 0;
}

static void ReadKernel(u32 *dst, u32 src, int words)
{
    KernelCall(KCopyWords, (u32) dst, src, words, 0);
}

// Does this kernel function build a Media Engine request itself? It then
// has the address 0xbfc00600; of me_wrapper's exports only the call routine.
static int BuildsRequest(u32 func)
{
    u32 code[64];
    int i, base = 0, offset = 0;

    if (func < 0x88000000u || func >= 0x88400000u || (func & 3) != 0)
    {
        return 0;
    }
    ReadKernel(code, func, 64);
    for (i = 0; i < 64; ++i)
    {
        if ((code[i] & 0xFFE0FFFFu) == 0x3c00bfc0u)        // lui reg, 0xbfc0
        {
            base = 1;
        }
        if ((code[i] & 0xFFFFu) == 0x0600u && (code[i] >> 26) >= 8)
        {
            offset = 1;
        }
        if (code[i] == 0x03e00008u)                         // jr ra
        {
            break;
        }
    }
    return base && offset;
}

// The firmware 6.6x module record, as in ARK-4's module2.h.
typedef struct
{
    u32 next;
    u32 attribute;
    char name[28];
    u32 other1[7];
    u32 ent_top, ent_size;
    u32 other2[9];
    u32 text, text_size, data_size, bss_size;
} record_t;

static int IsKernelPointer(u32 p)
{
    return p >= 0x88000000u && p < 0x88400000u && (p & 3) == 0;
}

// me_wrapper's call routine: by its ID, else the one export that builds
// requests (FW 6.61 on the test PSP had the older ID 0xFA398D71).
static u32 FindCallRoutine(void)
{
    static const char *const libs[2] =
    {
        "sceMeCore_driver", "sceMeWrapper_driver"
    };
    static const u32 nids[3] = { 0xFA398D71, 0x278F2C25, 0xF702E73A };
    static u32 lists[256];
    record_t m;
    u32 find, record, at, found = 0;
    int i, j, several = 0;

    for (i = 0; i < 2; ++i)
    {
        for (j = 0; j < 3; ++j)
        {
            u32 f = (u32) sctrlHENFindFunction("sceMeCodecWrapper", libs[i],
                                               nids[j]);

            if (f != 0 && BuildsRequest(f))
            {
                return f;
            }
        }
    }

    // sceKernelFindModuleByName, then the module's exports.
    find = (u32) sctrlHENFindFunction("sceLoaderCore", "LoadCoreForKernel",
                                      0xF6B1BF0F);
    if (find == 0)
    {
        return 0;
    }
    record = KernelCall((void *) find, (u32) "sceMeCodecWrapper", 0, 0, 0);
    if (!IsKernelPointer(record))
    {
        return 0;
    }
    ReadKernel((u32 *) &m, record, sizeof(m) / 4);
    if (!IsKernelPointer(m.ent_top) || m.ent_size > 0x400)
    {
        return 0;
    }

    for (at = m.ent_top; at < m.ent_top + m.ent_size; )
    {
        u32 e[4];
        int functions, total;

        ReadKernel(e, at, 4);
        functions = e[2] >> 16;
        total = functions + ((e[2] >> 8) & 0xFF);
        if (total * 2 <= 256 && IsKernelPointer(e[3]))
        {
            ReadKernel(lists, e[3], total * 2);
            for (j = 0; j < functions; ++j)
            {
                u32 f = lists[total + j];

                if (IsKernelPointer(f) && BuildsRequest(f))
                {
                    several |= found != 0 && found != f;
                    found = f;
                }
            }
        }
        if ((e[2] & 0xFF) == 0)
        {
            break;
        }
        at += (e[2] & 0xFF) * 4;
    }

    return several ? 0 : found;
}

// Restart Sony's Media Engine program with every bus clock bit on, DMA
// included (the idea of MIST's mistRefreshMe), through the path it takes
// after sleep. Read from the PSP-1000's program: given an address above the
// image, it copies the number of bytes at 0xbfc0071c from there to the
// start of its own memory and sets its clocks from the next words. Its
// memory is intact here, so the size is 0 (MIST copies 0x71e6c bytes over
// it). The word at 0xbfc00060 holds this model's memory setting, written by
// Sony at power-on; MIST writes a fixed 3 there, we keep it. Returns the
// status the program reports, or -101.
static int KRestart(void)
{
    u32 t;
    int i, intr;

    // li $9, 0-3, then lui a0 with the image's address.
    if ((HW(0xbfc00060) & 0xFBFFFFFCu) != 0x20090000u
     || (HW(0xbfc00064) & 0xFFFF0000u) != 0x3c040000u)
    {
        return -101;
    }

    intr = sceKernelCpuSuspendIntr();

    HW(0xbfc0071c) = 0;
    HW(0xbfc00704) = 0x1f;
    // Clock divider and ratios: saved at sleep, so maybe not set yet.
    if (HW(0xbfc00708) == 0)
    {
        HW(0xbfc00708) = 0x00010002;
    }
    if (HW(0xbfc0070c) == 0)
    {
        HW(0xbfc0070c) = 0x01ff01ff;
    }
    HW(0xbfc00064) = 0x3c048840;
    HW(0xbfc00068) = 0;
    HW(0xbfc00700) = (u32) -3;
    SYNC();

    HW(0xbd000004) = 4;
    for (i = 0; i < 100000 && HW(0xbd000004) != 0; ++i)
    {
        asm volatile("nop; nop; nop; nop");
    }
    SYNC();

    HW(0xbc10004c) |= 0x34;
    SYNC();
    HW(0xbc10004c) &= ~0x34u;
    SYNC();

    sceKernelCpuResumeIntrWithSync(intr);

    for (i = 0; i < 1000 && HW(0xbfc00700) == (u32) -3; ++i)
    {
        sceKernelDelayThread(1000);
    }
    sceKernelDelayThread(100000);

    t = HW(0xbfc00700);
    HW(0xbfc00700) = 0;
    SYNC();
    return (int) t;
}

// DMA between main memory and the Media Engine's own memory. base:
// 0xBC800180 main to ME, 0xBC8001a0 ME to main. Returns 0 when done.
static int KDma(u32 base, u32 src, u32 dst, u32 control)
{
    int i, intr;

    intr = sceKernelCpuSuspendIntr();
    HW(base + 0x10) = 0;
    SYNC();
    HW(base + 0x00) = src;
    HW(base + 0x04) = dst;
    HW(base + 0x08) = 0;
    HW(base + 0x0c) = control;
    HW(base + 0x10) = 1;
    SYNC();
    sceKernelCpuResumeIntrWithSync(intr);

    for (i = 0; i < 500 && (HW(base + 0x10) & 1) != 0; ++i)
    {
        sceKernelDelayThread(1000);
    }

    if (i == 500)
    {
        HW(base + 0x10) = 0;
        SYNC();
        return -1;
    }

    // As MIST: clear what's pending on the DMA controller.
    HW(0xBC800010) = 0xffffffff;
    HW(0xBC800008) = 0xffffffff;
    SYNC();
    return 0;
}

// 4-byte units, burst size 1; bit 24/25: source/destination is the ME.
#define DMA_CONTROL(me_bit, units) \
    (0x80000000u | (me_bit) | 2u << 21 | 2u << 18 | 1u << 15 | 1u << 12 \
     | (units))

#define PHYSICAL(p)     ((u32) (p) & 0x1FFFFFFFu)

static int ReadTable(void)
{
    sceKernelDcacheWritebackInvalidateRange(table, sizeof(table));
    if ((int) KernelCall(KDma, 0xBC8001a0, table_addr, PHYSICAL(table),
                         DMA_CONTROL(1u << 24, TABLE_WORDS)) != 0)
    {
        return 0;
    }
    sceKernelDcacheInvalidateRange(table, sizeof(table));
    return 1;
}

static int WriteTableEntry(int index, u32 value)
{
    word_out[0] = value;
    sceKernelDcacheWritebackRange(word_out, sizeof(word_out));
    return (int) KernelCall(KDma, 0xBC800180, PHYSICAL(word_out),
                            table_addr + index * 4,
                            DMA_CONTROL(1u << 25, 1)) == 0;
}

// --- Calls ---------------------------------------------------------------

// With the semaphore held. 1: the Media Engine ran func.
static int Call(void (*func)(void *), void *arg,
                const pspme_range_t *ranges, int num_ranges)
{
    u32 counter = job.counter, ret;
    int i;

    job.func = func;
    job.arg = arg;
    // What the Media Engine reads must be in main memory; the main CPU
    // writes nothing of what it writes until it has answered.
    sceKernelDcacheWritebackAll();

    ret = KernelCall((void *) call_func, TASK_INDEX, TASK_MAGIC, (u32) &job,
                     0);

    sceKernelDcacheInvalidateRange(&job, sizeof(job));
    for (i = 0; i < num_ranges; ++i)
    {
        sceKernelDcacheInvalidateRange(ranges[i].start, ranges[i].size);
    }

    if (ret != TASK_OK || job.counter != counter + 1)
    {
        me_ready = 0;
        printf("Media Engine: wrong answer (%08x, %u not %u); music renders "
               "on the main CPU from now on\n", (unsigned) ret,
               (unsigned) job.counter, (unsigned) (counter + 1));
        return 0;
    }
    return 1;
}

void PSPMe_Run(void (*func)(void *), void *arg,
               const pspme_range_t *ranges, int num_ranges)
{
    int done = 0;

    if (me_ready && me_active)
    {
        sceKernelWaitSema(sema, 1, NULL);
        if (me_ready && me_active)
        {
            // Done or not, it can't safely run twice.
            Call(func, arg, ranges, num_ranges);
            done = 1;
        }
        sceKernelSignalSema(sema, 1);
    }

    if (!done)
    {
        func(arg);
    }
}

int PSPMe_Active(void)
{
    return me_ready && me_active;
}

int PSPMe_Program(void)
{
    u32 word = 0;
    int i;

    if (program_found != -2)
    {
        return program_found;
    }
    program_found = -1;
    ReadKernel(&word, ME_IMAGE + 0x18, 1);
    for (i = 0; i < (int) (sizeof(programs) / sizeof(programs[0])); ++i)
    {
        if (programs[i].word == word)
        {
            program_index = i;
            program_found = programs[i].tested;
        }
    }
    return program_found;
}

static const char *Install(void)
{
    int i;

    call_func = FindCallRoutine();
    if (call_func == 0)
    {
        return "Sony's Media Engine driver wasn't found";
    }

    if (PSPMe_Program() < 0)
    {
        return "this Media Engine program isn't known";
    }
    table_addr = programs[program_index].table;

    task = (u32) MeTask | 0x80000000u;
    // Our code and data, for the other CPU.
    sceKernelDcacheWritebackInvalidateAll();

    if ((int) KernelCall(KRestart, 0, 0, 0, 0) == -101)
    {
        return "its boot code isn't the one known";
    }
    if (!ReadTable())
    {
        return "its memory can't be read";
    }

    // Entries must point into Sony's program or be empty, as 13 is on a
    // PSP-1000, and the first eight are in use.
    for (i = 0; i <= TASK_INDEX + 2; ++i)
    {
        if ((table[i] & 0x1FF00000u) != (ME_IMAGE & 0x1FF00000u)
         && (table[i] != 0 || i < 8)
         && !(i == TASK_INDEX && table[i] == task))
        {
            return "its function table isn't the one known";
        }
    }

    if (!WriteTableEntry(TASK_INDEX, task) || !ReadTable()
     || table[TASK_INDEX] != task)
    {
        return "its function table can't be changed";
    }

    sema = sceKernelCreateSema("MediaEngine", 0, 1, 1, NULL);
    if (sema < 0)
    {
        return "no semaphore";
    }

    // No one else calls it before it has answered.
    for (i = 0; i < 3; ++i)
    {
        if (!Call(NULL, NULL, NULL, 0))
        {
            return "it gave a wrong answer";
        }
    }
    me_ready = 1;
    return NULL;
}

int PSPMe_Enable(int on)
{
    const char *why;

    if (!on)
    {
        me_active = 0;
        return 1;
    }
    if (!install_tried)
    {
        install_tried = 1;
        why = Install();
        if (why != NULL)
        {
            me_ready = 0;
            printf("Media Engine: not used (%s); music renders on the main "
                   "CPU\n", why);
        }
    }
    me_active = me_ready;
    return me_active;
}

int PSPMe_Start(void)
{
    int program;

    if (psp_media_engine <= 0)
    {
        return 0;
    }
    // A model whose program hasn't run here yet only when saved as on
    // (Sound Volume > MEDIA ENGINE, after a trial).
    program = PSPMe_Program();
    if (program == 0 && psp_media_engine < 2)
    {
        return 0;
    }
    return PSPMe_Enable(1);
}

// Going to sleep: wait for a call in progress (Sony's driver refuses to
// sleep during one) and hold back new ones until the resume.
void PSPMe_Suspend(void)
{
    SceUInt timeout = 200 * 1000;

    if (sema >= 0 && !suspend_held)
    {
        suspend_held = sceKernelWaitSema(sema, 1, &timeout) >= 0;
    }
}

// Sony saves the Media Engine's memory at sleep and restores it on waking;
// still, our entry is checked before it is called again.
void PSPMe_Resume(void)
{
    if (me_ready && (!ReadTable() || table[TASK_INDEX] != task))
    {
        me_ready = 0;
        printf("Media Engine: not set up after the resume; music renders on "
               "the main CPU from now on\n");
    }
    if (suspend_held)
    {
        suspend_held = 0;
        sceKernelSignalSema(sema, 1);
    }
}

#endif // __PSP__
