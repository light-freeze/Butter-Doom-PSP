//
// DoomPSP: the minimal HUD's pictures; see psp_hud.h.
//

#ifdef __PSP__

#include <string.h>

#include "i_swap.h"

#include "psp_hud.h"

#define LEFT_SLOT   31      // the icons are centred in columns this wide
#define RIGHT_SLOT  19
#define LEFT_ICON_H 20      // and drawn smaller if they are taller than this
#define AMMO_ICON_H 12      // (the rocket: as tall as the cell, the next
                            // tallest; user, 2026-12-21)
#define ICON_GAP    4       // icon to number
#define NUMBER_CY   (PSP_HUD_H - 10)    // centre of the bottom numbers
#define ARMOR_CY    (NUMBER_CY - 22)
#define FACE_X      76      // the face's origin, right of three digits
#define FACE_Y      (PSP_HUD_H - 32)
#define KEYS_BOTTOM (PSP_HUD_H - 22)    // above the ammo number
#define KEY_SCALE   2       // the status bar's are tiny (user, 2026-12-21)
#define KEY_GAP     4

// A patch with its top left corner (not its origin) at x, y, each pixel a
// scale x scale block, clipped.
static void DrawPatch(byte *pic, int x, int y, const patch_t *patch,
                      int scale)
{
    int col, i;

    for (col = 0; col < SHORT(patch->width) * scale; ++col)
    {
        const column_t *column = (const column_t *)
            ((const byte *) patch + LONG(patch->columnofs[col / scale]));

        if (x + col < 0 || x + col >= PSP_HUD_W)
        {
            continue;
        }
        while (column->topdelta != 0xff)
        {
            const byte *source = (const byte *) column + 3;

            for (i = 0; i < column->length * scale; ++i)
            {
                int py = y + column->topdelta * scale + i;

                if (py >= 0 && py < PSP_HUD_H)
                {
                    pic[py * PSP_HUD_STRIDE + x + col] = source[i / scale];
                }
            }
            column = (const column_t *)
                ((const byte *) column + column->length + 4);
        }
    }
}

// The palette's nearest colour, never the transparent index.
static int Nearest(const psp_hud_t *hud, int r, int g, int b)
{
    int i, best = 0, best_dist = 0x7fffffff;

    for (i = 0; i < 256; ++i)
    {
        int dr = hud->palette[i * 3] - r;
        int dg = hud->palette[i * 3 + 1] - g;
        int db = hud->palette[i * 3 + 2] - b;
        int dist = dr * dr + dg * dg + db * db;

        if (dist < best_dist && i != hud->transparent)
        {
            best = i;
            best_dist = dist;
        }
    }
    return best;
}

// A patch shrunk to w x h: each pixel the average of those it covers, or
// nothing if most of them are empty.
static void DrawShrunk(byte *pic, int x, int y, int w, int h,
                       const patch_t *patch, const psp_hud_t *hud)
{
    static byte full[PSP_HUD_STRIDE * PSP_HUD_H];
    int pw = SHORT(patch->width), ph = SHORT(patch->height);
    int i, j, u, v;

    // (What wouldn't fit in here is cut off.)
    pw = pw > PSP_HUD_W ? PSP_HUD_W : pw;
    ph = ph > PSP_HUD_H ? PSP_HUD_H : ph;
    memset(full, hud->transparent, sizeof(full));
    DrawPatch(full, 0, 0, patch, 1);

    for (j = 0; j < h; ++j)
    {
        for (i = 0; i < w; ++i)
        {
            int v1 = (j + 1) * ph / h, u1 = (i + 1) * pw / w;
            int r = 0, g = 0, b = 0, n = 0, all = 0;

            for (v = j * ph / h; v < v1; ++v)
            {
                for (u = i * pw / w; u < u1; ++u)
                {
                    int c = full[v * PSP_HUD_STRIDE + u];

                    ++all;
                    if (c != hud->transparent)
                    {
                        r += hud->palette[c * 3];
                        g += hud->palette[c * 3 + 1];
                        b += hud->palette[c * 3 + 2];
                        ++n;
                    }
                }
            }
            if (n * 2 >= all && n > 0 && x + i >= 0 && x + i < PSP_HUD_W
             && y + j >= 0 && y + j < PSP_HUD_H)
            {
                pic[(y + j) * PSP_HUD_STRIDE + x + i] =
                    Nearest(hud, r / n, g / n, b / n);
            }
        }
    }
}

