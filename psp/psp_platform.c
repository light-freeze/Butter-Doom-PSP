//
// DoomPSP platform layer: module setup, exit callback, logging, memory.
//

#ifdef __PSP__

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <pspctrl.h>
#include <pspdebug.h>
#include <pspdisplay.h>
#include <pspiofilemgr.h>
#include <pspkernel.h>
#include <psploadexec_kernel.h>
#include <psppower.h>

#include "SDL.h"

#include "config.h"

#include "psp_me.h"
#include "psp_mp3music.h"
#include "psp_platform.h"
#include "psp_sysbuttons.h"

// We provide main() ourselves (SDL_MAIN_HANDLED in i_main.c), so the module
// header normally supplied by libSDL2main lives here.
PSP_MODULE_INFO("DoomPSP", PSP_MODULE_USER, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);
// The BSP renderer recurses; give the main thread a generous stack.
PSP_MAIN_THREAD_STACK_SIZE_KB(512);
// Hand nearly all user memory to malloc (the zone is malloc'd). The rest is
// left for thread stacks (SDL audio, callbacks) and kernel allocations.
PSP_HEAP_SIZE_KB(-2048);

#define LOG_NAME "doompsp_log.txt"

static char log_path[256] = LOG_NAME;

static int ExitCallback(int arg1, int arg2, void *common)
{
    // Its callbacks point into our memory, which is about to go.
    PSP_SysButtonsShutdown();
    fflush(stdout);
    sceKernelExitGame();
    return 0;
}

// Suspend (power switch) and resume. Memory stick reads in progress fail,
// files open before the suspend may be unreadable after it, and the Media
// Engine is reset, so the MP3 decoder's handle is lost. The music thread
// closes its song here and reopens it on resume; WAD reads retry
// (w_file_stdc.c). The game clock skips the time spent suspended.
static volatile int power_suspended;
static volatile unsigned int suspend_start_ms, suspended_ms;
static volatile unsigned int resume_count;

unsigned int PSP_Ticks(void)
{
    return (unsigned int) (sceKernelGetSystemTimeWide() / 1000);
}

static int PowerCallback(int unknown, int info, void *common)
{
    if ((info & (PSP_POWER_CB_SUSPENDING | PSP_POWER_CB_STANDBY))
     && !power_suspended)
    {
        suspend_start_ms = PSP_Ticks();
        power_suspended = 1;
        PSPMp3_Suspend();       // waits (briefly) for the song to close
        PSPMe_Suspend();        // and for a call to the Media Engine
    }
    else if ((info & PSP_POWER_CB_RESUME_COMPLETE) && power_suspended)
    {
        suspended_ms += PSP_Ticks() - suspend_start_ms;
        power_suspended = 0;
        ++resume_count;
        PSPMe_Resume();
        PSPMp3_Resume();
    }

    return 0;
}

unsigned int PSP_AdjustTicks(unsigned int ticks)
{
    // Between suspend and resume (and in the moments after waking, before
    // the resume callback has run) the clock stands still.
    if (power_suspended)
    {
        ticks = suspend_start_ms;
    }
    return ticks - suspended_ms;
}

unsigned int PSP_ResumeCount(void)
{
    return resume_count;
}

static int CallbackThread(SceSize args, void *argp)
{
    int cb = sceKernelCreateCallback("ExitCallback", ExitCallback, NULL);
    int pcb;

    sceKernelRegisterExitCallback(cb);

    pcb = sceKernelCreateCallback("PowerCallback", PowerCallback, NULL);
    if (pcb >= 0)
    {
        scePowerRegisterCallback(-1, pcb);
    }

    sceKernelSleepThreadCB();
    return 0;
}

// The EBOOT's own path (argv[0]), and whether exit() should start it again
// (Quit Game returns to the game picker) instead of going to the XMB.
static char eboot_path[256];
static int restart_requested;

// ARK-4 (psp_sysctrl.S). Raises the permission level itself, so a game can
// call it; ARK's own xMenu launches homebrew this way.
int sctrlKernelLoadExecVSHWithApitype(int apitype, const char *file,
                                      struct SceKernelLoadExecVSHParam *param);

#define APITYPE_MS2     0x141   // homebrew on the memory stick
#define APITYPE_EF2     0x152   // homebrew on a PSP Go's internal storage

const char *PSP_EbootPath(void)
{
    return eboot_path[0] != '\0' ? eboot_path : "EBOOT.PBP";
}

void PSP_RequestRestart(void)
{
    restart_requested = 1;
}

// Starts this EBOOT again from the beginning if PSP_RequestRestart was
// called. Only returns if not requested or if that failed.
void PSP_RestartIfRequested(void)
{
    struct SceKernelLoadExecVSHParam param;
    char prev[sizeof(log_path) + 8];
    char *dot;
    int ret, apitype;

    if (!restart_requested || eboot_path[0] == '\0')
    {
        return;
    }

    printf("Restarting %s for the game picker\n", eboot_path);
    fflush(stdout);

    // The new run starts a new log: keep this one as doompsp_log_prev.txt.
    snprintf(prev, sizeof(prev), "%s", log_path);
    dot = strrchr(prev, '.');
    if (dot != NULL)
    {
        snprintf(dot, sizeof(prev) - (dot - prev), "_prev.txt");
        sceIoRemove(prev);
        sceIoRename(log_path, prev);
    }

    // sceKernelLoadExec refuses this from a game (0x80020149, illegal
    // permission: hardware test on ARK-4).
    apitype = strncmp(eboot_path, "ef0:", 4) == 0 ? APITYPE_EF2
                                                  : APITYPE_MS2;
    memset(&param, 0, sizeof(param));
    param.size = sizeof(param);
    param.args = strlen(eboot_path) + 1;
    param.argp = eboot_path;
    param.key = "game";
    ret = sctrlKernelLoadExecVSHWithApitype(apitype, eboot_path, &param);

    printf("Restart: sctrlKernelLoadExecVSHWithApitype(0x%x) failed "
           "(0x%08x); exiting\n", apitype, ret);
    fflush(stdout);
}

