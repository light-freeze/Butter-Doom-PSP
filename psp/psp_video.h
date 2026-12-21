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

// Native widescreen: draw buf (w x h, 8-bit, same palette) 1:1 under the 2D
// frame, whose pixels of palette index `transparent` become see-through.
void PSPVideo_SetRenderLayer(unsigned char *buf, int w, int h,
                             int transparent);

// The render layer's own VRAM (480x272 bytes, uncached), for rendering into
// directly: pass it to SetRenderLayer and nothing is copied per frame.
// There are two such buffers: Present returns without waiting for the GPU,
// which still reads the one just presented, so after each Present that
// showed the layer this returns the other one (render the next frame
// there).
unsigned char *PSPVideo_VramRenderBuffer(void);

// Per frame (native widescreen): whether to show the render layer, and the
// 2D row (0-199) from which the screen sides beside the 4:3 picture are
// filled with the border flat (-1: no fill).
void PSPVideo_SetLayers(int show3d, int side_row);

// The 64x64 border flat used for the side fill.
void PSPVideo_SetSideFlat(const unsigned char *flat);

// For the next Present only: a band width screen pixels wide either side of
// the 4:3 picture, its full height, tiled with this 64x64 flat (already
// shaded) in line with the same flat tiled in the 2D frame. The Read This!
// page's background, made a little wider than 320.
void PSPVideo_SetPanel(const unsigned char *flat, int width);

// For the next Present only: a small picture (w x h, at most
// PSPVIDEO_LABEL_W x PSPVIDEO_LABEL_H, main palette, the transparent index
// see-through) outside the 4:3 picture, scaled like it: right of it if
// right is set, else left of it, gap screen pixels from its edge, its bottom
// bottom_gap pixels above the picture's (kept on screen). Pixels of index
// transparent are see-through. Read This!'s page hints.
#define PSPVIDEO_LABEL_W 64
#define PSPVIDEO_LABEL_H 32
void PSPVideo_SetSideLabel(const unsigned char *pix, int w, int h, int right,
                           int gap, int bottom_gap, int transparent);

// The minimal HUD (native widescreen): two pictures in the bottom corners of
// the screen, over the 3D view and under the 2D frame, scaled like it. Draw
// them (psp_hud.h) into PSPVideo_HudPicture's buffers, side 0 left, 1 right;
// they stay until drawn again. Shown from PSPVideo_ShowHud(1) to (0).
unsigned char *PSPVideo_HudPicture(int side);
void PSPVideo_ShowHud(int show);

// Native widescreen melt wipe over the whole screen: MeltStart captures the
// frame on screen (the outgoing one); each MeltStep(tics) advances the melt
// like f_wipe.c's and returns 1 when it is done. Present() draws it on top.
void PSPVideo_MeltStart(void);
int PSPVideo_MeltStep(int tics);

// Draw the frame buffer and show it at the next vertical blank.
void PSPVideo_Present(void);

// Whether the native video is running (PSPVideo_Init done).
int PSPVideo_Active(void);

// Present the current frame again with overlay() called after it is drawn
// and before it is shown, synchronously (no swap thread): for system
// dialogs such as the on-screen keyboard, which draw with the GPU into the
// current draw buffer. Returns 0 (nothing drawn) without native video.
int PSPVideo_PresentOverlay(void (*overlay)(void));

// Saves the frame on screen (480x272) as screenshots/<game>_NNNN.bmp in the
// EBOOT's folder. Returns its path, or NULL if it couldn't (or without the
// native video).
const char *PSPVideo_Screenshot(void);

// The same for any 480x272 picture (0xAABBGGRR, 512 pixels a line), as
// screenshots/<name>_NNNN.bmp; *next is the first number to try (start at
// 1). Works without the video running (the game picker).
const char *PSPVideo_SaveScreen(const unsigned int *front, const char *name,
                                int *next);

void PSPVideo_Shutdown(void);

#endif // __PSP__

#endif // PSP_VIDEO_H
