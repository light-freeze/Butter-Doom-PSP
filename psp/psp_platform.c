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
#include <psppower.h>

#include "psp_platform.h"
#include "psp_perf.h"   // PERF-LOG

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
    fflush(stdout);
    sceKernelExitGame();
    return 0;
}

static int CallbackThread(SceSize args, void *argp)
{
    int cb = sceKernelCreateCallback("ExitCallback", ExitCallback, NULL);

    sceKernelRegisterExitCallback(cb);
    sceKernelSleepThreadCB();
    return 0;
}

// exit() returns to the XMB through here. Registered first, so it runs
// after all of the game's own atexit handlers.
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

    // argv[0] is e.g. "ms0:/PSP/GAME/DOOM/EBOOT.PBP". Work from its folder:
    // IWADs, config, saves and the log all live next to the EBOOT.
    if (argc > 0 && argv[0] != NULL)
    {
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

    // Homebrew starts at 222 MHz; Doom needs the full 333.
    if (scePowerSetClockFrequency(333, 333, 166) < 0)
    {
        printf("PSP_Init: failed to set 333 MHz\n");
    }

    PERF_INIT();   // PERF-LOG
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