// exit() returns to the XMB through here. Registered first, so it runs
// after all of the game's own atexit handlers.
// Note: pspsdk's libcglue exit() goes straight to _exit without running
// atexit handlers, so this may never run; don't put anything needed here
// (the restart is called from I_Quit instead).
static void ExitToXMB(void)
{
    fflush(stdout);
    sceKernelExitGame();
}

// Every write opens, appends and closes the log file. Slower than a normal
// FILE, but the memory stick only records a file's new length when it is
// closed, so this is the only way the log survives a crash intact.
static int LogWrite(void *cookie, const char *buf, int n)
{
    SceUID fd = sceIoOpen(log_path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND,
                          0777);

    if (fd >= 0)
    {
        sceIoWrite(fd, buf, n);
        sceIoClose(fd);
    }

    return n;
}

void PSP_LogAppend(const char *buf, int len)
{
    LogWrite(NULL, buf, len);
}

static void InitLog(void)
{
    SceUID fd;
    FILE *log;

    // Start each run with an empty log.
    fd = sceIoOpen(log_path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (fd >= 0)
    {
        sceIoClose(fd);
    }

    log = fwopen(NULL, LogWrite);
    if (log == NULL)
    {
        return;
    }

    setvbuf(log, NULL, _IOLBF, 1024);

    // One stream for both, so nothing written to stderr (I_Error) is lost.
    stdout = log;
    stderr = log;
}

void PSP_Init(int argc, char **argv)
{
    char dir[200];
    char *slash;
    int th;

    th = sceKernelCreateThread("ExitCallbackThread", CallbackThread,
                               0x11, 0xFA0, 0, NULL);
    if (th >= 0)
    {
        sceKernelStartThread(th, 0, NULL);
    }

    atexit(ExitToXMB);

    // argv[0] is e.g. "ms0:/PSP/GAME/BUTTERDOOM/EBOOT.PBP". Work from its folder:
    // IWADs, config, saves and the log all live next to the EBOOT.
    if (argc > 0 && argv[0] != NULL)
    {
        if (strchr(argv[0], ':') != NULL)
        {
            snprintf(eboot_path, sizeof(eboot_path), "%s", argv[0]);
        }
        snprintf(dir, sizeof(dir), "%s", argv[0]);
        slash = strrchr(dir, '/');
        if (slash != NULL)
        {
            *slash = '\0';
            chdir(dir);
            snprintf(log_path, sizeof(log_path), "%s/%s", dir, LOG_NAME);
        }
    }

    InitLog();
    printf("Butter Doom %s (Chocolate Doom %s)\n", BUTTER_VERSION,
           PACKAGE_VERSION);

    // Homebrew starts at 222 MHz; Doom needs the full 333.
    if (scePowerSetClockFrequency(333, 333, 166) < 0)
    {
        printf("PSP_Init: failed to set 333 MHz\n");
    }

}

void PSP_Trace(const char *step)
{
    printf("[trace] %s (largest free block %u KiB)\n", step,
           (unsigned int) (PSP_LargestFreeBlock() / 1024));
}

void PSP_ShowError(const char *msg)
{
    SceCtrlData pad;
    unsigned int prev = 0xFFFFFFFF;
    int frames;

    pspDebugScreenInit();
    pspDebugScreenSetBackColor(0xFF000000);
    pspDebugScreenSetTextColor(0xFFFFFFFF);
    pspDebugScreenClear();
    pspDebugScreenPrintf("Chocolate Doom has stopped with an error:\n\n");
    pspDebugScreenSetTextColor(0xFF4040FF);
    pspDebugScreenPrintf("%s\n\n", msg);
    pspDebugScreenSetTextColor(0xFFFFFFFF);
    pspDebugScreenPrintf("The message is also in " LOG_NAME ".\n");
    pspDebugScreenPrintf("Press any button to return to the XMB.\n");

    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_DIGITAL);

    // Wait for a new press (ignore buttons already held), at most ~60 s.
    for (frames = 0; frames < 60 * 60; ++frames)
    {
        sceCtrlReadBufferPositive(&pad, 1);
        if (pad.Buttons & ~prev)
        {
            break;
        }
        prev = pad.Buttons;
    }
}

size_t PSP_LargestFreeBlock(void)
{
    size_t lo = 0, hi = 64 * 1024 * 1024;

    // Binary search to 64 KiB precision.
    while (hi - lo > 64 * 1024)
    {
        size_t mid = lo + (hi - lo) / 2;
        void *p = malloc(mid);

        if (p != NULL)
        {
            free(p);
            lo = mid;
        }
        else
        {
            hi = mid;
        }
    }

    return lo;
}

#endif // __PSP__
