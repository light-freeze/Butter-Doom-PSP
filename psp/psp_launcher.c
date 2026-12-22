//
// DoomPSP game picker. See psp_launcher.h.
//
// Four tiles across the screen, one per game, over the selected game's
// background (the user's built-in picture, else its tile picture).
// A tile's picture is launcher/<game>.png if
// the player has put one there (any size; cropped to fit), otherwise the
// game's own title screen (TITLEPIC) read from its WAD with the WAD's
// palette. Text uses Doom's HUD font from the first WAD found, or the debug
// font if there is none.
//
// It runs before the engine and before the GPU is set up, so it draws in
// software into a RAM canvas and copies that to the display. Everything is
// freed before returning, so the engine's zone (sized from the largest free
// block) doesn't shrink.
//

#ifdef __PSP__

#include <ctype.h>
#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <dirent.h>

#include <png.h>

#include <pspaudio.h>
#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspge.h>
#include <pspkernel.h>

#include "config.h"

#include "psp_art.h"
#include "psp_gus.h"
#include "psp_launcher.h"
#include "psp_mp3music.h"
#include "psp_platform.h"
#include "psp_sysbuttons.h"
#include "psp_video.h"

typedef struct
{
    int pos, len;           // in the WAD file; len 0: absent
} lump_t;

typedef struct
{
    const char *iwad;       // standard IWAD file name
    const char *name;       // folder name: saves/<name>/, music/<name>/
    const char *title;      // full title, for the log
    const char *label;      // under the tile
    const char *music;      // music lump played while highlighted
    const char *shareware;  // run instead if iwad is missing, or NULL
    const char *file;       // the file the tile runs (iwad or shareware)
    int present;
    char music_path[192];   // its music pack .mp3 (absolute), or ""
    lump_t song;            // music, for when there is no .mp3
    lump_t gus_map;         // DMXGUS
    lump_t genmidi;
} game_t;

// The Doom tile falls back to the shareware doom1.wad, which shares Doom's
// folders (D_SaveGameIWADName gives doom.wad for both).
static game_t games[] =
{
    { "doom.wad",     "doom",     "DOOM",                               "DOOM",     "D_E1M1",   "doom1.wad" },
    { "doom2.wad",    "doom2",    "DOOM II: HELL ON EARTH",             "DOOM II",  "D_IN_CIT" },
    { "tnt.wad",      "tnt",      "FINAL DOOM: TNT: EVILUTION",         "TNT",      "D_RUNNIN" },
    { "plutonia.wad", "plutonia", "FINAL DOOM: THE PLUTONIA EXPERIMENT", "PLUTONIA", "D_RUNNIN" },
};

// The tile runs the shareware WAD (no -file over it: vanilla refuses).
static int IsShareware(int i)
{
    return games[i].shareware != NULL && games[i].file == games[i].shareware;
}

// name is one of the tile's files.
static int IsGameFile(int i, const char *name)
{
    return strcasecmp(name, games[i].iwad) == 0
        || (games[i].shareware != NULL
            && strcasecmp(name, games[i].shareware) == 0);
}

#define NUM_GAMES ((int) (sizeof(games) / sizeof(games[0])))

// The last game chosen, so the cursor starts there next time.
#define LAST_GAME_FILE "last_game.txt"
#define EXTRA_CONFIG PROGRAM_PREFIX "doom.cfg"     // d_main.c

#define SCREEN_W    480
#define SCREEN_H    272
#define BUF_W       512     // display line stride in pixels

// Layout.
#define TILE_W      72      // 4:3, like the title screens
#define TILE_H      54
#define TILE_GAP    6
#define TILE_X0     ((SCREEN_W - (NUM_GAMES * TILE_W \
                                  + (NUM_GAMES - 1) * TILE_GAP)) / 2)
#define TILE_Y      (SCREEN_H - 6 - TILE_H)     // 6 px from the bottom (user, 2026-12-18)
#define TILE_RAISE  6       // the selected tile sits this much higher
#define BORDER      3
#define HINT_CY     252     // centre row of the custom list's button hints
#define TOP_HINT_CY 20      // the picker's hint, top right (user, 2026-12-17)
#define MESSAGE_CY  168     // "no game found", above the tiles

// Colours are 0xAABBGGRR (the PSP's 8888 layout, PNG RGBA bytes too).
#define RGB(r, g, b) (0xFF000000u | ((b) << 16) | ((g) << 8) | (r))
#define COLOR_BORDER    RGB(255, 200, 40)
#define COLOR_MISSING   RGB(40, 40, 40)

typedef unsigned int pixel32;

// An RGBA picture and the shape it is meant to be shown at (Doom's 320x200
// pictures are 4:3 on screen, so their pixels aren't square).
typedef struct
{
    int w, h;
    float aspect;           // displayed width / height
    int ox, oy;             // a patch's left/top offsets (drawn at x-ox, y-oy)
    pixel32 *pix;
} image_t;

typedef struct
{
    image_t backdrop;       // the whole picture, at most SCREEN_W x SCREEN_H
    image_t tile;           // TILE_W x TILE_H
} game_art_t;

static game_art_t art[NUM_GAMES];

// The user's built-in backgrounds (psp_art.h), 480x272, one per game in
// games[] order; without one the backdrop is the tile's picture.
static const char *const backdrop_art[NUM_GAMES] =
{
    "doom_bg", "doom_2_bg", "tnt_bg", "plutonia_bg",
};

// Doom's HUD font, '!' to '_' (STCFN033-095).
#define FONT_FIRST  33
#define FONT_COUNT  63
static image_t font[FONT_COUNT];
static int have_font;

// The debug screen's 8x8 font (libpspdebug), when no WAD has a font.
extern unsigned char msx[];

static pixel32 *canvas;     // BUF_W x SCREEN_H

// DrawText: the HUD font in Remapper's text colour instead of its own red.
static int text_white;

static char game_name[32];

// A custom WAD chosen from the Triangle list: its name (file name without
// the extension) replaces the game's for saves/<name>/ and music/<name>/;
// a PWAD is loaded with -file over its base IWAD.
static char custom_name[32];
static char custom_pwad[80];
static char custom_base[16];    // the PWAD's base game's folder name

//
// Files.
//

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

// The WAD file chosen last time (a tile's IWAD or a custom list entry).
static void ReadLastFile(char *buf, int size)
{
    FILE *f = fopen(LAST_GAME_FILE, "r");

    buf[0] = '\0';
    if (f == NULL)
    {
        return;
    }
    if (fgets(buf, size, f) == NULL)
    {
        buf[0] = '\0';
    }
    fclose(f);
    buf[strcspn(buf, "\r\n")] = '\0';
}

static int ReadLastGame(void)
{
    char buf[80];
    int i;

    ReadLastFile(buf, sizeof(buf));
    for (i = 0; i < NUM_GAMES; ++i)
    {
        if (IsGameFile(i, buf))
        {
            return i;
        }
    }
    return -1;
}

static void WriteLastFile(const char *file)
{
    FILE *f = fopen(LAST_GAME_FILE, "w");

    if (f != NULL)
    {
        fprintf(f, "%s\n", file);
        fclose(f);
    }
}

//
// WAD lumps.
//

typedef struct
{
    FILE *f;
    int numlumps;
    unsigned char *dir;     // 16 bytes per lump: pos, size, name[8]
} wad_t;

static int ReadLE32(const unsigned char *p)
{
    return p[0] | (p[1] << 8) | (p[2] << 16) | (p[3] << 24);
}

static int ReadLE16(const unsigned char *p)
{
    return (short) (p[0] | (p[1] << 8));
}

static int WadOpen(wad_t *wad, const char *path)
{
    unsigned char header[12];
    int dirpos;

    memset(wad, 0, sizeof(*wad));
    wad->f = fopen(path, "rb");
    if (wad->f == NULL)
    {
        return 0;
    }

    if (fread(header, 1, 12, wad->f) != 12 || memcmp(header + 1, "WAD", 3))
    {
        fclose(wad->f);
        return 0;
    }

    wad->numlumps = ReadLE32(header + 4);
    dirpos = ReadLE32(header + 8);
    wad->dir = malloc(wad->numlumps * 16);
    if (wad->dir == NULL || fseek(wad->f, dirpos, SEEK_SET) != 0
     || fread(wad->dir, 16, wad->numlumps, wad->f)
          != (size_t) wad->numlumps)
    {
        free(wad->dir);
        fclose(wad->f);
        return 0;
    }

    return 1;
}

static void WadClose(wad_t *wad)
{
    free(wad->dir);
    fclose(wad->f);
}

// The named lump, malloc'd (NULL if absent); *size gets its length.
static unsigned char *WadRead(wad_t *wad, const char *name, int *size)
{
    int i;

    // Last match wins, as in the engine.
    for (i = wad->numlumps - 1; i >= 0; --i)
    {
        const unsigned char *d = wad->dir + i * 16;

        if (strncasecmp((const char *) d + 8, name, 8) == 0)
        {
            int len = ReadLE32(d + 4);
            unsigned char *buf = malloc(len > 0 ? len : 1);

            if (buf == NULL || fseek(wad->f, ReadLE32(d), SEEK_SET) != 0
             || fread(buf, 1, len, wad->f) != (size_t) len)
            {
                free(buf);
                return NULL;
            }
            *size = len;
            return buf;
        }
    }

    return NULL;
}

// Where the named lump is.
static lump_t WadFind(const wad_t *wad, const char *name)
{
    lump_t lump = {0, 0};
    int i;

    for (i = wad->numlumps - 1; i >= 0; --i)
    {
        const unsigned char *d = wad->dir + i * 16;

        if (strncasecmp((const char *) d + 8, name, 8) == 0)
        {
            lump.pos = ReadLE32(d);
            lump.len = ReadLE32(d + 4);
            break;
        }
    }
    return lump;
}

