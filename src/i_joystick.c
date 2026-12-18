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
//       SDL Joystick code.
//


#include "SDL.h"
#include "SDL_joystick.h"
#include "SDL_gamecontroller.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "doomtype.h"
#include "d_event.h"
#include "i_joystick.h"
#include "i_system.h"

#include "m_config.h"
#include "m_fixed.h"
#include "m_misc.h"
#include "m_controls.h"

static SDL_GameController *gamepad = NULL;
static SDL_Joystick *joystick = NULL;

// Configuration variables:

// Standard default.cfg Joystick enable/disable

#ifdef __PSP__
// Version of the PSP default button layout last applied. Saved configs
// keep every binding, so a new default layout is applied over them once,
// when this is older than PSP_CONTROLS_VERSION.
// 2: the 2026-11-06 button layout. 3, 4: raise the stick dead zone to the
// new default (bindings kept). 5: the 2026-11-09 stick defaults (dead zone,
// turn/edge speeds, edge ramp, precision zone/speed).
// 6: quick save / quick load on D-pad left / right (if those are free).
// 7: walk/run and strafe unbound by default (only if still on their old
// defaults, D-pad up / down).
// 8: (a 9-level gamma on D-pad up; usegamma was doubled.)
// 9: Crispy's 18 gamma levels in psp_gamma (from usegamma); increase /
// decrease gamma on D-pad up / down (if free).
// 10: vanilla_savegame_limit off (Freedoom's saves can exceed it).
#define PSP_CONTROLS_VERSION 10
#define PSP_CONTROLS_SAVELIMIT_VERSION 10
#define PSP_CONTROLS_GAMMA9_VERSION 8
#define PSP_CONTROLS_GAMMA_VERSION 9
#define PSP_CONTROLS_UNBIND_VERSION 7
#define PSP_CONTROLS_QUICKSAVE_VERSION 6
#define PSP_CONTROLS_STICK_VERSION 5
#define PSP_CONTROLS_LAYOUT_VERSION 2
static int psp_controls_version = 0;
#endif

#ifdef __PSP__
#include <pspctrl.h>

#include "psp_sysbuttons.h"

// System buttons read at this joystick event (PSP_SysButtonsRead).
static unsigned int psp_sys_buttons;

// Buttons down at the previous joystick event (for event_t data7).
static int psp_last_buttons = 0;

int I_PSPHeldButtons(void)
{
    return psp_last_buttons;
}

// Analog nub dead zone, percent of full deflection. Replaces
// joystick_x/y_dead_zone (33) for the nub, which is read raw: SDL's PSP
// driver passes it through an S-curve that, with the 33% dead zone on
// top, left only the outer ~60% of the travel and made small aiming
// adjustments hard. Slider on the Options > Controls page. The remap
// starts at the dead zone's edge: just outside it the output is 0.
int psp_stick_dead_zone = PSP_STICK_DEAD_ZONE_DEFAULT;

// Two-stage turn curve settings (i_joystick.h, g_game.c).
int psp_precision_zone = PSP_PRECISION_ZONE_DEFAULT;
int psp_precision_speed = PSP_PRECISION_SPEED_DEFAULT;

int psp_turn_speed = PSP_TURN_SPEED_DEFAULT;
int psp_edge_speed = PSP_EDGE_SPEED_DEFAULT;
int psp_edge_ramp = PSP_EDGE_RAMP_DEFAULT;
int psp_button_start_speed = PSP_BUTTON_START_SPEED_DEFAULT;
int psp_button_start_tics = PSP_BUTTON_START_TICS_DEFAULT;
int psp_button_ramp = PSP_BUTTON_RAMP_DEFAULT;
int psp_button_run_speed = PSP_BUTTON_RUN_SPEED_DEFAULT;
int psp_button_walk_speed = PSP_BUTTON_WALK_SPEED_DEFAULT;
int psp_smooth_turn = PSP_SMOOTH_TURN_DEFAULT;

// Deflection treated as full. The user's PSP-1001 reached 128 left and
// 127 right (build 48 readout); 118 left the last 7% of travel at full.
#define PSP_NUB_FULL 124

