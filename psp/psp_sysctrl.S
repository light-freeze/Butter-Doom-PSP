// DoomPSP: import of ARK-4's SystemCtrlForUser library (custom firmware
// system control; PRO and ME use the same NIDs). Only what we need:
// relaunching the EBOOT for Quit Game -> game picker (psp_platform.c), which
// plain sceKernelLoadExec refuses from a user-mode game (0x80020149, illegal
// permission), and looking up a kernel function (psp_sysbuttons.c).
// NIDs from ARK-4's libs/SystemCtrlForUser/SystemCtrlForUser.S.

	.set noreorder

#include "pspimport.s"

	IMPORT_START "SystemCtrlForUser",0x40090000
	IMPORT_FUNC  "SystemCtrlForUser",0x2D10FB28,sctrlKernelLoadExecVSHWithApitype
	IMPORT_FUNC  "SystemCtrlForUser",0x159AF5CC,sctrlHENFindFunction