// A lump found by WadFind, malloc'd, or NULL.
static unsigned char *ReadLump(FILE *f, lump_t lump)
{
    unsigned char *buf = lump.len > 0 ? malloc(lump.len) : NULL;

    if (buf != NULL
     && (fseek(f, lump.pos, SEEK_SET) != 0
      || fread(buf, 1, lump.len, f) != (size_t) lump.len))
    {
        free(buf);
        buf = NULL;
    }
    return buf;
}

static int ReadPalette(wad_t *wad, pixel32 *pal)
{
    int size, i;
    unsigned char *p = WadRead(wad, "PLAYPAL", &size);

    if (p == NULL || size < 768)
    {
        free(p);
        return 0;
    }
    for (i = 0; i < 256; ++i)
    {
        pal[i] = RGB(p[i * 3], p[i * 3 + 1], p[i * 3 + 2]);
    }
    free(p);
    return 1;
}

// A Doom picture (patch) to RGBA, transparent where it has no pixels.
static int DecodePatch(const unsigned char *data, int size,
                       const pixel32 *pal, image_t *img, float aspect)
{
    int w, h, x;

    if (size < 8)
    {
        return 0;
    }
    w = ReadLE16(data);
    h = ReadLE16(data + 2);
    if (w <= 0 || h <= 0 || w > 1024 || h > 1024 || size < 8 + 4 * w)
    {
        return 0;
    }

    img->w = w;
    img->h = h;
    img->ox = ReadLE16(data + 4);
    img->oy = ReadLE16(data + 6);
    img->aspect = aspect > 0 ? aspect : (float) w / h;
    img->pix = calloc(w * h, sizeof(pixel32));
    if (img->pix == NULL)
    {
        return 0;
    }

    for (x = 0; x < w; ++x)
    {
        int pos = ReadLE32(data + 8 + 4 * x);

        while (pos >= 0 && pos < size && data[pos] != 0xFF)
        {
            int top, len, y;

            if (pos + 3 > size)
            {
                break;
            }
            top = data[pos];
            len = data[pos + 1];
            if (pos + 3 + len > size)
            {
                break;
            }
            for (y = 0; y < len && top + y < h; ++y)
            {
                img->pix[(top + y) * w + x] = pal[data[pos + 3 + y]];
            }
            pos += len + 4;
        }
    }

    return 1;
}

static int LoadPng(const char *path, image_t *img)
{
    png_image png;

    memset(&png, 0, sizeof(png));
    png.version = PNG_IMAGE_VERSION;

    if (!png_image_begin_read_from_file(&png, path))
    {
        return 0;
    }

    png.format = PNG_FORMAT_RGBA;
    img->pix = malloc(PNG_IMAGE_SIZE(png));
    if (img->pix == NULL
     || !png_image_finish_read(&png, NULL, img->pix, 0, NULL))
    {
        free(img->pix);
        img->pix = NULL;
        png_image_free(&png);
        return 0;
    }

    img->w = png.width;
    img->h = png.height;
    img->aspect = (float) png.width / png.height;
    return 1;
}

//
// Drawing.
//

static pixel32 Scale(pixel32 c, int num)      // num/256 brightness
{
    unsigned int r = (c & 0xFF) * num >> 8;
    unsigned int g = ((c >> 8) & 0xFF) * num >> 8;
    unsigned int b = ((c >> 16) & 0xFF) * num >> 8;

    return (c & 0xFF000000u) | (b << 16) | (g << 8) | r;
}

// Fill dst (dw x dh, row stride dstride) from the middle of src, cropped to
// dst's shape (taking src's displayed aspect into account): box filtered
// when shrinking, bilinear when enlarging.
static void ResampleCover(const image_t *src, pixel32 *dst, int dw, int dh,
                          int dstride)
{
    float dst_aspect = (float) dw / dh;
    float sx0 = 0, sy0 = 0, sw = src->w, sh = src->h;
    float stepx, stepy;
    int x, y;

    // Crop the source to the destination's shape.
    if (src->aspect > dst_aspect)
    {
        sw = src->w * dst_aspect / src->aspect;
        sx0 = (src->w - sw) / 2;
    }
    else
    {
        sh = src->h * src->aspect / dst_aspect;
        sy0 = (src->h - sh) / 2;
    }

    stepx = sw / dw;
    stepy = sh / dh;

    for (y = 0; y < dh; ++y)
    {
        for (x = 0; x < dw; ++x)
        {
            float fx = sx0 + x * stepx, fy = sy0 + y * stepy;
            unsigned int r = 0, g = 0, b = 0, n = 0;

            if (stepx >= 1.0f && stepy >= 1.0f)
            {
                // Average every source pixel the destination pixel covers.
                int x0 = (int) fx, y0 = (int) fy;
                int x1 = (int) (fx + stepx), y1 = (int) (fy + stepy);
                int i, j;

                if (x1 > src->w) x1 = src->w;
                if (y1 > src->h) y1 = src->h;
                if (x1 <= x0) x1 = x0 + 1;
                if (y1 <= y0) y1 = y0 + 1;

                for (j = y0; j < y1; ++j)
                {
                    for (i = x0; i < x1; ++i)
                    {
                        pixel32 c = src->pix[j * src->w + i];

                        r += c & 0xFF;
                        g += (c >> 8) & 0xFF;
                        b += (c >> 16) & 0xFF;
                        ++n;
                    }
                }
                r /= n;
                g /= n;
                b /= n;
            }
            else
            {
                // Bilinear between the four nearest source pixels.
                int ix, iy, ix1, iy1;
                float ax, ay;
                pixel32 c00, c10, c01, c11;

                fx += stepx / 2 - 0.5f;
                fy += stepy / 2 - 0.5f;
                if (fx < 0) fx = 0;
                if (fy < 0) fy = 0;
                ix = (int) fx;
                iy = (int) fy;
                ax = fx - ix;
                ay = fy - iy;
                ix1 = ix + 1 < src->w ? ix + 1 : ix;
                iy1 = iy + 1 < src->h ? iy + 1 : iy;
                c00 = src->pix[iy * src->w + ix];
                c10 = src->pix[iy * src->w + ix1];
                c01 = src->pix[iy1 * src->w + ix];
                c11 = src->pix[iy1 * src->w + ix1];

#define LERP2(sh) \
    ((((c00 >> sh) & 0xFF) * (1 - ax) + ((c10 >> sh) & 0xFF) * ax) * (1 - ay) \
   + (((c01 >> sh) & 0xFF) * (1 - ax) + ((c11 >> sh) & 0xFF) * ax) * ay)
                r = (unsigned int) LERP2(0);
                g = (unsigned int) LERP2(8);
                b = (unsigned int) LERP2(16);
#undef LERP2
            }

            dst[y * dstride + x] = RGB(r, g, b);
        }
    }
}

static void FillRect(int x, int y, int w, int h, pixel32 c)
{
    int i, j;

    for (j = y; j < y + h; ++j)
    {
        if (j < 0 || j >= SCREEN_H)
        {
            continue;
        }
        for (i = x; i < x + w; ++i)
        {
            if (i >= 0 && i < SCREEN_W)
            {
                canvas[j * BUF_W + i] = c;
            }
        }
    }
}

// An image 1:1 at x, y, brightness num/256.
static void Blit(const image_t *img, int x, int y, int num)
{
    int i, j;

    for (j = 0; j < img->h; ++j)
    {
        if (y + j < 0 || y + j >= SCREEN_H)
        {
            continue;
        }
        for (i = 0; i < img->w; ++i)
        {
            pixel32 c = img->pix[j * img->w + i];

            if ((c >> 24) != 0 && x + i >= 0 && x + i < SCREEN_W)
            {
                canvas[(y + j) * BUF_W + x + i] =
                    num >= 256 ? c : Scale(c, num);
            }
        }
    }
}

static int GlyphWidth(int ch, int scale)
{
    if (have_font)
    {
        int i = ch - FONT_FIRST;

        if (i < 0 || i >= FONT_COUNT || font[i].pix == NULL)
        {
            return 4 * scale;       // space, as in M_WriteText
        }
        return font[i].w * scale;
    }
    return 8 * scale;
}

static int TextWidth(const char *s, int scale)
{
    int w = 0;

    for (; *s; ++s)
    {
        w += GlyphWidth(*s, scale);
    }
    return w;
}

// Text at x, y, each font pixel a scale x scale block, brightness num/256
// (the HUD font is red; without it the debug font is drawn in grays).
static void DrawText(int x, int y, const char *s, int scale, int num)
{
    for (; *s; ++s)
    {
        int ch = *s, i, j, bx, by;

        if (have_font)
        {
            const image_t *g;

            if (ch - FONT_FIRST < 0 || ch - FONT_FIRST >= FONT_COUNT
             || font[ch - FONT_FIRST].pix == NULL)
            {
                x += GlyphWidth(ch, scale);
                continue;
            }
            g = &font[ch - FONT_FIRST];

            for (j = 0; j < g->h; ++j)
            {
                for (i = 0; i < g->w; ++i)
                {
                    pixel32 c = g->pix[j * g->w + i];

                    if ((c >> 24) == 0)
                    {
                        continue;
                    }
                    if (text_white)
                    {
                        unsigned int v = c & 0xFF;  // the font is red

                        c = RGB(v * 0xEC / 255, v * 0xEE / 255,
                                v * 0xF2 / 255);
                    }
                    c = Scale(c, num);
                    for (by = 0; by < scale; ++by)
                    {
                        for (bx = 0; bx < scale; ++bx)
                        {
                            // The patch offsets place glyphs like the
                            // period below the top line, as in V_DrawPatch.
                            int px = x + (i - g->ox) * scale + bx;
                            int py = y + (j - g->oy) * scale + by;

                            if (px >= 0 && px < SCREEN_W && py >= 0
                             && py < SCREEN_H)
                            {
                                canvas[py * BUF_W + px] = c;
                            }
                        }
                    }
                }
            }
        }
        else
        {
            const unsigned char *rows = msx + (unsigned char) ch * 8;
            pixel32 c = Scale(RGB(255, 255, 255), num);

            for (j = 0; j < 8; ++j)
            {
                for (i = 0; i < 8; ++i)
                {
                    if (rows[j] & (0x80 >> i))
                    {
                        FillRect(x + i * scale, y + j * scale, scale, scale,
                                 c);
                    }
                }
            }
        }

        x += GlyphWidth(ch, scale);
    }
}