// Raw nub position (0-255, centre 128) to -32767..32767, linear, with the
// dead zone removed so output starts at 0 just past it.
static int PSP_NubAxis(int raw)
{
    int v = raw - 128;
    int mag = v < 0 ? -v : v;
    int dz = 128 * psp_stick_dead_zone / 100;

    if (mag <= dz || dz >= PSP_NUB_FULL)
    {
        return 0;
    }

    mag = (mag - dz) * 32767 / (PSP_NUB_FULL - dz);
    if (mag > 32767)
    {
        mag = 32767;
    }

    return v < 0 ? -mag : mag;
}

// The stick's directions as buttons (PSP_STICK_*): pressed past half the
// live travel, released below 40%, so one held near the threshold doesn't
// press over and over. x, y: an event's data2 / data3.
static int PSP_StickButtons(int x, int y)
{
    static int held = 0;
    int dirs[4] = { -y, y, -x, x };     // up, down, left, right
    int i;

    for (i = 0; i < 4; ++i)
    {
        int bit = 1 << (PSP_STICK_UP + i);

        if (dirs[i] >= FRACUNIT / 2)
        {
            held |= bit;
        }
        else if (dirs[i] < FRACUNIT * 2 / 5)
        {
            held &= ~bit;
        }
    }

    return held;
}
#endif

#ifdef __PSP__
// The PSP's own buttons are an SDL game controller; on by default.
static int usejoystick = 1;
static int use_gamepad = 1;
#else
static int usejoystick = 0;

// Use SDL_gamecontroller interface for the selected device
static int use_gamepad = 0;
#endif

// SDL_GameControllerType of gamepad
static int gamepad_type = 0;

// SDL GUID and index of the joystick to use.
static char *joystick_guid = "";
static int joystick_index = -1;

// Which joystick axis to use for horizontal movement, and whether to
// invert the direction:

static int joystick_x_axis = 0;
static int joystick_x_invert = 0;

// Which joystick axis to use for vertical movement, and whether to
// invert the direction:

static int joystick_y_axis = 1;
static int joystick_y_invert = 0;

// Which joystick axis to use for strafing?

static int joystick_strafe_axis = -1;
static int joystick_strafe_invert = 0;

// Which joystick axis to use for looking?

static int joystick_look_axis = -1;
static int joystick_look_invert = 0;

// Configurable dead zone for each axis, specified as a percentage of the axis
// max value.
static int joystick_x_dead_zone = 33;
static int joystick_y_dead_zone = 33;
static int joystick_strafe_dead_zone = 33;
static int joystick_look_dead_zone = 33;

#ifdef __PSP__
int use_analog = 1;
#else
int use_analog = 0;
#endif

int joystick_turn_sensitivity = 10;
int joystick_move_sensitivity = 10;
int joystick_look_sensitivity = 10;

// Virtual to physical button joystick button mapping. By default this
// is a straight mapping.
static int joystick_physical_buttons[NUM_VIRTUAL_BUTTONS] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16
};

void I_ShutdownGamepad(void)
{
    if (gamepad != NULL)
    {
        SDL_GameControllerClose(gamepad);
        gamepad = NULL;
        SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
    }
}

static int FindFirstGamepad(void)
{
    int i;
    int gamepadindex = -1;

    for (i = 0; i < SDL_NumJoysticks(); ++i)
    {
        if (SDL_IsGameController(i))
        {
            gamepadindex = i;
            break;
        }
    }

    return gamepadindex;
}

static int FindSpecificGamepad(SDL_JoystickGUID guid)
{
    SDL_JoystickGUID dev_guid;
    int i;
    int gamepadindex = -1;

    for (i = 0; i < SDL_NumJoysticks(); ++i)
    {
        dev_guid = SDL_JoystickGetDeviceGUID(i);
        if (!memcmp(&guid, &dev_guid, sizeof(SDL_JoystickGUID)))
        {
            gamepadindex = i;
            break;
        }
    }

    return gamepadindex;
}

static int DeviceIndexGamepad(void)
{
    SDL_JoystickGUID guid, dev_guid;
    int index = -1;

    if (strcmp(joystick_guid, ""))
    {
        guid = SDL_JoystickGetGUIDFromString(joystick_guid);

        // First, look for the gamepad at the previously-used index.
        if (joystick_index >= 0 && joystick_index < SDL_NumJoysticks())
        {
            dev_guid = SDL_JoystickGetDeviceGUID(joystick_index);
            if (!memcmp(&guid, &dev_guid, sizeof(SDL_JoystickGUID)))
            {
                return joystick_index;
            }
        }

        // Maybe the index has moved?
        index = FindSpecificGamepad(guid);
    }

    // If the previous gamepad isn't present, see if a different one is
    // available.
    if (index < 0)
    {
        index = FindFirstGamepad();
    }

    return index;
}

