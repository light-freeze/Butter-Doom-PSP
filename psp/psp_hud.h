//
// DoomPSP: the minimal HUD's two pictures, health, armor (and face) for the bottom
// left corner of the screen, ammo and keys for the bottom right.
// psp_video.c draws them, st_stuff.c says what is in them.
//

#ifndef PSP_HUD_PICTURES_H
#define PSP_HUD_PICTURES_H

#ifdef __PSP__

#include "doomtype.h"
#include "v_patch.h"

// One picture's size in Doom's pixels, and the length of its lines.
#define PSP_HUD_W       108
#define PSP_HUD_H       44
#define PSP_HUD_STRIDE  128

typedef struct
{
    const byte *palette;        // PLAYPAL, for icons drawn smaller
    int transparent;            // index of the pixels with nothing on them
    patch_t *const *digits;     // STTNUM0-9

    // Left. The icons, the face and the keys may be NULL.
    int health;
    int armor;                  // 0: no armor row
    patch_t *health_icon;
    patch_t *armor_icon;
    patch_t *face;

    // Right.
    int ammo;                   // -1: a weapon without any
    patch_t *ammo_icon;
    patch_t *keys[3];
} psp_hud_t;

void PSPHud_DrawLeft(byte *pic, const psp_hud_t *hud);
void PSPHud_DrawRight(byte *pic, const psp_hud_t *hud);

#endif // __PSP__

#endif // PSP_HUD_PICTURES_H