// An icon centred on cx, cy, shrunk if it is larger than max_w x max_h.
static void DrawIcon(byte *pic, int cx, int cy, int max_w, int max_h,
                     const patch_t *patch, const psp_hud_t *hud)
{
    int w, h, pw, ph;

    if (patch == NULL)
    {
        return;
    }
    pw = w = SHORT(patch->width);
    ph = h = SHORT(patch->height);
    if (h > max_h)
    {
        w = (pw * max_h + ph / 2) / ph;
        h = max_h;
    }
    if (w > max_w)
    {
        h = (ph * max_w + pw / 2) / pw;
        w = max_w;
    }
    w = w < 1 ? 1 : w;
    h = h < 1 ? 1 : h;

    if (w == pw && h == ph)
    {
        DrawPatch(pic, cx - w / 2, cy - h / 2, patch, 1);
    }
    else
    {
        DrawShrunk(pic, cx - w / 2, cy - h / 2, w, h, patch, hud);
    }
}

// A number (0-999) from x to the right, or, if right is set, ending at x.
static void DrawNumber(byte *pic, int x, int cy, int value, int right,
                       patch_t *const *digits)
{
    int digit[3], n = 0, w = 0, i;

    value = value < 0 ? 0 : value > 999 ? 999 : value;
    do
    {
        digit[n++] = value % 10;
        w += SHORT(digits[value % 10]->width);
        value /= 10;
    } while (value > 0);

    if (right)
    {
        x -= w;
    }
    for (i = n - 1; i >= 0; --i)
    {
        const patch_t *p = digits[digit[i]];

        DrawPatch(pic, x - SHORT(p->leftoffset),
                  cy - SHORT(p->height) / 2 - SHORT(p->topoffset), p, 1);
        x += SHORT(p->width);
    }
}

void PSPHud_DrawLeft(byte *pic, const psp_hud_t *hud)
{
    memset(pic, hud->transparent, PSP_HUD_STRIDE * PSP_HUD_H);

    DrawIcon(pic, LEFT_SLOT / 2, NUMBER_CY, LEFT_SLOT, LEFT_ICON_H,
             hud->health_icon, hud);
    DrawNumber(pic, LEFT_SLOT + ICON_GAP, NUMBER_CY, hud->health, 0,
               hud->digits);
    if (hud->armor > 0)
    {
        DrawIcon(pic, LEFT_SLOT / 2, ARMOR_CY, LEFT_SLOT, LEFT_ICON_H,
                 hud->armor_icon, hud);
        DrawNumber(pic, LEFT_SLOT + ICON_GAP, ARMOR_CY, hud->armor, 0,
                   hud->digits);
    }
    if (hud->face != NULL)
    {
        // By its origin: the faces' sizes differ.
        DrawPatch(pic, FACE_X - SHORT(hud->face->leftoffset),
                  FACE_Y - SHORT(hud->face->topoffset), hud->face, 1);
    }
}

void PSPHud_DrawRight(byte *pic, const psp_hud_t *hud)
{
    int x = PSP_HUD_W, i;

    memset(pic, hud->transparent, PSP_HUD_STRIDE * PSP_HUD_H);

    if (hud->ammo >= 0)
    {
        DrawIcon(pic, PSP_HUD_W - RIGHT_SLOT + RIGHT_SLOT / 2, NUMBER_CY,
                 RIGHT_SLOT, AMMO_ICON_H, hud->ammo_icon, hud);
        DrawNumber(pic, PSP_HUD_W - RIGHT_SLOT - ICON_GAP, NUMBER_CY,
                   hud->ammo, 1, hud->digits);
    }

    // The keys held, blue, yellow, red from the left.
    for (i = 2; i >= 0; --i)
    {
        const patch_t *p = hud->keys[i];

        if (p != NULL)
        {
            x -= SHORT(p->width) * KEY_SCALE;
            DrawPatch(pic, x, KEYS_BOTTOM - SHORT(p->height) * KEY_SCALE,
                      p, KEY_SCALE);
            x -= KEY_GAP;
        }
    }
}

#endif // __PSP__