static void DrawTextCentred(int cx, int y, const char *s, int scale, int num)
{
    DrawText(cx - TextWidth(s, scale) / 2, y, s, scale, num);
}

//
// Button glyphs, as Remapper draws them (app/src/gfx.c gfx_icon/gfx_pill):
// a round dark badge with the button's symbol in its colour, or a rounded
// label for named buttons. Remapper draws them with the GPU; here they are
// distance fields with one pixel of anti-aliasing.
//

// Remapper's ICON_PX is 18; the user asked for 20% larger (22), then half
// that (11), then 50% larger again.
#define ICON_PX         16
// Between an icon and its text (Remapper: 4 at 18 px, scaled), and between
// hint groups (written as two or more spaces): 3/4 of the hint's height.
#define HINT_ICON_GAP   4
#define HINT_GROUP_GAP  12
// Hint words (and labels in the rounded buttons): HUD font at 1.5x
// (anti-aliased, DrawTextF), 10.5 px, centred on the icons' centre row.
#define HINT_SCALE      1.5f
#define HINT_TEXT_DY    (-7 * HINT_SCALE / 2)
#define COLOR_BADGE     RGB(0x3A, 0x40, 0x4C)
#define COLOR_CROSS     RGB(0x8C, 0xB8, 0xFF)
#define COLOR_CIRCLE    RGB(0xFF, 0x70, 0x70)
#define COLOR_TRIANGLE  RGB(0x55, 0xE0, 0xB0)
#define COLOR_DPAD_LIT  RGB(0xEC, 0xEE, 0xF2)
#define COLOR_DPAD_DIM  RGB(0x6A, 0x70, 0x7C)

// Pixel x, y towards colour c by coverage a (0-1).
static void BlendPixel(int x, int y, pixel32 c, float a)
{
    pixel32 *p, d;
    int n;

    if (a <= 0 || x < 0 || x >= SCREEN_W || y < 0 || y >= SCREEN_H)
    {
        return;
    }
    p = &canvas[y * BUF_W + x];
    if (a >= 1)
    {
        *p = c;
        return;
    }

    n = (int) (a * 256);
    d = *p;
#define MIX(sh) (((((d >> sh) & 0xFF) * (256 - n) + ((c >> sh) & 0xFF) * n) \
                  >> 8) << sh)
    *p = 0xFF000000u | MIX(16) | MIX(8) | MIX(0);
#undef MIX
}