void I_InitGamepad(void)
{
    SDL_JoystickGUID guid;
    int index;

    if (!use_gamepad)
    {
        return;
    }

    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) < 0)
    {
        return;
    }

    index = DeviceIndexGamepad();

    if (index < 0)
    {
        printf("I_InitGamepad: No gamepad found.\n");
        SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
        return;
    }

    gamepad = SDL_GameControllerOpen(index);

    if (gamepad == NULL)
    {
        printf("I_InitGamepad: Failed to open gamepad: %s\n", SDL_GetError());
        SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
        return;
    }

    joystick_index = index;
    gamepad_type = SDL_GameControllerTypeForIndex(index);

    // DoomPSP fix: upstream only allocated when joystick_guid was non-empty,
    // so with no GUID configured it wrote the GUID into the "" literal,
    // which the compiler shares with every other empty string (video_driver
    // among them). Always use a fresh buffer.
    joystick_guid = malloc(GUID_STRING_BUF_SIZE);

    guid = SDL_JoystickGetDeviceGUID(joystick_index);
    SDL_JoystickGetGUIDString(guid, joystick_guid, GUID_STRING_BUF_SIZE);

    // GameController events do not fire if Joystick events are disabled.
    SDL_JoystickEventState(SDL_ENABLE);
    SDL_GameControllerEventState(SDL_ENABLE);

    printf("I_InitGamepad: %s\n", SDL_GameControllerName(gamepad));
    I_AtExit(I_ShutdownGamepad, true);
}

static int GetTriggerStateGamepad(SDL_GameControllerAxis trigger)
{
    return (SDL_GameControllerGetAxis(gamepad, trigger) > TRIGGER_THRESHOLD);
}

// Get the state of the given virtual button.

