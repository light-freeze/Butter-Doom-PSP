//
// DoomPSP on-screen keyboard. See psp_osk.h.
//
// The system dialog draws itself with the GPU each frame, after the game's
// own frame is drawn and before it is shown (PSPVideo_PresentOverlay), so
// the last game frame (the menu) stays visible behind it.
//

#ifdef __PSP__

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspkernel.h>
#include <psputility.h>

#include "psp_osk.h"
#include "psp_video.h"

#define OSK_MAX 64

static void OskUpdate(void)
{
    if (sceUtilityOskGetStatus() == PSP_UTILITY_DIALOG_VISIBLE)
    {
        sceUtilityOskUpdate(1);
    }
}

// Doom's HUD font: '!' to '_', plus the space. Lower case becomes upper.
static int FontChar(unsigned int c)
{
    if (c >= 'a' && c <= 'z')
    {
        c = toupper(c);
    }
    return c == ' ' || (c >= 33 && c <= 95) ? (int) c : 0;
}

int PSP_OskInput(const char *desc, const char *initial, char *out,
                 int outsize)
{
    static unsigned short desc16[OSK_MAX], in16[OSK_MAX], out16[OSK_MAX];
    SceUtilityOskData data;
    SceUtilityOskParams params;
    SceCtrlData pad;
    int i, n, status, ret;

    if (!PSPVideo_Active())
    {
        // No native video to draw the dialog with: keep the initial text.
        snprintf(out, outsize, "%s", initial);
        return out[0] != '\0';
    }

    memset(desc16, 0, sizeof(desc16));
    memset(in16, 0, sizeof(in16));
    memset(out16, 0, sizeof(out16));
    for (i = 0; desc[i] != '\0' && i < OSK_MAX - 1; ++i)
    {
        desc16[i] = (unsigned char) desc[i];
    }
    for (i = 0; initial[i] != '\0' && i < OSK_MAX - 1; ++i)
    {
        in16[i] = (unsigned char) initial[i];
    }

    memset(&data, 0, sizeof(data));
    data.language = PSP_UTILITY_OSK_LANGUAGE_DEFAULT;
    data.lines = 1;
    data.unk_24 = 1;
    data.inputtype = PSP_UTILITY_OSK_INPUTTYPE_ALL;
    data.desc = desc16;
    data.intext = in16;
    data.outtextlength = OSK_MAX;
    data.outtextlimit = outsize - 1;
    data.outtext = out16;

    memset(&params, 0, sizeof(params));
    params.base.size = sizeof(params);
    sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_LANGUAGE,
                                &params.base.language);
    sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_UNKNOWN,
                                &params.base.buttonSwap);
    params.base.graphicsThread = 17;
    params.base.accessThread = 19;
    params.base.fontThread = 18;
    params.base.soundThread = 16;
    params.datacount = 1;
    params.data = &data;

    ret = sceUtilityOskInitStart(&params);
    if (ret < 0)
    {
        printf("OSK: sceUtilityOskInitStart failed (0x%08x)\n", ret);
        return 0;
    }

    for (;;)
    {
        status = sceUtilityOskGetStatus();
        if (status == PSP_UTILITY_DIALOG_NONE
         || status == PSP_UTILITY_DIALOG_FINISHED)
        {
            break;
        }
        if (status == PSP_UTILITY_DIALOG_QUIT)
        {
            sceUtilityOskShutdownStart();
        }
        PSPVideo_PresentOverlay(OskUpdate);
    }

    // Until the buttons that closed it are released (at most 2 s).
    for (i = 0; i < 120; ++i)
    {
        sceCtrlPeekBufferPositive(&pad, 1);
        if ((pad.Buttons & 0xFFFF) == 0)
        {
            break;
        }
        sceDisplayWaitVblankStart();
    }

    printf("OSK: result %d\n", data.result);
    if (data.result == PSP_UTILITY_OSK_RESULT_CANCELLED)
    {
        return 0;
    }

    // Accepted as it was: the output may be left empty.
    if (out16[0] == 0)
    {
        memcpy(out16, in16, sizeof(out16));
    }

    n = 0;
    for (i = 0; out16[i] != 0 && i < OSK_MAX && n < outsize - 1; ++i)
    {
        int c = out16[i] < 128 ? FontChar(out16[i]) : 0;

        if (c != 0)
        {
            out[n++] = (char) c;
        }
    }
    out[n] = '\0';

    // Leading/trailing spaces only.
    while (n > 0 && out[n - 1] == ' ')
    {
        out[--n] = '\0';
    }
    i = strspn(out, " ");
    memmove(out, out + i, n - i + 1);

    return out[0] != '\0';
}

#endif // __PSP__