// Distance from p to the segment a-b.
static float SegmentDist(float px, float py, float ax, float ay, float bx,
                         float by)
{
    float dx = bx - ax, dy = by - ay;
    float t = ((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy);

    if (t < 0) t = 0;
    if (t > 1) t = 1;
    dx = px - (ax + t * dx);
    dy = py - (ay + t * dy);
    return sqrtf(dx * dx + dy * dy);
}

// A segment with round ends, radius r ("capsule"; a disc when a == b), in
// colour c. Coordinates are pixel edges: pixel (x, y) has its centre at
// x + 0.5, y + 0.5, as on the GPU.
static void Capsule(float ax, float ay, float bx, float by, float r,
                    pixel32 c)
{
    int x0 = (int) floorf((ax < bx ? ax : bx) - r - 1);
    int x1 = (int) ceilf((ax > bx ? ax : bx) + r + 1);
    int y0 = (int) floorf((ay < by ? ay : by) - r - 1);
    int y1 = (int) ceilf((ay > by ? ay : by) + r + 1);
    int x, y;

    for (y = y0; y < y1; ++y)
    {
        for (x = x0; x < x1; ++x)
        {
            float px = x + 0.5f, py = y + 0.5f, d;

            if (ax == bx && ay == by)
            {
                d = sqrtf((px - ax) * (px - ax) + (py - ay) * (py - ay));
            }
            else
            {
                d = SegmentDist(px, py, ax, ay, bx, by);
            }
            d = r + 0.5f - d;
            BlendPixel(x, y, c, d > 1 ? 1 : d);
        }
    }
}

static int Round(float v)
{
    return (int) (v + 0.5f);
}

// The Cross button: badge left edge x, centre row cy. Same proportions as
// Remapper's gfx_icon (badge radius 9, arms 4 px from the centre, 2 px
// strokes with round ends). Returns its width.
static int DrawCrossIcon(int x, int cy, int size)
{
    int r = (size + 1) / 2, cx = x + r;
    int s = Round(r * 0.6f);
    int th = Round(size * 0.14f) - 1;
    int d;

    if (th < 2)
    {
        th = 2;
    }
    d = Round(s * 0.78f);

    Capsule(cx, cy, cx, cy, r, COLOR_BADGE);
    Capsule(cx - d, cy - d, cx + d, cy + d, th / 2.0f, COLOR_CROSS);
    Capsule(cx - d, cy + d, cx + d, cy - d, th / 2.0f, COLOR_CROSS);
    return size;
}

// The rectangle x0-x1, y0-y1 (pixel edges) in colour c, edge pixels by
// coverage.
static void RectAA(float x0, float y0, float x1, float y1, pixel32 c)
{
    int x, y;

    for (y = (int) floorf(y0); y < (int) ceilf(y1); ++y)
    {
        float cy = fminf(y + 1, y1) - fmaxf(y, y0);

        for (x = (int) floorf(x0); x < (int) ceilf(x1); ++x)
        {
            BlendPixel(x, y, c, cy * (fminf(x + 1, x1) - fmaxf(x, x0)));
        }
    }
}

// The Triangle button: a hollow triangle (Remapper's), its edges as
// strokes with round ends. Returns its width.
static int DrawTriangleIcon(int x, int cy, int size)
{
    int r = (size + 1) / 2;
    float cx = x + r, R = r * 0.62f, th = 1.0f;
    float ty = cy + R * 0.12f;      // optically centred
    float x0 = cx, y0 = ty - R;
    float x1 = cx - R * 0.866f, y1 = ty + R * 0.5f;
    float x2 = cx + R * 0.866f, y2 = ty + R * 0.5f;

    Capsule(cx, cy, cx, cy, r, COLOR_BADGE);
    Capsule(x0, y0, x1, y1, th, COLOR_TRIANGLE);
    Capsule(x1, y1, x2, y2, th, COLOR_TRIANGLE);
    Capsule(x2, y2, x0, y0, th, COLOR_TRIANGLE);
    return size;
}

// The Circle button: a ring (Remapper's). Returns its width.
static int DrawCircleIcon(int x, int cy, int size)
{
    int r = (size + 1) / 2, i, j;
    float cx = x + r, th = 1.0f;            // stroke half-width
    float ring = Round(r * 0.6f) - th;      // the stroke's centre line

    Capsule(cx, cy, cx, cy, r, COLOR_BADGE);
    for (j = cy - r; j < cy + r; ++j)
    {
        for (i = x; i < x + 2 * r; ++i)
        {
            float dx = i + 0.5f - cx, dy = j + 0.5f - cy;
            float d = fabsf(sqrtf(dx * dx + dy * dy) - ring);

            BlendPixel(i, j, COLOR_CIRCLE, th + 0.5f - d);
        }
    }
    return size;
}

// The D-pad with its left and right arms lit (up and down if vertical; the
// badge as for Cross). Returns its width.
static int DrawDpadIcon(int x, int cy, int size, int vertical)
{
    int r = (size + 1) / 2;
    float cx = x + r, t = size * 0.28f, l = r * 0.72f;

    Capsule(cx, cy, cx, cy, r, COLOR_BADGE);
    if (vertical)
    {
        RectAA(cx - l, cy - t / 2, cx + l, cy + t / 2, COLOR_DPAD_DIM);
        RectAA(cx - t / 2, cy - l, cx + t / 2, cy - t / 2, COLOR_DPAD_LIT);
        RectAA(cx - t / 2, cy + t / 2, cx + t / 2, cy + l, COLOR_DPAD_LIT);
    }
    else
    {
        RectAA(cx - t / 2, cy - l, cx + t / 2, cy + l, COLOR_DPAD_DIM);
        RectAA(cx - l, cy - t / 2, cx - t / 2, cy + t / 2, COLOR_DPAD_LIT);
        RectAA(cx + t / 2, cy - t / 2, cx + l, cy + t / 2, COLOR_DPAD_LIT);
    }
    return size;
}

// A glyph's size and patch offsets: the HUD font's, or the 8x8 debug font's.
// Returns 0 for a blank (space or missing glyph).
static int GlyphShape(int ch, int *w, int *h, int *ox, int *oy)
{
    if (have_font)
    {
        const image_t *g;

        if (ch - FONT_FIRST < 0 || ch - FONT_FIRST >= FONT_COUNT
         || font[ch - FONT_FIRST].pix == NULL)
        {
            return 0;
        }
        g = &font[ch - FONT_FIRST];
        *w = g->w;
        *h = g->h;
        *ox = g->ox;
        *oy = g->oy;
        return 1;
    }
    *w = *h = 8;
    *ox = *oy = 0;
    return 1;
}

// Pixel i, j of a glyph (as DrawText colours it), 0 if transparent.
static pixel32 GlyphPixel(int ch, int i, int j)
{
    if (have_font)
    {
        const image_t *g = &font[ch - FONT_FIRST];
        pixel32 c = g->pix[j * g->w + i];

        if ((c >> 24) != 0 && text_white)
        {
            unsigned int v = c & 0xFF;      // the font is red

            c = RGB(v * 0xEC / 255, v * 0xEE / 255, v * 0xF2 / 255);
        }
        return (c >> 24) != 0 ? c : 0;
    }
    return msx[(unsigned char) ch * 8 + j] & (0x80 >> i)
         ? RGB(255, 255, 255) : 0;
}

static int TextWidthF(const char *s, float scale)
{
    return Round(TextWidth(s, 1) * scale);
}

// DrawText at any scale: each screen pixel gets the font pixels it covers,
// averaged, blended by how much of it they cover. Glyphs start on whole
// pixels.
static void DrawTextF(int x, float y, const char *s, float scale, int num)
{
    float pen = x;

    for (; *s; ++s)
    {
        int ch = *s, w, h, ox, oy, px, py;
        float gx, gy;

        if (!GlyphShape(ch, &w, &h, &ox, &oy))
        {
            pen += GlyphWidth(ch, 1) * scale;
            continue;
        }
        gx = Round(pen) - ox * scale;
        gy = y - oy * scale;

        for (py = (int) floorf(gy); py < (int) ceilf(gy + h * scale); ++py)
        {
            float v0 = (py - gy) / scale, v1 = (py + 1 - gy) / scale;

            for (px = (int) floorf(gx); px < (int) ceilf(gx + w * scale);
                 ++px)
            {
                float u0 = (px - gx) / scale, u1 = (px + 1 - gx) / scale;
                float r = 0, g = 0, b = 0, cov = 0;
                int i, j;

                for (j = (int) floorf(v0); j < (int) ceilf(v1); ++j)
                {
                    float wy = fminf(v1, j + 1) - fmaxf(v0, j);

                    if (j < 0 || j >= h)
                    {
                        continue;
                    }
                    for (i = (int) floorf(u0); i < (int) ceilf(u1); ++i)
                    {
                        float wt;
                        pixel32 c;

                        if (i < 0 || i >= w
                         || (c = GlyphPixel(ch, i, j)) == 0)
                        {
                            continue;
                        }
                        wt = wy * (fminf(u1, i + 1) - fmaxf(u0, i))
                           * scale * scale;
                        r += (c & 0xFF) * wt;
                        g += ((c >> 8) & 0xFF) * wt;
                        b += ((c >> 16) & 0xFF) * wt;
                        cov += wt;
                    }
                }
                if (cov > 0)
                {
                    BlendPixel(px, py,
                               Scale(RGB((int) (r / cov), (int) (g / cov),
                                         (int) (b / cov)), num),
                               cov);
                }
            }
        }
        pen += GlyphWidth(ch, 1) * scale;
    }
}

// A named button (HOME, START...) as a rounded label. Returns its width.
static int DrawPill(const char *label, int x, int cy, int size, int draw)
{
    int r = size / 2;
    int tw = TextWidthF(label, HINT_SCALE);
    int w = tw + Round(size * 0.8f);

    if (w < size)
    {
        w = size;
    }
    if (draw)
    {
        Capsule(x + r, cy, x + w - r, cy, r, COLOR_BADGE);
        text_white = 1;
        DrawTextF(x + (w - tw) / 2, cy + HINT_TEXT_DY, label, HINT_SCALE,
                  256);
        text_white = 0;
    }
    return w;
}

// A hint line like Remapper's: "{X}", "{O}" and "{T}" are button glyphs,
// "{LR}" and "{UD}" the D-pad, any other {NAME} a rounded label, a run of
// two or more spaces the gap between hint groups, the rest text in the HUD
// font. Returns its width.
static int HintsLayout(const char *s, int x, int cy, int num, int draw)
{
    int x0 = x;
    char buf[64];

    while (*s)
    {
        if (*s == '{')
        {
            const char *end = strchr(s, '}');
            int n;

            if (end == NULL)
            {
                break;
            }
            n = end - s - 1;
            if (n >= (int) sizeof(buf))
            {
                n = sizeof(buf) - 1;
            }
            memcpy(buf, s + 1, n);
            buf[n] = '\0';
            s = end + 1;

            if (strcmp(buf, "X") == 0)
            {
                x += draw ? DrawCrossIcon(x, cy, ICON_PX) : ICON_PX;
            }
            else if (strcmp(buf, "O") == 0)
            {
                x += draw ? DrawCircleIcon(x, cy, ICON_PX) : ICON_PX;
            }
            else if (strcmp(buf, "T") == 0)
            {
                x += draw ? DrawTriangleIcon(x, cy, ICON_PX) : ICON_PX;
            }
            else if (strcmp(buf, "LR") == 0 || strcmp(buf, "UD") == 0)
            {
                x += draw ? DrawDpadIcon(x, cy, ICON_PX, buf[0] == 'U')
                          : ICON_PX;
            }
            else
            {
                x += DrawPill(buf, x, cy, ICON_PX, draw);
            }
            x += HINT_ICON_GAP;
        }
        else if (s[0] == ' ' && s[1] == ' ')
        {
            while (*s == ' ')
            {
                ++s;
            }
            x += HINT_GROUP_GAP;
        }
        else
        {
            int n = strcspn(s, "{");
            const char *gap = strstr(s, "  ");

            if (gap != NULL && gap - s < n)
            {
                n = gap - s;
            }

            if (n >= (int) sizeof(buf))
            {
                n = sizeof(buf) - 1;
            }
            memcpy(buf, s, n);
            buf[n] = '\0';
            s += n;

            if (draw)
            {
                DrawTextF(x, cy + HINT_TEXT_DY, buf, HINT_SCALE, num);
            }
            x += TextWidthF(buf, HINT_SCALE);
        }
    }

    return x - x0;
}

static void DrawHints(int cx, int cy, const char *s, int num)
{
    HintsLayout(s, cx - HintsLayout(s, 0, cy, num, 0) / 2, cy, num, 1);
}

// Hints ending at x right.
static void DrawHintsRight(int right, int cy, const char *s, int num)
{
    HintsLayout(s, right - HintsLayout(s, 0, cy, num, 0), cy, num, 1);
}

// The canvas to the display (uncached VRAM: no cache to write back).
static void Show(void)
{
    pixel32 *vram = (pixel32 *) ((unsigned int) sceGeEdramGetAddr()
                                 | 0x40000000);

    sceDisplayWaitVblankStart();
    memcpy(vram, canvas, BUF_W * SCREEN_H * sizeof(pixel32));
}

static void DrawScreen(int selected, int any)
{
    int i;

    // Backdrop: the selected game's picture, whole and centred on black
    // (user, 2026-12-17; it was cropped to fill the screen).
    FillRect(0, 0, SCREEN_W, SCREEN_H, RGB(0, 0, 0));
    if (selected >= 0 && art[selected].backdrop.pix != NULL)
    {
        const image_t *b = &art[selected].backdrop;

        Blit(b, (SCREEN_W - b->w) / 2, (SCREEN_H - b->h) / 2, 256);
    }

    for (i = 0; i < NUM_GAMES; ++i)
    {
        int x = TILE_X0 + i * (TILE_W + TILE_GAP);
        int y = TILE_Y - (i == selected ? TILE_RAISE : 0);

        if (i == selected)
        {
            FillRect(x - BORDER, y - BORDER, TILE_W + 2 * BORDER,
                     TILE_H + 2 * BORDER, COLOR_BORDER);
        }

        if (games[i].present && art[i].tile.pix != NULL)
        {
            Blit(&art[i].tile, x, y, i == selected ? 256 : 150);
        }
        else
        {
            FillRect(x, y, TILE_W, TILE_H, COLOR_MISSING);
            if (!games[i].present)
            {
                // The game's name, then NOT FOUND, centred together.
                DrawTextCentred(x + TILE_W / 2, y + TILE_H / 2 - 10,
                                games[i].label, 1, 140);
                DrawTextCentred(x + TILE_W / 2, y + TILE_H / 2 + 3,
                                "NOT FOUND", 1, 140);
            }
            else
            {
                DrawTextCentred(x + TILE_W / 2, y + TILE_H / 2 - 4,
                                games[i].label, 1, 256);
            }
        }
    }

    if (!any)
    {
        DrawTextCentred(SCREEN_W / 2, MESSAGE_CY - 14,
                        "NO GAME FOUND. COPY DOOM.WAD, DOOM2.WAD,", 1, 256);
        DrawTextCentred(SCREEN_W / 2, MESSAGE_CY,
                        "TNT.WAD OR PLUTONIA.WAD TO PSP/GAME/BUTTERDOOM/", 1, 256);
    }

    // Only the custom WAD list's button, in the top-right corner (as far
    // from the right edge as from the top: the hint row starts at y 12).
    DrawHintsRight(SCREEN_W - (TOP_HINT_CY - ICON_PX / 2), TOP_HINT_CY,
                   "{T}CUSTOM WADS", 170);

    // The version, small and dim in the top-left corner.
    text_white = 1;
    DrawText(6, 5, "V" BUTTER_VERSION, 1, 110);
    text_white = 0;

    Show();
}

//
// Loading the pictures.
//

// The HUD font from the first WAD that has one.
static void LoadFont(wad_t *wad, const pixel32 *pal)
{
    int i, size;

    for (i = 0; i < FONT_COUNT; ++i)
    {
        char name[9];
        unsigned char *p;

        snprintf(name, sizeof(name), "STCFN%.3d", FONT_FIRST + i);
        p = WadRead(wad, name, &size);
        if (p != NULL)
        {
            DecodePatch(p, size, pal, &font[i], 0);
            free(p);
        }
    }

    have_font = font['A' - FONT_FIRST].pix != NULL;
}

//
// Doom's menu sounds (DSPSTOP when the cursor moves, DSPISTOL when choosing,
// as in m_menu.c), from the first WAD found, on a hardware channel of their
// own fed by a small thread. One sound at a time; a new one replaces it.
//

#define SND_RATE    44100
#define SND_BLOCK   512         // samples per output block

typedef struct
{
    short *pcm;                 // mono, SND_RATE
    int len;
} sound_t;

static sound_t snd_move, snd_select;

static int ReadVolume(int game, const char *name);
static int have_sounds;

static SceUID snd_thread = -1;
static int snd_ch = -1;
static int snd_vol;             // hardware volume, 0-0x8000
static volatile const sound_t *snd_next;
static volatile unsigned int snd_serial, snd_seen;
static volatile int snd_busy, snd_quit;

// A DMX sound lump (format 3: rate, length, 16 padding bytes each side of
// the 8-bit samples) to SND_RATE, linearly interpolated.
static void DecodeSound(const unsigned char *data, int size, sound_t *snd)
{
    int rate, n, i;
    const unsigned char *src;

    if (size < 8 || ReadLE16(data) != 3)
    {
        return;
    }
    rate = data[2] | (data[3] << 8);
    n = ReadLE32(data + 4);
    if (n > size - 8)
    {
        n = size - 8;
    }
    src = data + 8;
    if (n > 32)
    {
        src += 16;
        n -= 32;
    }
    if (rate <= 0 || n <= 1)
    {
        return;
    }

    snd->len = (int) ((long long) n * SND_RATE / rate);
    snd->pcm = malloc(snd->len * sizeof(short));
    if (snd->pcm == NULL)
    {
        snd->len = 0;
        return;
    }

    for (i = 0; i < snd->len; ++i)
    {
        // 16.16 position in the source.
        unsigned int pos = (unsigned int) ((long long) i * rate * 65536
                                           / SND_RATE);
        int j = pos >> 16, f = pos & 0xFFFF;
        int a = src[j] - 128;
        int b = (j + 1 < n ? src[j + 1] : src[j]) - 128;

        snd->pcm[i] = (short) ((a * 256) + (((b - a) * 256 * f) >> 16));
    }
}

static void LoadSounds(wad_t *wad)
{
    unsigned char *p;
    int size;

    p = WadRead(wad, "DSPSTOP", &size);
    if (p != NULL)
    {
        DecodeSound(p, size, &snd_move);
        free(p);
    }
    p = WadRead(wad, "DSPISTOL", &size);
    if (p != NULL)
    {
        DecodeSound(p, size, &snd_select);
        free(p);
    }
    have_sounds = 1;
}

static int SoundThread(SceSize args, void *argp)
{
    static short buf[2][SND_BLOCK * 2] __attribute__((aligned(64)));
    const sound_t *snd = NULL;
    int pos = 0, which = 0, i;

    while (!snd_quit)
    {
        if (snd_serial != snd_seen)
        {
            snd = (const sound_t *) snd_next;
            pos = 0;
            snd_seen = snd_serial;
        }

        if (snd == NULL || pos >= snd->len)
        {
            snd = NULL;
            snd_busy = 0;
            sceKernelDelayThread(5 * 1000);
            continue;
        }

        snd_busy = 1;
        for (i = 0; i < SND_BLOCK; ++i)
        {
            short v = pos < snd->len ? snd->pcm[pos++] : 0;

            buf[which][2 * i] = v;
            buf[which][2 * i + 1] = v;
        }
        sceAudioOutputBlocking(snd_ch, snd_vol, buf[which]);
        which ^= 1;
    }

    return 0;
}

// Doom: sfx_volume 0-15 -> 0-120 of 127, the highlighted game's.
static void SetSoundVolume(int game)
{
    snd_vol = ReadVolume(game, "sfx_volume") * 8 * PSP_AUDIO_VOLUME_MAX / 127;
}

static void StartSounds(int game)
{
    SetSoundVolume(game);

    snd_ch = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, SND_BLOCK,
                               PSP_AUDIO_FORMAT_STEREO);
    if (snd_ch < 0)
    {
        printf("Launcher: no audio channel for sounds (0x%08x)\n", snd_ch);
        return;
    }

    snd_quit = 0;
    snd_thread = sceKernelCreateThread("LauncherSfx", SoundThread, 0x11,
                                       0x2000, PSP_THREAD_ATTR_USER, NULL);
    if (snd_thread < 0 || sceKernelStartThread(snd_thread, 0, NULL) < 0)
    {
        printf("Launcher: can't start the sound thread\n");
        sceAudioChRelease(snd_ch);
        snd_ch = -1;
    }
}

