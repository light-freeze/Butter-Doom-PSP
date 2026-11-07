// DoomPSP: import of ARK-4's SystemCtrlForUser library (custom firmware
// system control; PRO and ME use the same NIDs). Only what psp_platform.c
// needs: relaunching the EBOOT for Quit Game -> game picker, which plain
// sceKernelLoadExec refuses from a user-mode game (0x80020149, illegal
// permission). NID from ARK-4's libs/SystemCtrlForUser/SystemCtrlForUser.S.

	.set noreorder

#include "pspimport.s"

	IMPORT_START "SystemCtrlForUser",0x40090000
	IMPORT_FUNC  "SystemCtrlForUser",0x2D10FB28,sctrlKernelLoadExecVSHWithApitype
