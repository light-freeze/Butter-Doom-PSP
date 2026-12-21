//
// DoomPSP: the system buttons (music note, screen, volume up and down) as
// game buttons; see psp_sysbuttons.h.
//
// The controller driver keeps registered callbacks in slots of
//     { button mask, callback, gp, argument }
// and calls them from its vblank interrupt when a watched button changes,
// with gp set to the owner's value. On 6.6x sceImpose registers two: one for
// Home/Screen/Note/Disc and one for Vol+/Vol-. They are found by scanning the
// driver's data for a callback pointer into impose's code, preceded by a
// plausible button mask and followed by impose's gp, and our wrapper is
// stored in their place (one store each, so an interrupt sees one or the
// other). As Remapper's plugin/src/sysbtn.c, but from user mode: the
// install runs in kernel mode through ARK-4's kubridge (kuKernelCall), as
// DiabloPSP's psp_note.cpp does.
//

#ifdef __PSP__

#include <stdio.h>

#include <kubridge.h>
#include <pspkernel.h>

#include "psp_sysbuttons.h"

// ARK-4 (psp_sysctrl.S).
void *sctrlHENFindFunction(const char *module, const char *library,
                           unsigned int nid);

#define BTN_VOLUP       0x00100000u
#define BTN_VOLDOWN     0x00200000u
#define BTN_SCREEN      0x00400000u
#define BTN_NOTE        0x00800000u
#define OUR_BUTTONS     (BTN_VOLUP | BTN_VOLDOWN | BTN_SCREEN | BTN_NOTE)
// What such a mask may contain: Home, Hold, Wlan, remote, volume, screen,
// note, disc, memory stick.
#define SPECIAL_BITS    0x03FF0000u

#define MAX_SLOTS       4

// Firmware 6.6x module record (as in ARK-4 common/include/module2.h).
typedef struct
{
    unsigned char before[0x68];
    unsigned int gp;
    unsigned int text;
    unsigned int text_size;
    unsigned int data_size;
    unsigned int bss_size;
} fw_module_t;

typedef void (*btn_callback_t)(unsigned int now, unsigned int before,
                               void *arg);

// Written by the kernel-mode install, read by the wrappers.
static volatile unsigned int *volatile slot_at[MAX_SLOTS];
static volatile unsigned int slot_orig[MAX_SLOTS];
static volatile unsigned int slot_mask[MAX_SLOTS];
static volatile int slot_count;

// Our buttons as the last callbacks saw them, and presses counted (a press
// and release between two reads still counts).
static volatile unsigned int held;
static volatile unsigned int presses[PSP_SYSBTN_COUNT];
static unsigned int handled[PSP_SYSBTN_COUNT];

static volatile unsigned int blocked;   // hidden from the system
static unsigned int blocked_bits;       // the same, PSP_SYSBTN_* bits

static const unsigned int button_bit[PSP_SYSBTN_COUNT] =
{
    BTN_NOTE, BTN_SCREEN, BTN_VOLUP, BTN_VOLDOWN,       // PSP_SYSBTN_* order
};

static unsigned int Physical(unsigned int address)
{
    return address & 0x1FFFFFFF;
}

static unsigned int KernelAddress(const void *pointer)
{
    return (unsigned int) pointer | 0x80000000;
}

// From here to Remove: kernel mode, no system calls. The wrappers run in the
// vblank interrupt with impose's gp (built with -G0: nothing uses gp).

static inline __attribute__((always_inline))
void Wrap(int i, unsigned int now, unsigned int before, void *arg)
{
    unsigned int mask = slot_mask[i];
    unsigned int mine = mask & OUR_BUTTONS;
    unsigned int down = now & ~before & mine;
    unsigned int hide = blocked & mask;

    held = (held & ~mine) | (now & mine);
    if (down & BTN_NOTE)
    {
        presses[0] = presses[0] + 1;
    }
    if (down & BTN_SCREEN)
    {
        presses[1] = presses[1] + 1;
    }
    if (down & BTN_VOLUP)
    {
        presses[2] = presses[2] + 1;
    }
    if (down & BTN_VOLDOWN)
    {
        presses[3] = presses[3] + 1;
    }

    if (hide != 0)
    {
        // Nothing else this callback watches changed: don't call it.
        if (((now ^ before) & mask & ~hide) == 0)
        {
            return;
        }
        now &= ~hide;
        before &= ~hide;
    }
    ((btn_callback_t) slot_orig[i])(now, before, arg);
}

// One entry point per slot: the arguments don't say which slot it is.
static void Wrap0(unsigned int n, unsigned int b, void *a) { Wrap(0, n, b, a); }
static void Wrap1(unsigned int n, unsigned int b, void *a) { Wrap(1, n, b, a); }
static void Wrap2(unsigned int n, unsigned int b, void *a) { Wrap(2, n, b, a); }
static void Wrap3(unsigned int n, unsigned int b, void *a) { Wrap(3, n, b, a); }

static unsigned int WrapperAddress(int i)
{
    static const btn_callback_t entry[MAX_SLOTS] =
    {
        Wrap0, Wrap1, Wrap2, Wrap3,
    };

    return KernelAddress((const void *) entry[i]);
}