static void PlaySound(const sound_t *snd)
{
    if (snd_ch >= 0 && snd->pcm != NULL)
    {
        snd_next = snd;
        ++snd_serial;
    }
}

// Waits for the current sound (up to 1 s), then stops the thread and
// releases the channel.
static void StopSounds(void)
{
    SceUInt timeout = 500 * 1000;
    int i;

    if (snd_ch < 0)
    {
        return;
    }

    for (i = 0; i < 100 && (snd_seen != snd_serial || snd_busy); ++i)
    {
        sceKernelDelayThread(10 * 1000);
    }

    snd_quit = 1;
    sceKernelWaitThreadEnd(snd_thread, &timeout);
    sceKernelDeleteThread(snd_thread);
    snd_thread = -1;

    // Releasing fails while the last block is still queued.
    for (i = 0; i < 50 && sceAudioChRelease(snd_ch) < 0; ++i)
    {
        sceKernelDelayThread(10 * 1000);
    }
    snd_ch = -1;
}

// The music pack file for the game's picker track, as the engine would pick
// it: the built-in name for the lump's contents (Plutonia reuses tracks
// from Doom, which have Doom's names), else the lump's own name.
static void FindMusic(int i, wad_t *wad)
{
    char names[2][16], path[64], cwd[128];
    const char *known = NULL;
    unsigned char *lump;
    int size, n;

    games[i].song = WadFind(wad, games[i].music);
    games[i].gus_map = WadFind(wad, "DMXGUSC");
    if (games[i].gus_map.len <= 0)
    {
        games[i].gus_map = WadFind(wad, "DMXGUS");
    }
    games[i].genmidi = WadFind(wad, "GENMIDI");

    lump = WadRead(wad, games[i].music, &size);
    if (lump != NULL)
    {
        known = I_MP_KnownMusicFile(lump, size);
        free(lump);
    }

    snprintf(names[0], sizeof(names[0]), "%s", games[i].music);
    names[1][0] = '\0';
    if (known != NULL)
    {
        snprintf(names[1], sizeof(names[1]), "%.*s", (int) strcspn(known, "."),
                 known);
    }

    // The game's folder by lump name, then by checksum name, then (as the
    // engine does, i_musicpack.c) music/doom/ and music/doom2/ by checksum
    // name: Plutonia's tracks are all Doom/Doom II ones.
    for (n = 0; n < 4; ++n)
    {
        const char *folder = n < 2 ? games[i].name : n == 2 ? "doom" : "doom2";
        const char *file = names[n < 2 ? n : 1];
        char *c;

        for (c = names[n < 2 ? n : 1]; *c; ++c)
        {
            *c = tolower((unsigned char) *c);
        }
        if (file[0] == '\0' || (n >= 2 && !strcmp(folder, games[i].name)))
        {
            continue;
        }

        snprintf(path, sizeof(path), "music/%s/%s.mp3", folder, file);
        if (FileExists(path) && getcwd(cwd, sizeof(cwd)) != NULL)
        {
            // Absolute: the music thread opens it with sceIoOpen.
            snprintf(games[i].music_path, sizeof(games[i].music_path),
                     "%s/%s", cwd, path);
            return;
        }
    }

}

// A number from a config file, or def if it isn't there or out of range.
static int ReadSetting(const char *path, const char *name, int min, int max,
                       int def)
{
    char line[128], key[32];
    FILE *f = fopen(path, "r");

    if (f == NULL)
    {
        return def;
    }
    while (fgets(line, sizeof(line), f) != NULL)
    {
        int v;

        if (sscanf(line, "%31s %d", key, &v) == 2
         && strcmp(key, name) == 0 && v >= min && v <= max)
        {
            def = v;
        }
    }
    fclose(f);
    return def;
}

// music_volume or sfx_volume (0-15) as the game will play it: from its own
// settings/<game>.cfg (m_config.c), else Doom's default for both, 8.
static int ReadVolume(int game, const char *name)
{
    char path[64];

    if (game < 0)
    {
        return 8;
    }
    snprintf(path, sizeof(path), "settings/%s.cfg", games[game].name);
    return ReadSetting(path, name, 0, 15, 8);
}

//
// The highlighted game's music, as in the game (i_sound.c PSPRegisterSong):
// what Options > Sound > Music chose if it can play it, else its MP3 file,
// else the WAD's song on the Ultrasound patches, else on the AdLib.
//

static const music_module_t *song_module;       // playing a WAD's song
static int song_game;
static int music_type;
static int gus_ready, opl_ready, mp3_used;
static void *song_handle;
static unsigned char *song_data, *song_genmidi;

static void StopWadSong(void)
{
    if (song_module != NULL)
    {
        song_module->StopSong();
        song_module->UnRegisterSong(song_handle);
        song_module = NULL;
    }
    free(song_data);
    song_data = NULL;
}

static int PlayGus(FILE *f, int game, int volume)
{
    unsigned char *map;

    if (!PSPGus_Available())
    {
        return 0;
    }

    map = ReadLump(f, games[game].gus_map);
    PSPGus_SetMap((const char *) map, map != NULL ? games[game].gus_map.len
                                                  : 0);
    if (!gus_ready)
    {
        gus_ready = music_psp_gus_module.Init();
    }
    PSPGus_SetMap(NULL, 0);
    free(map);

    if (!gus_ready
     || music_psp_gus_module.RegisterSong(song_data,
                                          games[game].song.len) == NULL)
    {
        return 0;
    }
    song_handle = song_data;
    song_module = &music_psp_gus_module;
    music_psp_gus_module.SetMusicVolume(volume);
    music_psp_gus_module.PlaySong(song_data, 1);
    return 1;
}

