//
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
//      System-specific joystick interface.
//


#ifndef __I_JOYSTICK__
#define __I_JOYSTICK__

#include "SDL_gamecontroller.h"

// Number of "virtual" joystick buttons defined in configuration files.
// This needs to be at least as large as the number of different key
// bindings supported by the higher-level game code (joyb* variables).
#define NUM_VIRTUAL_BUTTONS 17

// Max allowed number of virtual mappings. Chosen to be less than joybspeed
// autorun value.
#define MAX_VIRTUAL_BUTTONS 20

// If this bit is set in a configuration file axis value, the axis is
// not actually a joystick axis, but instead is a "button axis". This
// means that instead of reading an SDL joystick axis, we read the
// state of two buttons to get the axis value. This is needed for eg.
// the PS3 SIXAXIS controller, where the D-pad buttons register as
// buttons, not as two axes.
#define BUTTON_AXIS 0x10000

// Query whether a given axis value describes a button axis.
#define IS_BUTTON_AXIS(axis) ((axis) >= 0 && ((axis) & BUTTON_AXIS) != 0)

// Get the individual buttons from a button axis value.
#define BUTTON_AXIS_NEG(axis)  ((axis) & 0xff)
#define BUTTON_AXIS_POS(axis)  (((axis) >> 8) & 0xff)

// Create a button axis value from two button values.
#define CREATE_BUTTON_AXIS(neg, pos) (BUTTON_AXIS | (neg) | ((pos) << 8))

// If this bit is set in an axis value, the axis is not actually a
// joystick axis, but is a "hat" axis. This means that we read (one of)
// the hats on the joystick.
#define HAT_AXIS    0x20000

#define IS_HAT_AXIS(axis) ((axis) >= 0 && ((axis) & HAT_AXIS) != 0)

// Get the hat number from a hat axis value.
#define HAT_AXIS_HAT(axis)         ((axis) & 0xff)
// Which axis of the hat? (horizonal or vertical)
#define HAT_AXIS_DIRECTION(axis)   (((axis) >> 8) & 0xff)

#define CREATE_HAT_AXIS(hat, direction) \
    (HAT_AXIS | (hat) | ((direction) << 8))

#define HAT_AXIS_HORIZONTAL 1
#define HAT_AXIS_VERTICAL   2

// When a trigger reads greater than this, consider it to be pressed.  30 comes
// from XINPUT_GAMEPAD_TRIGGER_THRESHOLD in xinput.h, and is scaled here for
// the SDL_GameController trigger max value.
#define TRIGGER_THRESHOLD (30 * 32767 / 255)

// To be used with SDL_JoystickGetGUIDString; see SDL_joystick.h
#define GUID_STRING_BUF_SIZE 33

// Helper macros for bitpacked directional data from gamepad inputs.
#define DPAD_SHIFT 0
#define LSTICK_SHIFT 4
#define RSTICK_SHIFT 8
#define JOY_GET_DPAD(x) (((x) >> DPAD_SHIFT) & 0xf)
#define JOY_GET_LSTICK(x) (((x) >> LSTICK_SHIFT) & 0xf)
#define JOY_GET_RSTICK(x) (((x) >> RSTICK_SHIFT) & 0xf)

// 4-way direction data for gamepad directional inputs.
enum
{
    JOY_DIR_NONE = 0x0,
    JOY_DIR_UP = 0x1,
    JOY_DIR_DOWN = 0x2,
    JOY_DIR_LEFT = 0x4,
    JOY_DIR_RIGHT = 0x8
};

// Extend the SDL_GameControllerButton enum to include the triggers.
enum
{
    GAMEPAD_BUTTON_TRIGGERLEFT = SDL_CONTROLLER_BUTTON_MAX,
    GAMEPAD_BUTTON_TRIGGERRIGHT,
    GAMEPAD_BUTTON_MAX
};

extern int use_analog;
extern int joystick_turn_sensitivity;
extern int joystick_move_sensitivity;
extern int joystick_look_sensitivity;
#ifdef __PSP__
// Buttons held at the last joystick event (event_t data1 bits).
int I_PSPHeldButtons(void);

#define PSP_STICK_DEAD_ZONE_DEFAULT 20
extern int psp_stick_dead_zone;
// Two-stage turn curve (g_game.c): a precision zone, the first
// psp_precision_zone % of the live travel, where turn speed rises in a
// straight line to psp_precision_speed % of the top speed, then a ramp to
// full speed.
#define PSP_PRECISION_ZONE_DEFAULT   80
#define PSP_PRECISION_SPEED_DEFAULT  15
extern int psp_precision_zone;
extern int psp_precision_speed;
// Turn speeds in degrees per second (g_game.c): psp_turn_speed at full deflection; holding the stick
// at the edge ramps up to psp_edge_speed over psp_edge_ramp hundredths of
// a second (edge speed 0 or not above the turn speed = no edge boost).
#define PSP_TURN_SPEED_DEFAULT       140
#define PSP_EDGE_SPEED_DEFAULT       300
#define PSP_EDGE_RAMP_DEFAULT        30
extern int psp_turn_speed;
extern int psp_edge_speed;
extern int psp_edge_ramp;
// Turning with buttons, (g_game.c): speeds in angleturn
// units per tic (5.2 = 1 degree per second): the start speed for
// psp_button_start_tics tics, then a smooth ramp over psp_button_ramp
// hundredths of a second to the running or walking speed. Vanilla's speeds,
// with its jump after 5 tics (0.14 s) spread over the 0.28 s around it.
#define PSP_BUTTON_START_SPEED_DEFAULT  320
#define PSP_BUTTON_START_TICS_DEFAULT   0
#define PSP_BUTTON_RAMP_DEFAULT         28
#define PSP_BUTTON_RUN_SPEED_DEFAULT    1280
#define PSP_BUTTON_WALK_SPEED_DEFAULT   640
extern int psp_button_start_speed;
extern int psp_button_start_tics;
extern int psp_button_ramp;
extern int psp_button_run_speed;
extern int psp_button_walk_speed;
// 1 = the stick turns the view every frame (g_game.c G_PSPFrameTurn),
// 0 = once per tic as vanilla.
#define PSP_SMOOTH_TURN_DEFAULT      1
extern int psp_smooth_turn;
// Reads the nub now: its position as in a joystick event's data2 / data3
// (fixed point, + = right / down). False if there is no nub to read; with
// x NULL only checks that.
int I_PSPReadStick(int *x, int *y);
#endif

void I_InitJoystick(void);
void I_ShutdownJoystick(void);
void I_UpdateJoystick(void);

void I_BindJoystickVariables(void);

#endif /* #ifndef __I_JOYSTICK__ */