static int ReadButtonStateGamepad(int vbutton)
{
    int physbutton, state;

    // Map from virtual button to physical (SDL) button.
    if (vbutton < NUM_VIRTUAL_BUTTONS)
    {
        physbutton = joystick_physical_buttons[vbutton];
    }
    else
    {
        physbutton = vbutton;
    }

#ifdef __PSP__
    // Note, screen, volume up/down: 15-18, after SDL's buttons (which go no
    // higher than 14 on the PSP).
    if (PSP_IS_SYSBTN(physbutton))
    {
        return (psp_sys_buttons >> (physbutton - PSP_SYSBTN_FIRST)) & 1;
    }
#endif

    switch (physbutton)
    {
        case GAMEPAD_BUTTON_TRIGGERLEFT:
            state = GetTriggerStateGamepad(SDL_CONTROLLER_AXIS_TRIGGERLEFT);
            break;

        case GAMEPAD_BUTTON_TRIGGERRIGHT:
            state = GetTriggerStateGamepad(SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
            break;

        default:
            state = SDL_GameControllerGetButton(gamepad, physbutton);
            break;
    }

    return state;
}

// Get a bitmask of all currently-pressed buttons

static int GetButtonsStateGamepad(void)
{
    int i;
    int result = 0;

    for (i = 0; i < MAX_VIRTUAL_BUTTONS; ++i)
    {
        if (ReadButtonStateGamepad(i))
        {
            result |= 1u << i;
        }
    }

    return result;
}

// Read the state of an axis, inverting if necessary.

static int GetAxisStateGamepad(const int *axis_values, int axis, int invert,
                               int dead_zone)
{
    int result;

    // Axis -1 means disabled.

    if (axis < 0)
    {
        return 0;
    }

    // Dead zone is expressed as percentage of axis max value
    dead_zone = 32768 * dead_zone / 100;

    result = axis_values[axis];

    if (result < dead_zone && result > -dead_zone)
    {
        return 0;
    }

    if (invert)
    {
        result = -result;
    }

    result *= FRACUNIT / 32768; // Want FXP number between -1 and 1

    return result;
}

#define DIRECTION_DEADZONE (50 * 32768 / 100)

static int GetDirectionalInputGamepad(const int *axis_values)
{
    int value;
    int dpad = JOY_DIR_NONE;
    int leftstick = JOY_DIR_NONE;
    int rightstick = JOY_DIR_NONE;

    // Dpad.
    if (SDL_GameControllerGetButton(gamepad, SDL_CONTROLLER_BUTTON_DPAD_UP))
    {
        dpad |=  JOY_DIR_UP;
    }

    if (SDL_GameControllerGetButton(gamepad, SDL_CONTROLLER_BUTTON_DPAD_DOWN))
    {
        dpad |=  JOY_DIR_DOWN;
    }

    if (SDL_GameControllerGetButton(gamepad, SDL_CONTROLLER_BUTTON_DPAD_LEFT))
    {
        dpad |=  JOY_DIR_LEFT;
    }

    if (SDL_GameControllerGetButton(gamepad, SDL_CONTROLLER_BUTTON_DPAD_RIGHT))
    {
        dpad |= JOY_DIR_RIGHT;
    }

    // Left stick.
    value = axis_values[SDL_CONTROLLER_AXIS_LEFTY];

    if (value > DIRECTION_DEADZONE || value < -DIRECTION_DEADZONE)
    {
        if (value > 0)
        {
            leftstick |= JOY_DIR_DOWN;
        }
        else
        {
            leftstick |= JOY_DIR_UP;
        }
    }

    value = axis_values[SDL_CONTROLLER_AXIS_LEFTX];

    if (value > DIRECTION_DEADZONE || value < -DIRECTION_DEADZONE)
    {
        if (value > 0)
        {
            leftstick |= JOY_DIR_RIGHT;
        }
        else
        {
            leftstick |= JOY_DIR_LEFT;
        }
    }

    // Right stick.
    value = axis_values[SDL_CONTROLLER_AXIS_RIGHTX];

    if (value > DIRECTION_DEADZONE || value < -DIRECTION_DEADZONE)
    {
        if (value > 0)
        {
            rightstick |= JOY_DIR_RIGHT;
        }
        else
        {
            rightstick |= JOY_DIR_LEFT;
        }
    }

    value = axis_values[SDL_CONTROLLER_AXIS_RIGHTY];

    if (value > DIRECTION_DEADZONE || value < -DIRECTION_DEADZONE)
    {
        if (value > 0)
        {
            rightstick |= JOY_DIR_DOWN;
        }
        else
        {
            rightstick |= JOY_DIR_UP;
        }
    }

    return ((dpad << DPAD_SHIFT) | (leftstick << LSTICK_SHIFT) |
            (rightstick << RSTICK_SHIFT));
}

void I_UpdateGamepad(void)
{
    if (gamepad != NULL)
    {
        event_t ev;
        int axis_values[SDL_CONTROLLER_AXIS_MAX];

        axis_values[SDL_CONTROLLER_AXIS_LEFTX] =
            SDL_GameControllerGetAxis(gamepad, SDL_CONTROLLER_AXIS_LEFTX);

        axis_values[SDL_CONTROLLER_AXIS_LEFTY] =
            SDL_GameControllerGetAxis(gamepad, SDL_CONTROLLER_AXIS_LEFTY);

        axis_values[SDL_CONTROLLER_AXIS_RIGHTX] =
            SDL_GameControllerGetAxis(gamepad, SDL_CONTROLLER_AXIS_RIGHTX);

        axis_values[SDL_CONTROLLER_AXIS_RIGHTY] =
            SDL_GameControllerGetAxis(gamepad, SDL_CONTROLLER_AXIS_RIGHTY);

#ifdef __PSP__
        // The nub read raw and linear (see PSP_NubAxis), with its own
        // dead zone already applied: none is applied again below.
        {
            SceCtrlData pad;

            if (sceCtrlPeekBufferPositive(&pad, 1) > 0)
            {
                axis_values[SDL_CONTROLLER_AXIS_LEFTX] = PSP_NubAxis(pad.Lx);
                axis_values[SDL_CONTROLLER_AXIS_LEFTY] = PSP_NubAxis(pad.Ly);
            }
        }
#define joystick_x_dead_zone      0
#define joystick_y_dead_zone      0
#define joystick_strafe_dead_zone 0
#define joystick_look_dead_zone   0

        psp_sys_buttons = PSP_SysButtonsRead();
#endif

        ev.type = ev_joystick;
        ev.data1 = GetButtonsStateGamepad();
        ev.data2 = GetAxisStateGamepad(axis_values, joystick_x_axis,
                                       joystick_x_invert, joystick_x_dead_zone);
        ev.data3 = GetAxisStateGamepad(axis_values, joystick_y_axis,
                                       joystick_y_invert, joystick_y_dead_zone);
        ev.data4 = GetAxisStateGamepad(axis_values, joystick_strafe_axis,
                                       joystick_strafe_invert,
                                       joystick_strafe_dead_zone);
        ev.data5 = GetAxisStateGamepad(axis_values, joystick_look_axis,
                                       joystick_look_invert,
                                       joystick_look_dead_zone);
        ev.data6 = GetDirectionalInputGamepad(axis_values);
#ifdef __PSP__
        ev.data1 |= PSP_StickButtons(ev.data2, ev.data3);
        ev.data7 = ev.data1 & ~psp_last_buttons;
        psp_last_buttons = ev.data1;
#undef joystick_x_dead_zone
#undef joystick_y_dead_zone
#undef joystick_strafe_dead_zone
#undef joystick_look_dead_zone
#endif

        D_PostEvent(&ev);
    }
}

#ifdef __PSP__
int I_PSPReadStick(int *x, int *y)
{
    SceCtrlData pad;

    if (gamepad == NULL || joystick_x_axis != SDL_CONTROLLER_AXIS_LEFTX
     || joystick_y_axis != SDL_CONTROLLER_AXIS_LEFTY)
    {
        return 0;
    }

    if (x == NULL)
    {
        return 1;
    }

    *x = *y = 0;
    if (sceCtrlPeekBufferPositive(&pad, 1) > 0)
    {
        *x = PSP_NubAxis(pad.Lx) * (FRACUNIT / 32768);
        *y = PSP_NubAxis(pad.Ly) * (FRACUNIT / 32768);
        *x = joystick_x_invert ? -*x : *x;
        *y = joystick_y_invert ? -*y : *y;
    }
    return 1;
}
#endif

void I_ShutdownJoystick(void)
{
    if (joystick != NULL)
    {
        SDL_JoystickClose(joystick);
        joystick = NULL;
        SDL_QuitSubSystem(SDL_INIT_JOYSTICK);
    }
}

static boolean IsValidAxis(int axis)
{
    int num_axes;

    if (axis < 0)
    {
        return true;
    }

    if (IS_BUTTON_AXIS(axis))
    {
        return true;
    }

    if (IS_HAT_AXIS(axis))
    {
        return HAT_AXIS_HAT(axis) < SDL_JoystickNumHats(joystick);
    }

    num_axes = SDL_JoystickNumAxes(joystick);

    return axis < num_axes;
}

static int DeviceIndex(void)
{
    SDL_JoystickGUID guid, dev_guid;
    int i;

    guid = SDL_JoystickGetGUIDFromString(joystick_guid);

    // GUID identifies a class of device rather than a specific device.
    // Check if joystick_index has the expected GUID, as this can act
    // as a tie-breaker in case there are multiple identical devices.
    if (joystick_index >= 0 && joystick_index < SDL_NumJoysticks())
    {
        dev_guid = SDL_JoystickGetDeviceGUID(joystick_index);
        if (!memcmp(&guid, &dev_guid, sizeof(SDL_JoystickGUID)))
        {
            return joystick_index;
        }
    }

    // Check all devices to look for one with the expected GUID.
    for (i = 0; i < SDL_NumJoysticks(); ++i)
    {
        dev_guid = SDL_JoystickGetDeviceGUID(i);
        if (!memcmp(&guid, &dev_guid, sizeof(SDL_JoystickGUID)))
        {
            printf("I_InitJoystick: Joystick moved to index %d.\n", i);
            return i;
        }
    }

    // No joystick found with the expected GUID.
    return -1;
}

void I_InitJoystick(void)
{
    int index;

#ifdef __PSP__
    if (psp_controls_version < PSP_CONTROLS_LAYOUT_VERSION)
    {
        PSP_SetDefaultJoyButtons();
    }
    else if (psp_controls_version < PSP_CONTROLS_STICK_VERSION)
    {
        psp_stick_dead_zone = PSP_STICK_DEAD_ZONE_DEFAULT;
        psp_turn_speed = PSP_TURN_SPEED_DEFAULT;
        psp_edge_speed = PSP_EDGE_SPEED_DEFAULT;
        psp_edge_ramp = PSP_EDGE_RAMP_DEFAULT;
        psp_precision_zone = PSP_PRECISION_ZONE_DEFAULT;
        psp_precision_speed = PSP_PRECISION_SPEED_DEFAULT;
    }
    if (psp_controls_version < PSP_CONTROLS_QUICKSAVE_VERSION)
    {
        // The new quick save / load defaults, unless the player has put
        // something else on those buttons.
        int *b[] = { &joybfire, &joybstrafe, &joybuse, &joybspeed,
                     &joybstrafeleft, &joybstraferight, &joybprevweapon,
                     &joybnextweapon, &joybautomap };
        boolean left_free = true, right_free = true;
        int i;

        for (i = 0; i < (int) arrlen(b); ++i)
        {
            left_free &= *b[i] != 13;
            right_free &= *b[i] != 14;
        }
        joybquicksave = left_free ? 13 : -1;
        joybquickload = right_free ? 14 : -1;
    }
    if (psp_controls_version < PSP_CONTROLS_UNBIND_VERSION)
    {
        if (joybspeed == 11)
        {
            joybspeed = -1;
        }
        if (joybstrafe == 12)
        {
            joybstrafe = -1;
        }
    }
    if (psp_controls_version < PSP_CONTROLS_GAMMA_VERSION)
    {
        // Gamma up / down on D-pad up / down unless another control has
        // them. The level carries over: vanilla's 0-4 (version 8's 0-8,
        // which doubled it) is Crispy's 9 + 2 * level.
        extern int usegamma;            // i_video.c
        extern int psp_gamma;
        int *b[] = { &joybfire, &joybstrafe, &joybuse, &joybspeed,
                     &joybstrafeleft, &joybstraferight, &joybprevweapon,
                     &joybnextweapon, &joybautomap, &joybquicksave,
                     &joybquickload };
        boolean up_free = true, down_free = true;
        int i;

        for (i = 0; i < (int) arrlen(b); ++i)
        {
            up_free &= *b[i] != 11;
            down_free &= *b[i] != 12;
        }
        joybgammaup = up_free ? 11 : -1;
        joybgammadown = down_free ? 12 : -1;

        if (psp_controls_version >= PSP_CONTROLS_GAMMA9_VERSION
         && usegamma >= 0 && usegamma <= 8)
        {
            usegamma /= 2;
        }
        if (usegamma >= 0 && usegamma <= 4)
        {
            psp_gamma = 9 + 2 * usegamma;   // 9: PSP_GAMMA_OFF
        }
    }
    if (psp_controls_version < PSP_CONTROLS_SAVELIMIT_VERSION)
    {
        extern int vanilla_savegame_limit;  // g_game.c

        vanilla_savegame_limit = 0;
    }
    psp_controls_version = PSP_CONTROLS_VERSION;

    // The nub is read directly in I_UpdateGamepad (SDL sets this too).
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    // Note, screen and volume buttons as game buttons 15-18 (while bound;
    // m_menu.c sets which). Undone on every exit path: here (I_Quit and
    // I_Error) and in the HOME exit callback.
    PSP_SysButtonsInit();
    I_AtExit(PSP_SysButtonsShutdown, true);
#endif

#ifdef __PSP__
    // No GUID needed: the built-in pad is the first (only) gamepad.
    if (!usejoystick)
    {
        return;
    }
#else
    if (!usejoystick || !strcmp(joystick_guid, ""))
    {
        return;
    }
#endif

    if (use_gamepad)
    {
        I_InitGamepad();
        return;
    }

    if (SDL_InitSubSystem(SDL_INIT_JOYSTICK) < 0)
    {
        return;
    }

    index = DeviceIndex();

    if (index < 0)
    {
        printf("I_InitJoystick: Couldn't find joystick with GUID \"%s\": "
               "device not found or not connected?\n",
               joystick_guid);
        SDL_QuitSubSystem(SDL_INIT_JOYSTICK);
        return;
    }

    // Open the joystick

    joystick = SDL_JoystickOpen(index);

    if (joystick == NULL)
    {
        printf("I_InitJoystick: Failed to open joystick #%i: %s\n", index,
               SDL_GetError());
        SDL_QuitSubSystem(SDL_INIT_JOYSTICK);
        return;
    }

    if (!IsValidAxis(joystick_x_axis)
     || !IsValidAxis(joystick_y_axis)
     || !IsValidAxis(joystick_strafe_axis)
     || !IsValidAxis(joystick_look_axis))
    {
        printf("I_InitJoystick: Invalid joystick axis for configured joystick "
               "(run joystick setup again)\n");

        SDL_JoystickClose(joystick);
        joystick = NULL;
        SDL_QuitSubSystem(SDL_INIT_JOYSTICK);
    }

    SDL_JoystickEventState(SDL_ENABLE);

    // Initialized okay!

    printf("I_InitJoystick: %s\n", SDL_JoystickName(joystick));

    I_AtExit(I_ShutdownJoystick, true);
}

static boolean IsAxisButton(int physbutton)
{
    if (IS_BUTTON_AXIS(joystick_x_axis))
    {
        if (physbutton == BUTTON_AXIS_NEG(joystick_x_axis)
         || physbutton == BUTTON_AXIS_POS(joystick_x_axis))
        {
            return true;
        }
    }
    if (IS_BUTTON_AXIS(joystick_y_axis))
    {
        if (physbutton == BUTTON_AXIS_NEG(joystick_y_axis)
         || physbutton == BUTTON_AXIS_POS(joystick_y_axis))
        {
            return true;
        }
    }
    if (IS_BUTTON_AXIS(joystick_strafe_axis))
    {
        if (physbutton == BUTTON_AXIS_NEG(joystick_strafe_axis)
         || physbutton == BUTTON_AXIS_POS(joystick_strafe_axis))
        {
            return true;
        }
    }
    if (IS_BUTTON_AXIS(joystick_look_axis))
    {
        if (physbutton == BUTTON_AXIS_NEG(joystick_look_axis)
         || physbutton == BUTTON_AXIS_POS(joystick_look_axis))
        {
            return true;
        }
    }

    return false;
}

// Get the state of the given virtual button.

static int ReadButtonState(int vbutton)
{
    int physbutton;

    // Map from virtual button to physical (SDL) button.
    if (vbutton < NUM_VIRTUAL_BUTTONS)
    {
        physbutton = joystick_physical_buttons[vbutton];
    }
    else
    {
        physbutton = vbutton;
    }

    // Never read axis buttons as buttons.
    if (IsAxisButton(physbutton))
    {
        return 0;
    }

    return SDL_JoystickGetButton(joystick, physbutton);
}

// Get a bitmask of all currently-pressed buttons

static int GetButtonsState(void)
{
    int i;
    int result = 0;

    for (i = 0; i < MAX_VIRTUAL_BUTTONS; ++i)
    {
        if (ReadButtonState(i))
        {
            result |= 1 << i;
        }
    }

    return result;
}

// Read the state of an axis, inverting if necessary.

static int GetAxisState(int axis, int invert, int dead_zone)
{
    int result;

    // Axis -1 means disabled.

    if (axis < 0)
    {
        return 0;
    }

    // Is this a button axis, or a hat axis?
    // If so, we need to handle it specially.

    result = 0;

    if (IS_BUTTON_AXIS(axis))
    {
        if (SDL_JoystickGetButton(joystick, BUTTON_AXIS_NEG(axis)))
        {
            result -= 32767;
        }
        if (SDL_JoystickGetButton(joystick, BUTTON_AXIS_POS(axis)))
        {
            result += 32767;
        }
    }
    else if (IS_HAT_AXIS(axis))
    {
        int direction = HAT_AXIS_DIRECTION(axis);
        int hatval = SDL_JoystickGetHat(joystick, HAT_AXIS_HAT(axis));

        if (direction == HAT_AXIS_HORIZONTAL)
        {
            if ((hatval & SDL_HAT_LEFT) != 0)
            {
                result -= 32767;
            }
            else if ((hatval & SDL_HAT_RIGHT) != 0)
            {
                result += 32767;
            }
        }
        else if (direction == HAT_AXIS_VERTICAL)
        {
            if ((hatval & SDL_HAT_UP) != 0)
            {
                result -= 32767;
            }
            else if ((hatval & SDL_HAT_DOWN) != 0)
            {
                result += 32767;
            }
        }
    }
    else
    {
        result = SDL_JoystickGetAxis(joystick, axis);

        // Dead zone is expressed as percentage of axis max value
        dead_zone = 32768 * dead_zone / 100;

        if (result < dead_zone && result > -dead_zone)
        {
            result = 0;
        }
    }

    if (invert)
    {
        result = -result;
    }

    result *= FRACUNIT / 32768; // Want FXP number between -1 and 1

    return result;
}

static int GetDirectionalInput(int x, int y)
{
    int retval = JOY_DIR_NONE;

    if (x > 0)
    {
        retval |= JOY_DIR_RIGHT;
    }
    else if (x < 0)
    {
        retval |= JOY_DIR_LEFT;
    }

    if (y > 0)
    {
        retval |= JOY_DIR_DOWN;
    }
    else if (y < 0)
    {
        retval |= JOY_DIR_UP;
    }

    return (retval << DPAD_SHIFT);
}

void I_UpdateJoystick(void)
{
    if (use_gamepad)
    {
        I_UpdateGamepad();
        return;
    }

    if (joystick != NULL)
    {
        event_t ev;

        ev.type = ev_joystick;
        ev.data1 = GetButtonsState();
        ev.data2 = GetAxisState(joystick_x_axis, joystick_x_invert,
                                joystick_x_dead_zone);
        ev.data3 = GetAxisState(joystick_y_axis, joystick_y_invert,
                                joystick_y_dead_zone);
        ev.data4 = GetAxisState(joystick_strafe_axis, joystick_strafe_invert,
                                joystick_strafe_dead_zone);
        ev.data5 = GetAxisState(joystick_look_axis, joystick_look_invert,
                                joystick_look_dead_zone);
        ev.data6 = GetDirectionalInput(ev.data2, ev.data3);
#ifdef __PSP__
        ev.data7 = ev.data1 & ~psp_last_buttons;
        psp_last_buttons = ev.data1;
#endif
        D_PostEvent(&ev);
    }
}

void I_BindJoystickVariables(void)
{
    int i;

    M_BindIntVariable("use_joystick",          &usejoystick);
    M_BindIntVariable("use_gamepad",           &use_gamepad);
    M_BindIntVariable("gamepad_type",          &gamepad_type);
#ifdef __PSP__
    M_BindIntVariable("psp_controls_version",  &psp_controls_version);
    M_BindIntVariable("psp_stick_dead_zone",   &psp_stick_dead_zone);
    M_BindIntVariable("psp_precision_zone",    &psp_precision_zone);
    M_BindIntVariable("psp_precision_speed",   &psp_precision_speed);
    M_BindIntVariable("psp_turn_speed",        &psp_turn_speed);
    M_BindIntVariable("psp_edge_speed",        &psp_edge_speed);
    M_BindIntVariable("psp_edge_ramp",         &psp_edge_ramp);
    M_BindIntVariable("psp_button_start_speed", &psp_button_start_speed);
    M_BindIntVariable("psp_button_start_tics", &psp_button_start_tics);
    M_BindIntVariable("psp_button_ramp",       &psp_button_ramp);
    M_BindIntVariable("psp_button_run_speed",  &psp_button_run_speed);
    M_BindIntVariable("psp_button_walk_speed", &psp_button_walk_speed);
    M_BindIntVariable("psp_smooth_turn",       &psp_smooth_turn);
#endif
    M_BindStringVariable("joystick_guid",      &joystick_guid);
    M_BindIntVariable("joystick_index",        &joystick_index);
    M_BindIntVariable("joystick_x_axis",       &joystick_x_axis);
    M_BindIntVariable("joystick_y_axis",       &joystick_y_axis);
    M_BindIntVariable("joystick_strafe_axis",  &joystick_strafe_axis);
    M_BindIntVariable("joystick_x_invert",     &joystick_x_invert);
    M_BindIntVariable("joystick_y_invert",     &joystick_y_invert);
    M_BindIntVariable("joystick_strafe_invert",&joystick_strafe_invert);
    M_BindIntVariable("joystick_look_axis",    &joystick_look_axis);
    M_BindIntVariable("joystick_look_invert",  &joystick_look_invert);
    M_BindIntVariable("joystick_x_dead_zone", &joystick_x_dead_zone);
    M_BindIntVariable("joystick_y_dead_zone", &joystick_y_dead_zone);
    M_BindIntVariable("joystick_strafe_dead_zone", &joystick_strafe_dead_zone);
    M_BindIntVariable("joystick_look_dead_zone", &joystick_look_dead_zone);
    M_BindIntVariable("use_analog", &use_analog);
    M_BindIntVariable("joystick_turn_sensitivity", &joystick_turn_sensitivity);
    M_BindIntVariable("joystick_move_sensitivity", &joystick_move_sensitivity);
    M_BindIntVariable("joystick_look_sensitivity", &joystick_look_sensitivity);

    for (i = 0; i < NUM_VIRTUAL_BUTTONS; ++i)
    {
        char name[32];
        M_snprintf(name, sizeof(name), "joystick_physical_button%i", i);
        M_BindIntVariable(name, &joystick_physical_buttons[i]);
    }
}

