//
// DoomPSP game picker. See psp_launcher.h.
//
// A text list on the debug screen for now (larger pictures can replace it
// later). It runs before the engine and before the GPU is set up; the
// engine's own video init takes the display over afterwards.
//

#ifdef __PSP__

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

#include <pspctrl.h>
#include <pspdebug.h>
#include <pspdisplay.h>
#include <pspkernel.h>

#include "psp_launcher.h"

typedef struct
{
    const char *iwad;       // standard IWAD file name
    const char *title;
    int present;
} game_t;

static game_t games[] =
{
    { "doom.wad",     "Doom" },
    { "doom2.wad",    "Doom II: Hell on Earth" },
    { "tnt.wad",      "Final Doom: TNT: Evilution" },
    { "plutonia.wad", "Final Doom: The Plutonia Experiment" },
};

#define NUM_GAMES ((int) (sizeof(games) / sizeof(games[0])))

// The last game chosen, so the cursor starts there next time.
#define LAST_GAME_FILE "last_game.txt"

// Debug screen colours (0xAABBGGRR).
#define COLOR_TITLE     0xFF40C0FF      // orange
#define COLOR_TEXT      0xFFFFFFFF
#define COLOR_SELECTED  0xFF00FFFF      // yellow
#define COLOR_MISSING   0xFF606060      // gray
#define COLOR_HINT      0xFFA0A0A0

#define LIST_ROW 8      // text row of the first game

static char game_name[32];

static int FileExists(const char *name)
{
    struct stat st;

    return stat(name, &st) == 0 && !S_ISDIR(st.st_mode);
}

static void MakeDir(const char *name)
{
    struct stat st;

    if (stat(name, &st) != 0)
    {
        mkdir(name, 0777);
    }
}

static int ReadLastGame(void)
{
    char buf[32] = "";
    FILE *f = fopen(LAST_GAME_FILE, "r");
    int i;

    if (f == NULL)
    {
        return -1;
    }
    if (fgets(buf, sizeof(buf), f) == NULL)
    {
        buf[0] = '\0';
    }
    fclose(f);
    buf[strcspn(buf, "\r\n")] = '\0';

    for (i = 0; i < NUM_GAMES; ++i)
    {
        if (strcmp(buf, games[i].iwad) == 0)
        {
            return i;
        }
    }
    return -1;
}

static void WriteLastGame(int i)
{
    FILE *f = fopen(LAST_GAME_FILE, "w");

    if (f != NULL)
    {
        fprintf(f, "%s\n", games[i].iwad);
        fclose(f);
    }
}

static void DrawEntry(int i, int selected)
{
    pspDebugScreenSetXY(4, LIST_ROW + i * 2);

    if (!games[i].present)
    {
        pspDebugScreenSetTextColor(COLOR_MISSING);
        pspDebugScreenPrintf("  %-36s %-13s not found", games[i].title,
                             games[i].iwad);
    }
    else
    {
        pspDebugScreenSetTextColor(selected ? COLOR_SELECTED : COLOR_TEXT);
        pspDebugScreenPrintf("%s %-36s %-13s          ",
                             selected ? ">" : " ", games[i].title,
                             games[i].iwad);
    }
}

static void DrawScreen(int selected, int any)
{
    int i;

    pspDebugScreenClear();

    pspDebugScreenSetXY(4, 3);
    pspDebugScreenSetTextColor(COLOR_TITLE);
    pspDebugScreenPrintf("CHOCOLATE DOOM FOR PSP");
    pspDebugScreenSetXY(4, 5);
    pspDebugScreenSetTextColor(COLOR_TEXT);
    pspDebugScreenPrintf("Choose a game:");

    for (i = 0; i < NUM_GAMES; ++i)
    {
        DrawEntry(i, i == selected);
    }

    pspDebugScreenSetTextColor(COLOR_HINT);
    pspDebugScreenSetXY(4, LIST_ROW + NUM_GAMES * 2 + 2);
    if (any)
    {
        pspDebugScreenPrintf("Up/Down: choose    Cross: start    "
                             "HOME: quit");
    }
    else
    {
        pspDebugScreenPrintf("No game found. Copy doom.wad, doom2.wad, "
                             "tnt.wad or");
        pspDebugScreenSetXY(4, LIST_ROW + NUM_GAMES * 2 + 3);
        pspDebugScreenPrintf("plutonia.wad to ms0:/PSP/GAME/DOOM/. "
                             "HOME: quit");
    }

    pspDebugScreenSetXY(4, 30);
    pspDebugScreenPrintf("Music: music/<game>/    Saves: saves/<game>/");
}