static int Install(const fw_module_t *controller, const fw_module_t *impose)
{
    unsigned int text_end = controller->text + controller->text_size;
    unsigned int begin = (text_end + 3) & ~3u;
    unsigned int end = text_end + controller->data_size
                     + controller->bss_size;
    unsigned int impose_end = impose->text + impose->text_size;
    volatile unsigned int *found[MAX_SLOTS];
    unsigned int at;
    int n = 0, i;

    if ((controller->text & 0x80000000) == 0
     || (impose->text & 0x80000000) == 0
     || end - controller->text > 0x40000 || impose->text_size > 0x40000)
    {
        return -1;
    }

    // Find every slot first; change nothing unless the picture is sane.
    for (at = begin + 4; at + 8 <= end; at += 4)
    {
        volatile unsigned int *candidate = (volatile unsigned int *) at;
        unsigned int callback = candidate[0];
        unsigned int buttons = candidate[-1];

        if ((callback & 3) != 0
         || Physical(callback) < Physical(impose->text)
         || Physical(callback) >= Physical(impose_end))
        {
            continue;
        }
        if (buttons == 0 || (buttons & ~SPECIAL_BITS) != 0
         || Physical(candidate[1]) != Physical(impose->gp))
        {
            continue;
        }
        if ((buttons & OUR_BUTTONS) == 0)
        {
            continue;       // watches none of ours: left alone
        }
        if (n == MAX_SLOTS)
        {
            return -2;
        }
        found[n++] = candidate;
    }
    if (n == 0)
    {
        return -3;
    }

    for (i = 0; i < n; ++i)
    {
        slot_orig[i] = found[i][0];
        slot_mask[i] = found[i][-1];
        slot_at[i] = found[i];
    }
    slot_count = n;
    asm volatile("sync");
    for (i = 0; i < n; ++i)
    {
        found[i][0] = WrapperAddress(i);
    }
    return n;
}

static int Remove(void)
{
    int i;

    for (i = 0; i < slot_count; ++i)
    {
        if (slot_at[i] != NULL && *slot_at[i] == WrapperAddress(i))
        {
            *slot_at[i] = slot_orig[i];
        }
        slot_at[i] = NULL;
    }
    slot_count = 0;
    return 0;
}

// Back in user mode.

static int KernelCall(unsigned int function, unsigned int arg1,
                      unsigned int arg2)
{
    struct KernelCallArg args = {0};
    int result;

    args.arg1 = arg1;
    args.arg2 = arg2;
    result = kuKernelCall((void *) function, &args);
    return result < 0 ? result : (int) args.ret1;
}

void PSP_SysButtonsInit(void)
{
    unsigned int find, controller, impose;
    int result, i;

    if (slot_count > 0)
    {
        return;
    }

    // The game picker may have used them before: forget a button that was
    // down when they were put back, and its presses.
    held = 0;
    for (i = 0; i < PSP_SYSBTN_COUNT; ++i)
    {
        handled[i] = presses[i];
    }

    // sceKernelFindModuleByName (LoadCoreForKernel).
    find = (unsigned int) sctrlHENFindFunction("sceLoaderCore",
                                               "LoadCoreForKernel",
                                               0xF6B1BF0F);
    if (find == 0)
    {
        printf("System buttons: can't look up modules; they stay the "
               "system's\n");
        return;
    }

    sceKernelDcacheWritebackAll();
    controller = KernelCall(find, KernelAddress("sceController_Service"), 0);
    impose = KernelCall(find, KernelAddress("sceImpose_Driver"), 0);
    // Kernel RAM, and not an error code (0x80020000 and the like).
    if ((controller & 0xF8000003) != 0x88000000
     || (impose & 0xF8000003) != 0x88000000)
    {
        printf("System buttons: modules not found (0x%08x, 0x%08x); they "
               "stay the system's\n", controller, impose);
        return;
    }

    result = KernelCall(KernelAddress((const void *) Install),
                        controller, impose);
    if (slot_count == 0)
    {
        printf("System buttons: not found (result %d); they stay the "
               "system's\n", result);
    }
}

void PSP_SysButtonsShutdown(void)
{
    if (slot_count > 0)
    {
        PSP_SysButtonsSetBlocked(0);
        KernelCall(KernelAddress((const void *) Remove), 0, 0);
    }
}

unsigned int PSP_SysButtonsRead(void)
{
    unsigned int now = held, result = 0;
    int i;

    for (i = 0; i < PSP_SYSBTN_COUNT; ++i)
    {
        unsigned int count = presses[i];

        if ((now & button_bit[i]) != 0 || count != handled[i])
        {
            result |= 1u << i;
        }
        handled[i] = count;
    }
    // The others are the system's: not game buttons.
    return result & blocked_bits;
}

void PSP_SysButtonsSetBlocked(unsigned int bits)
{
    unsigned int mask = 0;
    int i;

    for (i = 0; i < PSP_SYSBTN_COUNT; ++i)
    {
        if (bits & (1u << i))
        {
            mask |= button_bit[i];
        }
    }
    blocked = mask;
    blocked_bits = bits;
}

#endif // __PSP__
