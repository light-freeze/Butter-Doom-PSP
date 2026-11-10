//
// Copyright(C) 1993-1996 Id Software, Inc.
// Copyright(C) 2005-2014 Simon Howard
//
// This program is free software; you can redistribute it and/or
// modify it under the terms of the GNU General Public License
// as published by the Free Software Foundation; either version 2
// of the License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// DESCRIPTION:
//	System specific interface stuff.
//


#ifndef __I_VIDEO__
#define __I_VIDEO__

#include "doomtype.h"

// Screen width and height.

#define SCREENWIDTH  320
#define SCREENHEIGHT 200

// Screen height used when aspect_ratio_correct=true.

#define SCREENHEIGHT_4_3 240

typedef boolean (*grabmouse_callback_t)(void);

// Called by D_DoomMain,
// determines the hardware configuration
// and sets up the video mode
void I_InitGraphics (void);

void I_GraphicsCheckCommandLine(void);

void I_ShutdownGraphics(void);

// Takes full 8 bit values.
void I_SetPalette (byte* palette);
int I_GetPaletteIndex(int r, int g, int b);

void I_UpdateNoBlit (void);
void I_FinishUpdate (void);

void I_ReadScreen (pixel_t* scr);

void I_BeginRead (void);

void I_SetWindowTitle(const char *title);

void I_CheckIsScreensaver(void);
void I_SetGrabMouseCallback(grabmouse_callback_t func);

void I_DisplayFPSDots(boolean dots_on);
void I_BindVideoVariables(void);

void I_InitWindowTitle(void);
void I_RegisterWindowIcon(const unsigned int *icon, int width, int height);
void I_InitWindowIcon(void);

// Called before processing any tics in a frame (just after displaying a frame).
// Time consuming syncronous operations are performed here (joystick reading).

void I_StartFrame (void);

// Called before processing each tic in a frame.
// Quick syncronous operations are performed here.

void I_StartTic (void);

// Enable the loading disk image displayed when reading from disk.

void I_EnableLoadingDisk(int xoffs, int yoffs);

extern char *video_driver;
extern boolean screenvisible;

extern int vanilla_keyboard_mapping;
extern boolean screensaver_mode;
extern int usegamma;
#ifdef __PSP__
// Crispy Doom's gamma levels (its crispy->gamma, i_video.c
// I_SetGammaTable): 0-8 darker (-4 to -0.8), 9 OFF, then 0.5, 1 ... 4.
// psp_gamma replaces usegamma (kept in the config for vanilla's sake).
#define PSP_GAMMA_LEVELS 18
#define PSP_GAMMA_OFF    9
extern int psp_gamma;
#endif

#ifdef __PSP__
extern int psp_uncapped_fps;
#endif
extern pixel_t *I_VideoBuffer;

#ifdef __PSP__
// psp_widescreen 1 ("native"): the 3D view is rendered into its own buffer
// at the PSP's full 480x272 (I_RenderBuffer, RENDERWIDTH x RENDERHEIGHT) and
// psp/psp_video.c composites the 320x200 2D layer over it. Otherwise the
// renderer draws into I_VideoBuffer as usual and RENDERWIDTH/HEIGHT are
// SCREENWIDTH/HEIGHT.
#define MAXRENDERWIDTH  480
#define MAXRENDERHEIGHT 272
extern int psp_widescreen;
extern int psp_native_video;
extern int psp_render_native;
extern int rendwidth, rendheight;
extern pixel_t *I_RenderBuffer;
// Rendering into VRAM, I_RenderBuffer alternates between two buffers after
// each frame; the renderer sets this to move its row pointers by delta.
#include <stddef.h>
extern void (*I_RenderBufferMoved)(ptrdiff_t delta);
#define RENDERWIDTH  rendwidth
#define RENDERHEIGHT rendheight

// Where the classic 320x200 picture sits on the 480x272 screen.
extern int psp_classic_x, psp_classic_w, psp_classic_h;

// 2D palette index shown as transparent over the 3D view in native mode:
// pure magenta, unused by every graphic in DOOM.WAD and DOOM2.WAD.
#define PSP_TRANSPARENT_INDEX 251
#else
#define MAXRENDERWIDTH  SCREENWIDTH
#define MAXRENDERHEIGHT SCREENHEIGHT
#define RENDERWIDTH  SCREENWIDTH
#define RENDERHEIGHT SCREENHEIGHT
#endif

extern int screen_width;
extern int screen_height;
extern int fullscreen;
extern int aspect_ratio_correct;
extern int integer_scaling;
extern int smooth_pixel_scaling;
extern int vga_porch_flash;
extern int force_software_renderer;

extern int png_screenshots;

extern char *window_position;
void I_GetWindowPosition(int *x, int *y, int w, int h);

// Joystic/gamepad hysteresis
extern unsigned int joywait;

extern int usemouse;


#endif