static void PlayAdlib(FILE *f, int game, int volume)
{
    unsigned char *genmidi = ReadLump(f, games[game].genmidi);

    if (genmidi == NULL)
    {
        return;
    }
    I_PSPSetGenmidi(genmidi);
    free(song_genmidi);
    song_genmidi = genmidi;
    if (!opl_ready)
    {
        opl_ready = music_opl_module.Init();
    }
    if (!opl_ready)
    {
        return;
    }

    song_handle = music_opl_module.RegisterSong(song_data,
                                                games[game].song.len);
    if (song_handle != NULL)
    {
        song_module = &music_opl_module;
        music_opl_module.SetMusicVolume(volume);
        music_opl_module.PlaySong(song_handle, 1);
    }
}

// The game's own song on the Ultrasound or the AdLib. Returns 0 if it can't.
static int PlayWadSong(int game, int type)
{
    int volume = ReadVolume(game, "music_volume") * 8;
    FILE *f = games[game].present ? fopen(games[game].file, "rb") : NULL;

    if (f == NULL)
    {
        return 0;
    }
    StopWadSong();
    song_game = game;
    song_data = ReadLump(f, games[game].song);
    if (song_data != NULL)
    {
        if (type == PSP_MUSIC_ULTRASOUND)
        {
            PlayGus(f, game, volume);
        }
        else
        {
            PlayAdlib(f, game, volume);
        }
    }
    fclose(f);
    return song_module != NULL;
}

static void PlayMusic(int selected)
{
    const char *mp3 = selected >= 0 && games[selected].music_path[0]
                    ? games[selected].music_path : NULL;

    StopWadSong();
    if (selected >= 0 && music_type != PSP_MUSIC_MP3
     && PlayWadSong(selected, music_type))
    {
        mp3 = NULL;
    }
    if (mp3 != NULL || mp3_used)
    {
        mp3_used = 1;
        PSPMp3_PreviewPlay(mp3, ReadVolume(selected, "music_volume") * 8);
    }
    if (mp3 == NULL && song_module == NULL && selected >= 0
     && !PlayWadSong(selected, PSP_MUSIC_ULTRASOUND))
    {
        PlayWadSong(selected, PSP_MUSIC_ADLIB);
    }
}

// Every frame: the Ultrasound patches load meanwhile, so only later may it
// turn out that they can't play the song.
static void CheckMusic(void)
{
    if (song_module == &music_psp_gus_module && PSPGus_Failed())
    {
        PlayWadSong(song_game, PSP_MUSIC_ADLIB);
    }
}

// Before the engine starts: everything as if it had never run, and its
// memory free.
static void EndMusic(void)
{
    StopWadSong();
    if (gus_ready)
    {
        music_psp_gus_module.Shutdown();
        gus_ready = 0;
    }
    if (opl_ready)
    {
        music_opl_module.Shutdown();
        opl_ready = 0;
    }
    I_PSPSetGenmidi(NULL);
    free(song_genmidi);
    song_genmidi = NULL;
    if (mp3_used)
    {
        PSPMp3_PreviewEnd();
    }
}

// The whole picture as large as fits the screen (out->pix NULL if there is
// no memory for it).
static void FitBackdrop(const image_t *src, image_t *out)
{
    int w = SCREEN_W, h = SCREEN_H;

    if (src->aspect >= (float) SCREEN_W / SCREEN_H)
    {
        h = (int) (SCREEN_W / src->aspect + 0.5f);
    }
    else
    {
        w = (int) (SCREEN_H * src->aspect + 0.5f);
    }
    out->w = w < 1 ? 1 : w;
    out->h = h < 1 ? 1 : h;
    out->pix = malloc(out->w * out->h * sizeof(pixel32));
    if (out->pix != NULL)
    {
        ResampleCover(src, out->pix, out->w, out->h, out->w);
    }
}

static void LoadArt(int i)
{
    psp_art_image_t bg;
    int n;
    image_t src;
    char path[64];
    wad_t wad;
    int have_src = 0;

    memset(&src, 0, sizeof(src));

    // The player's own picture first.
    snprintf(path, sizeof(path), "launcher/%s.png", games[i].name);
    if (LoadPng(path, &src))
    {
        have_src = 1;
    }

    if (games[i].present && WadOpen(&wad, games[i].file))
    {
        pixel32 pal[256];
        int size;

        if (ReadPalette(&wad, pal))
        {
            if (!have_src)
            {
                unsigned char *p = WadRead(&wad, "TITLEPIC", &size);

                // 320x200 shown at 4:3.
                if (p != NULL && DecodePatch(p, size, pal, &src, 4.0f / 3))
                {
                    have_src = 1;
                }
                free(p);
            }
            if (!have_font)
            {
                LoadFont(&wad, pal);
            }
        }
        if (!have_sounds)
        {
            LoadSounds(&wad);
        }
        FindMusic(i, &wad);
        WadClose(&wad);
    }

    if (have_src)
    {
        art[i].tile.w = TILE_W;
        art[i].tile.h = TILE_H;
        art[i].tile.pix = malloc(TILE_W * TILE_H * sizeof(pixel32));
        if (art[i].tile.pix != NULL)
        {
            ResampleCover(&src, art[i].tile.pix, TILE_W, TILE_H, TILE_W);
        }
    }

    // The backdrop: a built-in background full-screen, else the whole
    // picture as large as fits (a TITLEPIC: 363x272, 4:3 as in the game;
    // user, 2026-12-17: it was cropped to fill the screen).
    art[i].backdrop.pix = NULL;
    if (PSP_ArtLoad(backdrop_art[i], 1, 1, &bg))
    {
        art[i].backdrop.w = SCREEN_W;
        art[i].backdrop.h = SCREEN_H;
        art[i].backdrop.pix = malloc(SCREEN_W * SCREEN_H * sizeof(pixel32));
        // The user's background as drawn: the middle 480x272 if it is
        // that size or larger (doom_2_bg is 482 wide), else scaled.
        if (art[i].backdrop.pix != NULL && bg.w >= SCREEN_W
         && bg.h >= SCREEN_H)
        {
            int x0 = (bg.w - SCREEN_W) / 2, y0 = (bg.h - SCREEN_H) / 2;

            for (n = 0; n < SCREEN_H; ++n)
            {
                memcpy(art[i].backdrop.pix + n * SCREEN_W,
                       bg.pix + (y0 + n) * bg.w + x0,
                       SCREEN_W * sizeof(pixel32));
            }
        }
        else if (art[i].backdrop.pix != NULL)
        {
            image_t im;

            memset(&im, 0, sizeof(im));
            im.w = bg.w;
            im.h = bg.h;
            im.aspect = (float) bg.w / bg.h;
            im.pix = bg.pix;
            ResampleCover(&im, art[i].backdrop.pix, SCREEN_W, SCREEN_H,
                          SCREEN_W);
        }
        PSP_ArtFree(&bg);
    }
    else if (have_src)
    {
        FitBackdrop(&src, &art[i].backdrop);
    }

    free(src.pix);
}

