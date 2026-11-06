//
// DoomPSP native video: draws Doom's 8-bit frame with the GPU.
//
// The 320x200 frame buffer is used directly as a T8 (8-bit indexed) texture
// and the palette as its 256-entry CLUT, so there is no per-pixel CPU work.
//

#ifndef PSP_VIDEO_H
#define PSP_VIDEO_H

#ifdef __PSP__

#include "SDL.h"

// Set up the GPU and return the 320x200 8-bit frame buffer for Doom to draw
// into (I_VideoBuffer). The frame is drawn at x, y with size w x h on the
// 480x272 screen, with bilinear filtering if linear is non-zero.
unsigned char *PSPVideo_Init(int x, int y, int w, int h, int linear);

// Set the 256-colour palette used for the next frames.
void PSPVideo_SetPalette(const SDL_Color *palette);

// Draw the frame buffer and show it at the next vertical blank.
void PSPVideo_Present(void);

void PSPVideo_Shutdown(void);

#endif // __PSP__

#endif // PSP_VIDEO_H
