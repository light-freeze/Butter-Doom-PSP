//
// DoomPSP platform layer: module setup, exit callback, logging, memory.
//

#ifdef __PSP__

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <pspkernel.h>

#include "psp_platform.h"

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

static int ExitCallback(int arg1, int arg2, void *common)
{
    fflush(stdout);
    fflush(stderr);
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
    fflush(stderr);
    sceKernelExitGame();
}

void PSP_Init(int argc, char **argv)
{
    char dir[256];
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
        }
    }

    // Nothing else captures stdout on hardware. Line buffering keeps the
    // log complete up to a crash; the game prints little after startup.
    // Truncate once, then open both streams in append mode so they don't
    // overwrite each other (there is no dup2 on the PSP).
    {
        FILE *f = fopen(LOG_NAME, "w");

        if (f != NULL)
        {
            fclose(f);
        }
    }
    if (freopen(LOG_NAME, "a", stdout) != NULL)
    {
        setvbuf(stdout, NULL, _IOLBF, 0);
    }
    if (freopen(LOG_NAME, "a", stderr) != NULL)
    {
        setvbuf(stderr, NULL, _IONBF, 0);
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