static void FreeArt(void)
{
    int i;

    for (i = 0; i < NUM_GAMES; ++i)
    {
        free(art[i].tile.pix);
        free(art[i].backdrop.pix);
        art[i].tile.pix = art[i].backdrop.pix = NULL;
    }
    for (i = 0; i < FONT_COUNT; ++i)
    {
        free(font[i].pix);
        font[i].pix = NULL;
    }
    free(canvas);
    canvas = NULL;

    free(snd_move.pcm);
    free(snd_select.pcm);
    memset(&snd_move, 0, sizeof(snd_move));
    memset(&snd_select, 0, sizeof(snd_select));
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

//
// Custom WADs (Triangle): every .wad in the EBOOT folder by name, except
// the tiles' games. An IWAD runs on its own; a PWAD over doom2.wad (or
// TNT/Plutonia) if it has MAPxx maps, over doom.wad if it has ExMy maps,
// else over the game highlighted on the tiles.
//

#define LIST_X          56
#define LIST_W          (SCREEN_W - 2 * LIST_X)
#define LIST_Y          54
#define LIST_ROW        18
#define LIST_ROWS       9
#define LIST_MAX        256
#define LIST_REST       8       // frames on a WAD before its picture loads
#define LIST_BACKDROP   90      // its brightness under the list, of 256
#define COLOR_LIST_BAR  RGB(0x5A, 0x44, 0x08)

typedef struct
{
    char file[80];          // as in the folder
    char label[32];         // upper-cased name shown in the list
    int iwad;               // the file is an IWAD
    int base;               // games[] index for a PWAD (-1: none present)
    const char *need;       // the IWAD a PWAD needs, if it is missing
} custom_t;

static int CustomCompare(const void *a, const void *b)
{
    return strcasecmp(((const custom_t *) a)->file,
                      ((const custom_t *) b)->file);
}

// The present game with index first in the list, else -1. Not the shareware
// WAD: no PWAD over it.
static int FirstPresent(const int *order, int n)
{
    int i;

    for (i = 0; i < n; ++i)
    {
        if (games[order[i]].present && !IsShareware(order[i]))
        {
            return order[i];
        }
    }
    return -1;
}

// The file is a tile's game: doom1.wad too, even while the Doom tile runs
// doom.wad (user, 2026-12-18: no reason to play it then).
static int IsTileFile(const char *name)
{
    int i;

    for (i = 0; i < NUM_GAMES; ++i)
    {
        if (IsGameFile(i, name))
        {
            return 1;
        }
    }
    return 0;
}

static int ScanCustom(custom_t **out, int highlighted)
{
    DIR *dir = opendir(".");
    struct dirent *de;
    custom_t *list;
    int n = 0;

    *out = NULL;
    if (dir == NULL)
    {
        return 0;
    }
    list = malloc(LIST_MAX * sizeof(custom_t));
    if (list == NULL)
    {
        closedir(dir);
        return 0;
    }

    while (n < LIST_MAX && (de = readdir(dir)) != NULL)
    {
        const char *name = de->d_name;
        size_t len = strlen(name);
        custom_t *c = &list[n];
        wad_t wad;
        int i, maps = 0, episodes = 0;
        char *ch;

        if (len < 5 || len >= sizeof(c->file)
         || strcasecmp(name + len - 4, ".wad") != 0
         || !FileExists(name) || IsTileFile(name) || !WadOpen(&wad, name))
        {
            continue;
        }
        memset(c, 0, sizeof(*c));
        snprintf(c->file, sizeof(c->file), "%s", name);
        snprintf(c->label, sizeof(c->label), "%.*s", (int) (len - 4), name);
        for (ch = c->label; *ch; ++ch)
        {
            *ch = toupper((unsigned char) *ch);
        }

        fseek(wad.f, 0, SEEK_SET);
        {
            unsigned char id[4];

            c->iwad = fread(id, 1, 4, wad.f) == 4 && id[0] == 'I';
        }
        for (i = 0; i < wad.numlumps; ++i)
        {
            const char *l = (const char *) wad.dir + i * 16 + 8;

            if (strncasecmp(l, "MAP", 3) == 0 && isdigit((unsigned char) l[3])
             && isdigit((unsigned char) l[4]) && l[5] == '\0')
            {
                maps = 1;
            }
            else if (toupper((unsigned char) l[0]) == 'E'
                  && isdigit((unsigned char) l[1])
                  && toupper((unsigned char) l[2]) == 'M'
                  && isdigit((unsigned char) l[3]) && l[4] == '\0')
            {
                episodes = 1;
            }
        }
        WadClose(&wad);

        c->base = -1;
        if (!c->iwad)
        {
            static const int doom2[] = { 1, 2, 3 }, doom1[] = { 0 };

            if (maps)
            {
                c->base = FirstPresent(doom2, 3);
                c->need = "DOOM2.WAD";
            }
            else if (episodes)
            {
                c->base = FirstPresent(doom1, 1);
                c->need = "DOOM.WAD";
            }
            else
            {
                c->base = highlighted;
                c->need = highlighted >= 0 && IsShareware(highlighted)
                        ? "DOOM.WAD" : "AN IWAD";
            }
            if (c->base >= 0 && IsShareware(c->base))
            {
                c->base = -1;
            }
        }
        ++n;
    }
    closedir(dir);

    qsort(list, n, sizeof(custom_t), CustomCompare);
    *out = list;
    return n;
}

static int CustomUsable(const custom_t *c)
{
    return c->iwad || c->base >= 0;
}

// A small filled triangle pointing up (dir -1) or down (dir 1), centred on
// cx, cy, as a stack of anti-aliased rows.
static void DrawArrow(int cx, int cy, int dir, pixel32 c)
{
    int j;

    for (j = 0; j < 5; ++j)
    {
        float hw = dir < 0 ? j + 0.5f : 4.5f - j;

        RectAA(cx - hw, cy - 2.5f + j, cx + hw, cy - 1.5f + j, c);
    }
}

// The WAD's palette, or for a PWAD without one its game's (any game's, if
// that is missing).
static int CustomPalette(const custom_t *c, wad_t *wad, pixel32 *pal)
{
    int i, ok;

    if (ReadPalette(wad, pal))
    {
        return 1;
    }
    for (i = c->base >= 0 ? c->base : 0; i < NUM_GAMES; ++i)
    {
        wad_t game;

        if (games[i].present && WadOpen(&game, games[i].file))
        {
            ok = ReadPalette(&game, pal);
            WadClose(&game);
            if (ok)
            {
                return 1;
            }
        }
    }
    return 0;
}

// The picture behind the list for a WAD, as for the tiles: the player's
// launcher/<name>.png, else its title screen, both loaded into *own (whose
// old picture is freed), else the one of the game a PWAD runs over, as it
// shows that game's title screen. NULL if there is none.
static const image_t *CustomBackdrop(const custom_t *c, image_t *own)
{
    image_t src;
    char path[96];
    int have_src;

    free(own->pix);
    memset(own, 0, sizeof(*own));
    memset(&src, 0, sizeof(src));

    snprintf(path, sizeof(path), "launcher/%.*s.png",
             (int) (strlen(c->file) - 4), c->file);
    have_src = LoadPng(path, &src);
    if (!have_src)
    {
        wad_t wad;

        if (WadOpen(&wad, c->file))
        {
            pixel32 pal[256];
            int size;
            unsigned char *p = WadRead(&wad, "TITLEPIC", &size);

            // 320x200 shown at 4:3.
            have_src = p != NULL && CustomPalette(c, &wad, pal)
                    && DecodePatch(p, size, pal, &src, 4.0f / 3);
            free(p);
            WadClose(&wad);
        }
    }
    if (have_src)
    {
        FitBackdrop(&src, own);
        free(src.pix);
    }

    return own->pix != NULL ? own
         : c->base >= 0 ? &art[c->base].backdrop : NULL;
}

static void DrawCustomList(const custom_t *list, int n, int sel, int top,
                           const image_t *backdrop)
{
    int i;

    // The selected WAD's picture, dimmed under the list.
    FillRect(0, 0, SCREEN_W, SCREEN_H, RGB(0, 0, 0));
    if (backdrop != NULL && backdrop->pix != NULL)
    {
        Blit(backdrop, (SCREEN_W - backdrop->w) / 2,
             (SCREEN_H - backdrop->h) / 2, LIST_BACKDROP);
    }

    DrawTextCentred(SCREEN_W / 2, 24, "CUSTOM WADS", 2, 256);

    if (n == 0)
    {
        DrawTextCentred(SCREEN_W / 2, 110, "NO CUSTOM WADS FOUND.", 1, 256);
        DrawTextCentred(SCREEN_W / 2, 124,
                        "COPY WADS TO PSP/GAME/BUTTERDOOM/", 1, 256);
    }

    for (i = top; i < n && i < top + LIST_ROWS; ++i)
    {
        const custom_t *c = &list[i];
        int y = LIST_Y + (i - top) * LIST_ROW;
        int usable = CustomUsable(c), num;
        char tag[40], label[32];
        int tw, room;

        if (c->iwad)
        {
            snprintf(tag, sizeof(tag), "IWAD");
        }
        else if (c->base >= 0)
        {
            snprintf(tag, sizeof(tag), "%s", games[c->base].label);
        }
        else
        {
            snprintf(tag, sizeof(tag), "NEEDS %s", c->need);
        }

        if (i == sel)
        {
            FillRect(LIST_X - 6, y - 3, LIST_W + 12, LIST_ROW - 1,
                     COLOR_LIST_BAR);
        }
        num = !usable ? 110 : i == sel ? 256 : 180;

        // The name, shortened to leave room for the tag.
        tw = TextWidthF(tag, HINT_SCALE);
        room = LIST_W - tw - 12;
        snprintf(label, sizeof(label), "%s", c->label);
        while (label[0] != '\0' && TextWidth(label, 2) > room)
        {
            label[strlen(label) - 1] = '\0';
        }
        DrawText(LIST_X, y, label, 2, num);
        DrawTextF(LIST_X + LIST_W - tw, y + 2.5f, tag, HINT_SCALE,
                  usable ? (i == sel ? 230 : 160) : 110);
    }

    if (top > 0)
    {
        DrawArrow(SCREEN_W / 2, LIST_Y - 9, -1, COLOR_BORDER);
    }
    if (top + LIST_ROWS < n)
    {
        DrawArrow(SCREEN_W / 2, LIST_Y + LIST_ROWS * LIST_ROW + 1, 1,
                  COLOR_BORDER);
    }

    DrawHints(SCREEN_W / 2, HINT_CY, "{UD}SELECT  {X}START  {O}BACK", 170);
    Show();
}

//
// The game's screenshot button (Options > Controls), here too.
//

static int shot_button;             // joyb_screenshot, or -1
static unsigned int shot_sys_prev;

static void StartScreenshots(void)
{
    shot_button = ReadSetting(EXTRA_CONFIG, "joyb_screenshot", 0, 31, -1);
    if (PSP_IS_SYSBTN(shot_button))
    {
        PSP_SysButtonsInit();
        PSP_SysButtonsSetBlocked(1u << (shot_button - PSP_SYSBTN_FIRST));
        shot_sys_prev = PSP_SysButtonsRead();
    }
}

// Saves the screen if its button was just pressed. Returns the presses left
// for the picker: as in the game, the screenshot takes its button's, except
// Triangle's, the only way to the custom WADs.
static unsigned int CheckScreenshot(unsigned int pressed)
{
    static const unsigned int pad_button[] =    // joyb_* numbers (SDL's)
    {
        PSP_CTRL_CROSS, PSP_CTRL_CIRCLE, PSP_CTRL_SQUARE, PSP_CTRL_TRIANGLE,
        PSP_CTRL_SELECT, 0, PSP_CTRL_START, 0, 0,
        PSP_CTRL_LTRIGGER, PSP_CTRL_RTRIGGER,
        PSP_CTRL_UP, PSP_CTRL_DOWN, PSP_CTRL_LEFT, PSP_CTRL_RIGHT,
    };
    static int next = 1;
    unsigned int button = 0;
    int shoot;

    if (PSP_IS_SYSBTN(shot_button))
    {
        unsigned int now = PSP_SysButtonsRead();

        shoot = (now & ~shot_sys_prev) != 0;
        shot_sys_prev = now;
    }
    else
    {
        if (shot_button >= 0
         && shot_button < (int) (sizeof(pad_button) / sizeof(*pad_button)))
        {
            button = pad_button[shot_button];
        }
        shoot = (pressed & button) != 0;
    }

    // The canvas is what's on screen: every drawing ends with Show. The
    // sound tells that it was saved.
    if (shoot && PSPVideo_SaveScreen(canvas, "picker", &next) != NULL)
    {
        PlaySound(&snd_move);
    }
    return pressed & ~(button & ~PSP_CTRL_TRIANGLE);
}

// The custom list until Circle or Triangle (returns -1) or a choice (its
// index in *listp, which the caller frees).
static int RunCustomList(custom_t **listp, int *count, unsigned int *prev,
                         int highlighted)
{
    SceCtrlData pad;
    custom_t *list;
    char last[80];
    int n, sel = 0, top = 0, armed = 1, rest = 0, i;
    unsigned int missed = 0;
    image_t own;                // the selected WAD's picture
    const image_t *backdrop;

    n = ScanCustom(&list, highlighted);
    *listp = list;
    *count = n;

    // Start on the WAD chosen last time, else the first usable one.
    ReadLastFile(last, sizeof(last));
    for (i = 0; i < n; ++i)
    {
        if (strcasecmp(list[i].file, last) == 0)
        {
            sel = i;
            break;
        }
    }
    top = sel >= LIST_ROWS ? sel - LIST_ROWS + 1 : 0;
    memset(&own, 0, sizeof(own));
    backdrop = n > 0 ? CustomBackdrop(&list[sel], &own)
             : highlighted >= 0 ? &art[highlighted].backdrop : NULL;
    DrawCustomList(list, n, sel, top, backdrop);

    for (;;)
    {
        unsigned int pressed;
        int moved = sel, stick, dir = 0;

        sceDisplayWaitVblankStart();
        sceCtrlReadBufferPositive(&pad, 1);
        pressed = CheckScreenshot((pad.Buttons & ~*prev) | missed);
        missed = 0;
        *prev = pad.Buttons;

        stick = pad.Ly - 128;
        if (stick > -40 && stick < 40)
        {
            armed = 1;
        }
        else if (armed && (stick <= -80 || stick >= 80))
        {
            dir = stick < 0 ? -1 : 1;
            armed = 0;
        }

        if (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_TRIANGLE))
        {
            PlaySound(&snd_move);
            free(own.pix);
            return -1;
        }
        if (n == 0)
        {
            continue;
        }

        if ((pressed & PSP_CTRL_UP) || dir < 0)
        {
            moved = sel > 0 ? sel - 1 : 0;
        }
        else if ((pressed & PSP_CTRL_DOWN) || dir > 0)
        {
            moved = sel < n - 1 ? sel + 1 : n - 1;
        }
        else if (pressed & (PSP_CTRL_LEFT | PSP_CTRL_LTRIGGER))
        {
            moved = sel > LIST_ROWS ? sel - LIST_ROWS : 0;
        }
        else if (pressed & (PSP_CTRL_RIGHT | PSP_CTRL_RTRIGGER))
        {
            moved = sel + LIST_ROWS < n ? sel + LIST_ROWS : n - 1;
        }
        else if ((pressed & (PSP_CTRL_CROSS | PSP_CTRL_START))
              && CustomUsable(&list[sel]))
        {
            PlaySound(&snd_select);
            free(own.pix);
            return sel;
        }

        if (moved != sel)
        {
            PlaySound(&snd_move);
            sel = moved;
            if (sel < top)
            {
                top = sel;
            }
            else if (sel >= top + LIST_ROWS)
            {
                top = sel - LIST_ROWS + 1;
            }
            DrawCustomList(list, n, sel, top, backdrop);
            rest = LIST_REST;
        }
        else if (rest > 0 && --rest == 0)
        {
            // Its picture, once the cursor stays: loading takes a moment.
            // Buttons pressed and released meanwhile still count.
            SceCtrlLatch latch;

            sceCtrlReadLatch(&latch);
            backdrop = CustomBackdrop(&list[sel], &own);
            DrawCustomList(list, n, sel, top, backdrop);
            sceCtrlReadLatch(&latch);
            missed = latch.uiMake;
        }
    }
}

