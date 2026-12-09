//
// DoomPSP: the system buttons (music note, screen, volume up and down) as
// game buttons. Programs can't read them, and the system acts on them, so
// sceImpose's callbacks in the controller driver are wrapped (as Remapper's
// plugin/src/sysbtn.c does, here from user mode through ARK-4's kernel
// bridge): the wrapper records them and hides the bound ones from the
// system. HOME is never touched.
//

#ifndef PSP_SYSBUTTONS_H
#define PSP_SYSBUTTONS_H

#ifdef __PSP__

// Their joystick button numbers (joyb_* values), after SDL's 0-14.
#define PSP_SYSBTN_FIRST    15
#define PSP_SYSBTN_NOTE     15
#define PSP_SYSBTN_SCREEN   16
#define PSP_SYSBTN_VOLUP    17
#define PSP_SYSBTN_VOLDOWN  18
#define PSP_SYSBTN_COUNT    4

#define PSP_IS_SYSBTN(b) \
    ((b) >= PSP_SYSBTN_FIRST && (b) < PSP_SYSBTN_FIRST + PSP_SYSBTN_COUNT)

// Wraps the callbacks. Without ARK-4's kernel bridge, or if anything looks
// different from what's expected, nothing is changed (logged) and the
// buttons stay the system's.
void PSP_SysButtonsInit(void);

// Puts the callbacks back. Must happen before the program's memory goes
// away (every exit path: I_Quit/I_Error exit functions, HOME).
void PSP_SysButtonsShutdown(void);

// Bit i (button PSP_SYSBTN_FIRST + i) set if the button is down or was
// pressed since the last call. Only blocked buttons: the others are the
// system's.
unsigned int PSP_SysButtonsRead(void);

// The buttons (same bits) the system no longer sees: the bound ones, all
// of them while the Controls page waits for a button.
void PSP_SysButtonsSetBlocked(unsigned int bits);

#endif // __PSP__

#endif // PSP_SYSBUTTONS_H