// The next present game from i in direction dir, or i if there is none.
static int Step(int i, int dir)
{
    int j;

    for (j = i + dir; j >= 0 && j < NUM_GAMES; j += dir)
    {
        if (games[j].present)
        {
            return j;
        }
    }
    return i;
}

const char *PSP_ChooseGame(void)
{
    SceCtrlData pad;
    unsigned int prev;
    int selected = -1, any = 0, i;

    for (i = 0; i < NUM_GAMES; ++i)
    {
        games[i].present = FileExists(games[i].iwad);
        any |= games[i].present;
        printf("Launcher: %s %s\n", games[i].iwad,
               games[i].present ? "found" : "not found");
    }

    // The per-game folders, so it's clear where files go.
    MakeDir("music");
    MakeDir("saves");
    for (i = 0; i < NUM_GAMES; ++i)
    {
        char dir[64];
        char *dot;

        snprintf(dir, sizeof(dir), "music/%s", games[i].iwad);
        dot = strrchr(dir, '.');
        *dot = '\0';
        MakeDir(dir);
    }

    i = ReadLastGame();
    if (i >= 0 && games[i].present)
    {
        selected = i;
    }
    else if (any)
    {
        selected = Step(-1, 1);
    }

    pspDebugScreenInit();
    pspDebugScreenSetBackColor(0xFF000000);
    DrawScreen(selected, any);

    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    // Buttons already down (e.g. Cross from the XMB) don't count.
    sceCtrlReadBufferPositive(&pad, 1);
    prev = pad.Buttons;

    for (;;)
    {
        unsigned int pressed;
        int moved = selected;

        sceDisplayWaitVblankStart();
        sceCtrlReadBufferPositive(&pad, 1);
        pressed = pad.Buttons & ~prev;
        prev = pad.Buttons;

        if (!any)
        {
            continue;       // only HOME (exit callback) leaves
        }

        if (pressed & PSP_CTRL_UP)
        {
            moved = Step(selected, -1);
        }
        else if (pressed & PSP_CTRL_DOWN)
        {
            moved = Step(selected, 1);
        }
        else if (pressed & (PSP_CTRL_CROSS | PSP_CTRL_START))
        {
            break;
        }

        if (moved != selected)
        {
            DrawEntry(selected, 0);
            DrawEntry(moved, 1);
            selected = moved;
        }
    }

    WriteLastGame(selected);
    printf("Launcher: starting %s (%s)\n", games[selected].title,
           games[selected].iwad);

    // Leave a black screen until the engine's video takes over.
    pspDebugScreenClear();
    pspDebugScreenSetXY(4, 15);
    pspDebugScreenSetTextColor(COLOR_HINT);
    pspDebugScreenPrintf("Loading %s...", games[selected].title);

    return games[selected].iwad;
}

void PSP_SetGameName(const char *iwadname)
{
    char *dot;

    snprintf(game_name, sizeof(game_name), "%s", iwadname);
    dot = strrchr(game_name, '.');
    if (dot != NULL)
    {
        *dot = '\0';
    }
}

const char *PSP_GameName(void)
{
    return game_name[0] != '\0' ? game_name : NULL;
}

// Move one file, by rename or else copy and delete.
static int MoveFile(const char *from, const char *to)
{
    FILE *in, *out;
    char buf[4096];
    size_t n;
    int ok = 1;

    if (rename(from, to) == 0)
    {
        return 1;
    }

    in = fopen(from, "rb");
    if (in == NULL)
    {
        return 0;
    }
    out = fopen(to, "wb");
    if (out == NULL)
    {
        fclose(in);
        return 0;
    }
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0)
    {
        ok &= fwrite(buf, 1, n, out) == n;
    }
    ok &= fclose(out) == 0;
    fclose(in);

    if (ok)
    {
        remove(from);
    }
    else
    {
        remove(to);
    }
    return ok;
}

void PSP_MoveOldSaves(const char *savedir)
{
    int slot;

    if (PSP_GameName() == NULL || strcmp(PSP_GameName(), "doom") != 0)
    {
        return;
    }

    // Saves in the EBOOT folder came from Doom, the only game run there
    // before per-game folders.
    for (slot = 0; slot < 8; ++slot)
    {
        char from[32], to[256];

        snprintf(from, sizeof(from), "doomsav%d.dsg", slot);
        snprintf(to, sizeof(to), "%sdoomsav%d.dsg", savedir, slot);

        if (FileExists(from) && !FileExists(to))
        {
            printf("Launcher: moving %s to %s: %s\n", from, to,
                   MoveFile(from, to) ? "done" : "failed");
        }
    }
}

#endif // __PSP__