const char *PSP_ChooseGame(void)
{
    SceCtrlData pad;
    unsigned int prev;
    int selected = -1, any = 0, stick_armed = 1, i;
    static char chosen[80];

    for (i = 0; i < NUM_GAMES; ++i)
    {
        games[i].file = games[i].iwad;
        if (!FileExists(games[i].iwad) && games[i].shareware != NULL
         && FileExists(games[i].shareware))
        {
            games[i].file = games[i].shareware;
        }
        games[i].present = FileExists(games[i].file);
        any |= games[i].present;
    }

    // The per-game folders, so it's clear where files go.
    MakeDir("music");
    MakeDir("saves");
    MakeDir("launcher");
    for (i = 0; i < NUM_GAMES; ++i)
    {
        char dir[64];

        snprintf(dir, sizeof(dir), "music/%s", games[i].name);
        MakeDir(dir);
    }

    canvas = memalign(64, BUF_W * SCREEN_H * sizeof(pixel32));
    if (canvas == NULL)
    {
        return NULL;
    }
    memset(canvas, 0, BUF_W * SCREEN_H * sizeof(pixel32));

    // The display, on the first VRAM buffer (the engine's video init sets
    // up its own later).
    sceDisplaySetMode(0, SCREEN_W, SCREEN_H);
    sceDisplaySetFrameBuf(sceGeEdramGetAddr(), BUF_W,
                          PSP_DISPLAY_PIXEL_FORMAT_8888,
                          PSP_DISPLAY_SETBUF_NEXTFRAME);
    Show();

    for (i = 0; i < NUM_GAMES; ++i)
    {
        LoadArt(i);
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

    DrawScreen(selected, any);

    // The highlighted game's track (games[].music).
    music_type = ReadSetting(EXTRA_CONFIG, "psp_music_type", 0,
                             PSP_NUM_MUSIC_TYPES - 1, PSP_MUSIC_MP3);
    psp_ultrasound_rate = ReadSetting(EXTRA_CONFIG, "psp_ultrasound_rate",
                                      1, 44100, psp_ultrasound_rate);
    PlayMusic(selected);
    StartSounds(selected);

    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    StartScreenshots();

    // Buttons already down (e.g. Cross from the XMB) don't count.
    sceCtrlReadBufferPositive(&pad, 1);
    prev = pad.Buttons;

    for (;;)
    {
        unsigned int pressed;
        int moved = selected;
        int stick, stick_dir = 0;

        sceDisplayWaitVblankStart();
        CheckMusic();
        sceCtrlReadBufferPositive(&pad, 1);
        pressed = CheckScreenshot(pad.Buttons & ~prev);
        prev = pad.Buttons;

        if (pressed & PSP_CTRL_TRIANGLE)
        {
            custom_t *list;
            int n, c;

            PlaySound(&snd_move);
            c = RunCustomList(&list, &n, &prev, selected);
            if (c >= 0)
            {
                const custom_t *e = &list[c];

                snprintf(chosen, sizeof(chosen), "%s",
                         e->iwad ? e->file : games[e->base].file);
                WriteLastFile(e->file);

                // The standard IWADs keep their own folders.
                for (i = 0; i < NUM_GAMES; ++i)
                {
                    if (IsGameFile(i, e->file))
                    {
                        break;
                    }
                }
                if (i == NUM_GAMES)
                {
                    char dir[64];

                    snprintf(custom_name, sizeof(custom_name), "%.*s",
                             (int) (strlen(e->file) - 4), e->file);
                    if (!e->iwad)
                    {
                        snprintf(custom_pwad, sizeof(custom_pwad), "%s",
                                 e->file);
                        snprintf(custom_base, sizeof(custom_base), "%s",
                                 games[e->base].name);
                    }
                    snprintf(dir, sizeof(dir), "music/%s", custom_name);
                    MakeDir(dir);
                }
                printf("Launcher: starting %s (-iwad %s%s%s)\n", e->file,
                       chosen, custom_pwad[0] ? " -merge " : "", custom_pwad);
                free(list);
                goto start;
            }
            free(list);
            DrawScreen(selected, any);
            continue;
        }

        if (!any)
        {
            continue;       // only HOME (exit callback) leaves
        }

        // The stick moves one tile per push: it has to come back near the
        // centre before it moves again.
        stick = pad.Lx - 128;
        if (stick > -40 && stick < 40)
        {
            stick_armed = 1;
        }
        else if (stick_armed && (stick <= -80 || stick >= 80))
        {
            stick_dir = stick < 0 ? -1 : 1;
            stick_armed = 0;
        }

        if ((pressed & (PSP_CTRL_LEFT | PSP_CTRL_UP | PSP_CTRL_LTRIGGER))
         || stick_dir < 0)
        {
            moved = Step(selected, -1);
        }
        else if ((pressed & (PSP_CTRL_RIGHT | PSP_CTRL_DOWN
                             | PSP_CTRL_RTRIGGER))
              || stick_dir > 0)
        {
            moved = Step(selected, 1);
        }
        else if (pressed & (PSP_CTRL_CROSS | PSP_CTRL_START))
        {
            PlaySound(&snd_select);
            break;
        }

        if (moved != selected)
        {
            selected = moved;
            SetSoundVolume(selected);
            PlaySound(&snd_move);
            DrawScreen(selected, any);
            PlayMusic(selected);
        }
    }

    WriteLastFile(games[selected].file);
    printf("Launcher: starting %s (%s)\n", games[selected].title,
           games[selected].file);
    snprintf(chosen, sizeof(chosen), "%s", games[selected].file);

start:
    PSP_SysButtonsShutdown();       // I_InitJoystick takes them again

    // Until the engine's video takes over.
    FillRect(0, 0, SCREEN_W, SCREEN_H, RGB(0, 0, 0));
    DrawTextCentred(SCREEN_W / 2, SCREEN_H / 2 - 4, "LOADING...", 2, 256);
    Show();

    StopSounds();           // lets the selection sound finish
    EndMusic();
    FreeArt();

    return chosen;
}

const char *PSP_ChosenPwad(void)
{
    return custom_pwad[0] != '\0' ? custom_pwad : NULL;
}

const char *PSP_BaseGameName(void)
{
    return custom_base[0] != '\0' ? custom_base : NULL;
}

void PSP_SetGameName(const char *iwadname)
{
    char *dot;

    // A custom WAD's own folders.
    if (custom_name[0] != '\0')
    {
        snprintf(game_name, sizeof(game_name), "%s", custom_name);
        return;
    }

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
            if (!MoveFile(from, to))
            {
                printf("Launcher: can't move %s to %s\n", from, to);
            }
        }
    }
}

#endif // __PSP__
