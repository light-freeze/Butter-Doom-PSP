//
// DoomPSP: the system on-screen keyboard (sceUtilityOsk) for text input,
// e.g. save game names.
//

#ifndef PSP_OSK_H
#define PSP_OSK_H

#ifdef __PSP__

// Shows the keyboard over the current frame (title desc, starting with
// initial) until the player accepts or cancels. On accept, out gets the text
// in Doom's HUD font range (upper case; characters the font lacks dropped),
// at most outsize - 1 characters, and it returns 1; otherwise 0. Returns
// only once every button is released, so the press that closed the
// keyboard doesn't reach the game.
int PSP_OskInput(const char *desc, const char *initial, char *out,
                 int outsize);

#endif // __PSP__

#endif // PSP_OSK_H
