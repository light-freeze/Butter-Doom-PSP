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
//	DOOM selection menu, options, episode etc.
//	Sliders and icons. Kinda widget stuff.
//


#include <stdlib.h>
#include <ctype.h>


#include "doomdef.h"
#include "doomkeys.h"
#include "dstrings.h"

#include "d_main.h"
#include "deh_main.h"

#include "i_input.h"
#include "i_joystick.h"
#include "i_swap.h"
#include "i_system.h"
#include "i_timer.h"
#include "i_video.h"
#include "m_misc.h"
#include "v_video.h"
#include "w_wad.h"
#include "z_zone.h"

#include "r_local.h"


#include "hu_stuff.h"

#include "g_game.h"

#include "m_argv.h"
#include "m_controls.h"
#include "p_saveg.h"
#include "p_setup.h"

#include "s_sound.h"

#include "doomstat.h"

// Data.
#include "sounds.h"

#include "m_menu.h"

#ifdef __PSP__
#include <math.h>
#include "psp_platform.h"
#include "psp_sysbuttons.h"
#include "i_joystick.h"
#include "i_video.h"
#include "m_config.h"

// Options > Controls is drawn this many pixels below its row, so it
// doesn't crowd the entry above (its picture is taller than the others).
// User-tuned: 3, then 2 px higher.
#define PSP_CONTROLS_ENTRY_DROP 1
// Freedoom (user, 2026-12-17): its Always Run picture sits 2 px higher and
// Controls 1 px (the skull follows), and On/Off goes 16 px further right: Freedoom's M_MSGON/M_MSGOFF
// have a left offset of 20 (Doom's 0), so they ran into "Always Run".
// Doom's Always Run sits 1 px higher (user, 2026-12-18).
#define PSP_RUN_RAISE (gamevariant == freedoom ? 2 : 1)
#define PSP_FREEDOOM_CONTROLS_RAISE (gamevariant == freedoom ? 1 : 0)
#define PSP_FREEDOOM_ONOFF_NUDGE (gamevariant == freedoom ? 16 : 0)

// Native widescreen ignores the screen size, so the Options menu has "HUD"
// in place of "Screen Size" and no slider row (M_Init, M_DrawOptions).
static boolean psp_no_screensize;

// The Options entry and the Controls page title (M_Init), or NULL.
#include "psp_art.h"
#include "psp_gus.h"
#include "psp_me.h"
#include "am_map.h"
#include "st_stuff.h"
static patch_t *psp_controls_patch;
static patch_t *psp_alwaysrun_patch;
static patch_t *psp_controls_title_patch;
static patch_t *psp_sound_patch;        // in place of M_SVOL, entry and title
static patch_t *psp_cheats_patch;       // entry and title
static patch_t *psp_music_patch;        // Sound > Music, and its choices
static patch_t *psp_music_type_patch[PSP_NUM_MUSIC_TYPES];
static patch_t *psp_me_patch;           // Sound > Media Engine
static patch_t *psp_me_trial_patch;
static const char *msgNames[2];         // M_DrawOptions
static patch_t *psp_hud_patch;          // Options > HUD, and its choices
static patch_t *psp_hud_choice_patch[PSP_NUM_HUDS];
static patch_t *psp_help_title_patch;   // Read This! page title

// Shareware: Read This! is HELP2 then the controls page (M_Init).
static boolean psp_help_two_pages;
#define PSP_JOYB_L 9            // SDL_CONTROLLER_BUTTON_LEFTSHOULDER
#define PSP_JOYB_R 10           // SDL_CONTROLLER_BUTTON_RIGHTSHOULDER
#define PSP_JOYB_DPAD_LEFT 13   // SDL_CONTROLLER_BUTTON_DPAD_LEFT
#define PSP_JOYB_DPAD_RIGHT 14  // SDL_CONTROLLER_BUTTON_DPAD_RIGHT
#endif


//
// defaulted values
//
int			mouseSensitivity = 5;

// Show messages has default, 0 = off, 1 = on
int			showMessages = 1;
	

// Blocky mode, has default, 0 = high, 1 = normal
int			detailLevel = 0;
int			screenblocks = 9;

// temp for screenblocks (0-9)
int			screenSize;

// -1 = no quicksave slot picked!
int			quickSaveSlot;

 // 1 = message to be printed
int			messageToPrint;
// ...and here is the message string!
const char		*messageString;

// message x & y
int			messx;
int			messy;
int			messageLastMenuActive;

// timed message = no input from user
boolean			messageNeedsInput;

void    (*messageRoutine)(int response);

char gammamsg[5][26] =
{
    GAMMALVL0,
    GAMMALVL1,
    GAMMALVL2,
    GAMMALVL3,
    GAMMALVL4
};

#ifdef __PSP__
// Crispy Doom's gamma messages (its gammamsg, d_englsh.h GAMMALVL*) for
// psp_gamma 0-17; vanilla's DEHACKED-replaceable ones at levels 9-17 odd.
static const char *M_PSPGammaMessage(int level)
{
    static const char *const crispy[PSP_GAMMA_LEVELS] =
    {
        "Gamma correction level -4",
        "Gamma correction level -3.6",
        "Gamma correction level -3.2",
        "Gamma correction level -2.8",
        "Gamma correction level -2.4",
        "Gamma correction level -2.0",
        "Gamma correction level -1.6",
        "Gamma correction level -1.2",
        "Gamma correction level -0.8",
        NULL,
        "Gamma correction level 0.5",
        NULL,
        "Gamma correction level 1.5",
        NULL,
        "Gamma correction level 2.5",
        NULL,
        "Gamma correction level 3.5",
        NULL,
    };

    return crispy[level] != NULL
         ? crispy[level] : DEH_String(gammamsg[(level - PSP_GAMMA_OFF) / 2]);
}

// Gamma up (dir 1) or down (-1), stopping at the ends (the gamma buttons),
// or round from the top (dir 0: F11, as Crispy).
static void M_PSPStepGamma(int dir)
{
    if (dir == 0)
    {
        psp_gamma = (psp_gamma + 1) % PSP_GAMMA_LEVELS;
    }
    else
    {
        psp_gamma += dir;
        psp_gamma = psp_gamma < 0 ? 0 : psp_gamma >= PSP_GAMMA_LEVELS
                                      ? PSP_GAMMA_LEVELS - 1 : psp_gamma;
    }
    players[consoleplayer].message = M_PSPGammaMessage(psp_gamma);
    I_SetPalette(W_CacheLumpName(DEH_String("PLAYPAL"), PU_CACHE));
}
#endif

// we are going to be entering a savegame string
int			saveStringEnter;              
int             	saveSlot;	// which slot to save in
int			saveCharIndex;	// which char we're editing
static boolean          joypadSave = false; // was the save action initiated by joypad?
// old save description before edit
char			saveOldString[SAVESTRINGSIZE];  

boolean			inhelpscreens;
boolean			menuactive;

#define SKULLXOFF		-32
#define LINEHEIGHT		16

char			savegamestrings[10][SAVESTRINGSIZE];

char	endstring[160];

static boolean opldev;

//
// MENU TYPEDEFS
//
typedef struct
{
    // 0 = no cursor here, 1 = ok, 2 = arrows ok
    short	status;
    
    char	name[10];
    
    // choice = menu item #.
    // if status = 2,
    //   choice=0:leftarrow,1:rightarrow
    void	(*routine)(int choice);
    
    // hotkey in menu
    char	alphaKey;			
} menuitem_t;



typedef struct menu_s
{
    short		numitems;	// # of menu items
    struct menu_s*	prevMenu;	// previous menu
    menuitem_t*		menuitems;	// menu items
    void		(*routine)();	// draw routine
    short		x;
    short		y;		// x,y of menu
    short		lastOn;		// last item user was on in menu
} menu_t;

short		itemOn;			// menu item skull is on
short		skullAnimCounter;	// skull animation counter
short		whichSkull;		// which skull to draw

// graphic name of skulls
// warning: initializer-string for array of chars is too long
const char *skullName[2] = {"M_SKULL1","M_SKULL2"};

// current menudef
menu_t*	currentMenu;                          

//
// PROTOTYPES
//
static void M_NewGame(int choice);
static void M_Episode(int choice);
static void M_ChooseSkill(int choice);
static void M_LoadGame(int choice);
static void M_SaveGame(int choice);
static void M_Options(int choice);
static void M_EndGame(int choice);
static void M_ReadThis(int choice);
static void M_ReadThis2(int choice);
static void M_QuitDOOM(int choice);

static void M_ChangeMessages(int choice);
static void M_ChangeSensitivity(int choice);
static void M_SfxVol(int choice);
static void M_MusicVol(int choice);
static void M_ChangeDetail(int choice);
static void M_SizeDisplay(int choice);
static void M_Sound(int choice);
#ifdef __PSP__
static void M_PSPControls(int choice);
static void M_PSPHud(int choice);
static void M_PSPAlwaysRun(int choice);
static void M_PSPCheats(int choice);
static void M_PSPMusicType(int choice);
static void M_PSPMediaEngine(int choice);
static boolean psp_me_trial;           // M_PSPMediaEngine
static int M_PSPMenuText(int x, int y, const char *text, const byte *tr,
                         boolean draw);
static boolean M_PSPControlsResponder(event_t *ev);
static void M_PSPWriteTextScaled(int x, int y, const char *string, int scale);
#endif

static void M_FinishReadThis(int choice);
static void M_LoadSelect(int choice);
static void M_SaveSelect(int choice);
static void M_ReadSaveStrings(void);
static void M_QuickSave(void);
static void M_QuickLoad(void);

static void M_DrawMainMenu(void);
static void M_DrawReadThis1(void);
static void M_DrawReadThis2(void);
#ifdef __PSP__
static void M_DrawPSPHelp(void);
static void M_PSPHelpPageHint(int button);
#endif
static void M_DrawNewGame(void);
static void M_DrawEpisode(void);
static void M_DrawOptions(void);
static void M_DrawSound(void);
static void M_DrawLoad(void);
static void M_DrawSave(void);

static void M_DrawSaveLoadBorder(int x,int y);
static void M_SetupNextMenu(menu_t *menudef);
static void M_DrawThermo(int x,int y,int thermWidth,int thermDot);
static void M_WriteText(int x, int y, const char *string);
static int  M_StringWidth(const char *string);
static int  M_StringHeight(const char *string);
static void M_StartMessage(const char *string, void *routine, boolean input);
static void M_ClearMenus (void);




//
// DOOM MENU
//
enum
{
    newgame = 0,
    options,
    loadgame,
    savegame,
    readthis,
    quitdoom,
    main_end
} main_e;

menuitem_t MainMenu[]=
{
    {1,"M_NGAME",M_NewGame,'n'},
    {1,"M_OPTION",M_Options,'o'},
    {1,"M_LOADG",M_LoadGame,'l'},
    {1,"M_SAVEG",M_SaveGame,'s'},
    // Another hickup with Special edition.
    {1,"M_RDTHIS",M_ReadThis,'r'},
    {1,"M_QUITG",M_QuitDOOM,'q'}
};

menu_t  MainDef =
{
    main_end,
    NULL,
    MainMenu,
    M_DrawMainMenu,
    97,64,
    0
};


//
// EPISODE SELECT
//
enum
{
    ep1,
    ep2,
    ep3,
    ep4,
    ep_end
} episodes_e;

menuitem_t EpisodeMenu[]=
{
    {1,"M_EPI1", M_Episode,'k'},
    {1,"M_EPI2", M_Episode,'t'},
    {1,"M_EPI3", M_Episode,'i'},
    {1,"M_EPI4", M_Episode,'t'}
};

menu_t  EpiDef =
{
    ep_end,		// # of menu items
    &MainDef,		// previous menu
    EpisodeMenu,	// menuitem_t ->
    M_DrawEpisode,	// drawing routine ->
    48,63,              // x,y
    ep1			// lastOn
};

//
// NEW GAME
//
enum
{
    killthings,
    toorough,
    hurtme,
    violence,
    nightmare,
    newg_end
} newgame_e;

menuitem_t NewGameMenu[]=
{
    {1,"M_JKILL",	M_ChooseSkill, 'i'},
    {1,"M_ROUGH",	M_ChooseSkill, 'h'},
    {1,"M_HURT",	M_ChooseSkill, 'h'},
    {1,"M_ULTRA",	M_ChooseSkill, 'u'},
    {1,"M_NMARE",	M_ChooseSkill, 'n'}
};

menu_t  NewDef =
{
    newg_end,		// # of menu items
    &EpiDef,		// previous menu
    NewGameMenu,	// menuitem_t ->
    M_DrawNewGame,	// drawing routine ->
    48,63,              // x,y
    hurtme		// lastOn
};



//
// OPTIONS MENU
//
enum
{
    endgame,
    messages,
    detail,
    scrnsize,
    option_empty1,
#ifdef __PSP__
    psp_alwaysrun,      // in place of the mouse sensitivity and its slider
#else
    mousesens,
    option_empty2,
#endif
    soundvol,
#ifdef __PSP__
    psp_controls,
    psp_cheats,
#endif
    opt_end
} options_e;

menuitem_t OptionsMenu[]=
{
    {1,"M_ENDGAM",	M_EndGame,'e'},
    {1,"M_MESSG",	M_ChangeMessages,'m'},
    {1,"M_DETAIL",	M_ChangeDetail,'g'},
    {2,"M_SCRNSZ",	M_SizeDisplay,'s'},
    {-1,"",0,'\0'},
#ifdef __PSP__
    {1,"",	M_PSPAlwaysRun,'r'},    // drawn in M_DrawOptions
#else
    {2,"M_MSENS",	M_ChangeSensitivity,'m'},
    {-1,"",0,'\0'},
#endif
    {1,"M_SVOL",	M_Sound,'s'}
#ifdef __PSP__
    ,{1,"",	M_PSPControls,'c'},  // drawn as text in M_DrawOptions
    {1,"",	M_PSPCheats,'h'}     // likewise
#endif
};

menu_t  OptionsDef =
{
    opt_end,
    &MainDef,
    OptionsMenu,
    M_DrawOptions,
    60,37,
    0
};

//
// Read This! MENU 1 & 2
//
enum
{
    rdthsempty1,
    read1_end
} read_e;

menuitem_t ReadMenu1[] =
{
    {1,"",M_ReadThis2,0}
};

menu_t  ReadDef1 =
{
    read1_end,
    &MainDef,
    ReadMenu1,
    M_DrawReadThis1,
    280,185,
    0
};

enum
{
    rdthsempty2,
    read2_end
} read_e2;

menuitem_t ReadMenu2[]=
{
    {1,"",M_FinishReadThis,0}
};

menu_t  ReadDef2 =
{
    read2_end,
    &ReadDef1,
    ReadMenu2,
    M_DrawReadThis2,
    330,175,
    0
};

//
// SOUND VOLUME MENU
//
enum
{
    sfx_vol,
    sfx_empty1,
    music_vol,
    sfx_empty2,
#ifdef __PSP__
    psp_musictype,
    psp_mediaengine,
#endif
    sound_end
} sound_e;

menuitem_t SoundMenu[]=
{
    {2,"M_SFXVOL",M_SfxVol,'s'},
    {-1,"",0,'\0'},
    {2,"M_MUSVOL",M_MusicVol,'m'},
    {-1,"",0,'\0'}
#ifdef __PSP__
    ,{1,"",M_PSPMusicType,'t'}      // drawn as text in M_DrawSound
    ,{1,"",M_PSPMediaEngine,'e'}    // likewise
#endif
};

menu_t  SoundDef =
{
    sound_end,
    &OptionsDef,
    SoundMenu,
    M_DrawSound,
    80,64,
    0
};

//
// LOAD GAME MENU
//
enum
{
    load1,
    load2,
    load3,
    load4,
    load5,
    load6,
    load_end
} load_e;

menuitem_t LoadMenu[]=
{
    {1,"", M_LoadSelect,'1'},
    {1,"", M_LoadSelect,'2'},
    {1,"", M_LoadSelect,'3'},
    {1,"", M_LoadSelect,'4'},
    {1,"", M_LoadSelect,'5'},
    {1,"", M_LoadSelect,'6'}
};

menu_t  LoadDef =
{
    load_end,
    &MainDef,
    LoadMenu,
    M_DrawLoad,
    80,54,
    0
};

//
// SAVE GAME MENU
//
menuitem_t SaveMenu[]=
{
    {1,"", M_SaveSelect,'1'},
    {1,"", M_SaveSelect,'2'},
    {1,"", M_SaveSelect,'3'},
    {1,"", M_SaveSelect,'4'},
    {1,"", M_SaveSelect,'5'},
    {1,"", M_SaveSelect,'6'}
};

menu_t  SaveDef =
{
    load_end,
    &MainDef,
    SaveMenu,
    M_DrawSave,
    80,54,
    0
};


//
// M_ReadSaveStrings
//  read the strings from the savegame files
//
void M_ReadSaveStrings(void)
{
    FILE   *handle;
    int     i;
    char    name[256];

    for (i = 0;i < load_end;i++)
    {
        int retval;
        M_StringCopy(name, P_SaveGameFile(i), sizeof(name));

	handle = M_fopen(name, "rb");
        if (handle == NULL)
        {
            M_StringCopy(savegamestrings[i], EMPTYSTRING, SAVESTRINGSIZE);
            LoadMenu[i].status = 0;
            continue;
        }
        retval = fread(&savegamestrings[i], 1, SAVESTRINGSIZE, handle);
	fclose(handle);
        LoadMenu[i].status = retval == SAVESTRINGSIZE;
    }
}


#ifdef __PSP__
// Slot of the game being played: set when a save is loaded or saved, cleared
// by a new game; not kept in the config, so it starts empty on every launch.
// The save and load lists open on it, and its name is shown above them.
static int psp_loaded_slot = -1;

static void M_PSPSelectLoadedSlot(menu_t *menu)
{
    if (psp_loaded_slot >= 0 && psp_loaded_slot < load_end)
    {
        menu->lastOn = psp_loaded_slot;
    }
}

// "LOADED: <name>" centred between the top of the screen (HUD messages,
// y 4-11) and the M_LOADG / M_SAVEG title (y 28).
static void M_PSPDrawLoadedName(void)
{
    char line[SAVESTRINGSIZE + 16];

    if (psp_loaded_slot < 0 || psp_loaded_slot >= load_end
     || !LoadMenu[psp_loaded_slot].status)
    {
        return;
    }

    M_snprintf(line, sizeof(line), "LOADED: %s",
               savegamestrings[psp_loaded_slot]);
    M_WriteText(SCREENWIDTH / 2 - M_StringWidth(line) / 2, 16, line);
}
#endif

//
// M_LoadGame & Cie.
//
void M_DrawLoad(void)
{
    int             i;

    V_DrawPatchDirect(72, 28,
                      W_CacheLumpName(DEH_String("M_LOADG"), PU_CACHE));

    for (i = 0;i < load_end; i++)
    {
	M_DrawSaveLoadBorder(LoadDef.x,LoadDef.y+LINEHEIGHT*i);
	M_WriteText(LoadDef.x,LoadDef.y+LINEHEIGHT*i,savegamestrings[i]);
    }
#ifdef __PSP__
    {
        const char *hint = "{S} delete";

        M_WriteText(SCREENWIDTH / 2 - M_StringWidth(hint) / 2,
                    LoadDef.y + LINEHEIGHT * load_end + 4, hint);
    }
    M_PSPDrawLoadedName();
#endif
}



//
// Draw border for the savegame description
//
void M_DrawSaveLoadBorder(int x,int y)
{
    int             i;
	
    V_DrawPatchDirect(x - 8, y + 7,
                      W_CacheLumpName(DEH_String("M_LSLEFT"), PU_CACHE));
	
    for (i = 0;i < 24;i++)
    {
	V_DrawPatchDirect(x, y + 7,
                          W_CacheLumpName(DEH_String("M_LSCNTR"), PU_CACHE));
	x += 8;
    }

    V_DrawPatchDirect(x, y + 7, 
                      W_CacheLumpName(DEH_String("M_LSRGHT"), PU_CACHE));
}



//
// User wants to load this game
//
void M_LoadSelect(int choice)
{
    char    name[256];
	
    M_StringCopy(name, P_SaveGameFile(choice), sizeof(name));

    G_LoadGame (name);
#ifdef __PSP__
    psp_loaded_slot = choice;
#endif
    M_ClearMenus ();
}

//
// Selected from DOOM menu
//
void M_LoadGame (int choice)
{
    if (netgame)
    {
	M_StartMessage(DEH_String(LOADNET),NULL,false);
	return;
    }
	
#ifdef __PSP__
    M_PSPSelectLoadedSlot(&LoadDef);
#endif
    M_SetupNextMenu(&LoadDef);
    M_ReadSaveStrings();
}


//
//  M_SaveGame & Cie.
//
void M_DrawSave(void)
{
    int             i;
	
    V_DrawPatchDirect(72, 28, W_CacheLumpName(DEH_String("M_SAVEG"), PU_CACHE));
    for (i = 0;i < load_end; i++)
    {
	M_DrawSaveLoadBorder(LoadDef.x,LoadDef.y+LINEHEIGHT*i);
	M_WriteText(LoadDef.x,LoadDef.y+LINEHEIGHT*i,savegamestrings[i]);
    }
	
#ifdef __PSP__
    {
        const char *hint = "{T} rename   {S} delete";

        M_WriteText(SCREENWIDTH / 2 - M_StringWidth(hint) / 2,
                    LoadDef.y + LINEHEIGHT * load_end + 4, hint);
    }
    M_PSPDrawLoadedName();
#endif

    if (saveStringEnter)
    {
	i = M_StringWidth(savegamestrings[saveSlot]);
	M_WriteText(LoadDef.x + i,LoadDef.y+LINEHEIGHT*saveSlot,"_");
    }
}

//
// M_Responder calls this when user is finished
//
void M_DoSave(int slot)
{
    G_SaveGame (slot,savegamestrings[slot]);
#ifdef __PSP__
    psp_loaded_slot = slot;
#endif
    M_ClearMenus ();

    // PICK QUICKSAVE SLOT YET?
    if (quickSaveSlot == -2)
	quickSaveSlot = slot;
}

//
// Generate a default save slot name when the user saves to
// an empty slot via the joypad.
//
static void SetDefaultSaveName(int slot)
{
    // map from IWAD or PWAD?
    if (W_IsIWADLump(maplumpinfo) && strcmp(savegamedir, ""))
    {
        M_snprintf(savegamestrings[itemOn], SAVESTRINGSIZE,
                   "%s", maplumpinfo->name);
    }
    else
    {
        char *wadname = M_StringDuplicate(W_WadNameForLump(maplumpinfo));
        char *ext = strrchr(wadname, '.');

        if (ext != NULL)
        {
            *ext = '\0';
        }

        M_snprintf(savegamestrings[itemOn], SAVESTRINGSIZE,
                   "%s (%s)", maplumpinfo->name,
                   wadname);
        free(wadname);
    }
    M_ForceUppercase(savegamestrings[itemOn]);
    joypadSave = false;
}

#ifdef __PSP__
//
// PSP saving (user's design): a new slot asks for a name with the system
// keyboard; a used slot asks to confirm overwriting it (the list hides
// behind the prompt); Triangle renames a used slot. The menu stays on the
// save list afterwards.
//

#include "psp_osk.h"
#include "psp_video.h"

static int psp_save_slot;
static char psp_save_prompt[128];

// Extra space (px) below one line of a message (-1: none); reset by
// M_StartMessage, so set it after.
static int psp_message_gap_line = -1;
#define PSP_MESSAGE_GAP 3

// Set by a message routine to go back to the menu instead of closing it.
static boolean psp_message_keeps_menu;

static void M_PSPSave(int slot)
{
    G_SaveGame(slot, savegamestrings[slot]);
    LoadMenu[slot].status = 1;
    // The game being played is now this slot's.
    psp_loaded_slot = slot;

    // PICK QUICKSAVE SLOT YET?
    if (quickSaveSlot == -2)
    {
        quickSaveSlot = slot;
    }

    // Saving closes the menu, as in vanilla (user's choice).
    M_ClearMenus();
}

// Yes saves (and the menu closes); No goes back to the save list.
static void M_PSPOverwriteResponse(int key)
{
    if (key == key_menu_confirm)
    {
        M_PSPSave(psp_save_slot);
    }
    else
    {
        psp_message_keeps_menu = true;
    }
}

static void M_PSPSaveSelect(int choice)
{
    char name[SAVESTRINGSIZE];

    if (LoadMenu[choice].status)
    {
        // The user's wording, on two lines; the name goes on a line of its
        // own only if the first line wouldn't fit the screen.
        psp_save_slot = choice;
        M_snprintf(psp_save_prompt, sizeof(psp_save_prompt),
                   "do you wish to overwrite %s?", savegamestrings[choice]);
        if (M_StringWidth(psp_save_prompt) <= SCREENWIDTH)
        {
            M_StringConcat(psp_save_prompt, "\nyes {X} no {O}",
                           sizeof(psp_save_prompt));
        }
        else
        {
            M_snprintf(psp_save_prompt, sizeof(psp_save_prompt),
                       "do you wish to overwrite\n%s?\nyes {X} no {O}",
                       savegamestrings[choice]);
        }
        M_StartMessage(psp_save_prompt, M_PSPOverwriteResponse, true);
        // 3 px (user's choice) between the question and the answers.
        psp_message_gap_line = strchr(strchr(psp_save_prompt, '\n') + 1,
                                      '\n') != NULL ? 1 : 0;
        return;
    }

    // Start from the map's name, as chocolate-doom's joypad saves do.
    SetDefaultSaveName(choice);
    if (PSP_OskInput("SAVE NAME", savegamestrings[choice], name,
                     sizeof(name)))
    {
        M_StringCopy(savegamestrings[choice], name, SAVESTRINGSIZE);
        M_PSPSave(choice);
    }
    else
    {
        M_StringCopy(savegamestrings[choice], EMPTYSTRING, SAVESTRINGSIZE);
    }
}

// Triangle on the save list: rename a used slot. Only the name at the start
// of the save file is rewritten; the saved game itself stays as it was.
static void M_PSPRenameSave(int slot)
{
    char name[SAVESTRINGSIZE], desc[SAVESTRINGSIZE];
    FILE *f;

    if (!LoadMenu[slot].status)
    {
        return;
    }

    S_StartSound(NULL, sfx_pistol);
    if (!PSP_OskInput("RENAME SAVE", savegamestrings[slot], name,
                      sizeof(name)))
    {
        return;
    }

    memset(desc, 0, sizeof(desc));
    M_StringCopy(desc, name, sizeof(desc));

    f = M_fopen(P_SaveGameFile(slot), "r+b");
    if (f == NULL || fwrite(desc, 1, SAVESTRINGSIZE, f) != SAVESTRINGSIZE)
    {
        printf("M_PSPRenameSave: can't rename %s\n", P_SaveGameFile(slot));
    }
    else
    {
        M_StringCopy(savegamestrings[slot], desc, SAVESTRINGSIZE);
    }
    if (f != NULL)
    {
        fclose(f);
    }
}

// Square on the save or load list: delete a used slot after a prompt
// ({X} deletes, {O} doesn't); either way the menu returns to that list.
static int psp_delete_slot;

static void M_PSPDeleteResponse(int key)
{
    int slot = psp_delete_slot;

    psp_message_keeps_menu = true;
    if (key != key_menu_confirm)
    {
        return;
    }

    if (remove(P_SaveGameFile(slot)) != 0)
    {
        printf("M_PSPDeleteSave: can't delete %s\n", P_SaveGameFile(slot));
        return;
    }
    M_StringCopy(savegamestrings[slot], EMPTYSTRING, SAVESTRINGSIZE);
    LoadMenu[slot].status = 0;
    // A deleted quick save slot has to be picked again.
    if (quickSaveSlot == slot)
    {
        quickSaveSlot = -1;
    }
    if (psp_loaded_slot == slot)
    {
        psp_loaded_slot = -1;
    }
}

static void M_PSPDeleteSave(int slot)
{
    if (!LoadMenu[slot].status)
    {
        return;
    }

    S_StartSound(NULL, sfx_pistol);
    psp_delete_slot = slot;
    M_snprintf(psp_save_prompt, sizeof(psp_save_prompt),
               "are you sure you want to delete %s?", savegamestrings[slot]);
    if (M_StringWidth(psp_save_prompt) <= SCREENWIDTH)
    {
        M_StringConcat(psp_save_prompt, "\nyes {X} no {O}",
                       sizeof(psp_save_prompt));
    }
    else
    {
        M_snprintf(psp_save_prompt, sizeof(psp_save_prompt),
                   "are you sure you want to delete\n%s?\nyes {X} no {O}",
                   savegamestrings[slot]);
    }
    M_StartMessage(psp_save_prompt, M_PSPDeleteResponse, true);
    psp_message_gap_line = strchr(strchr(psp_save_prompt, '\n') + 1,
                                  '\n') != NULL ? 1 : 0;
}
#endif

//
// User wants to save. Start string input for M_Responder
//
void M_SaveSelect(int choice)
{
    int x, y;

#ifdef __PSP__
    M_PSPSaveSelect(choice);
    return;
#endif

    // we are going to be intercepting all chars
    saveStringEnter = 1;

    // We need to turn on text input:
    x = LoadDef.x - 11;
    y = LoadDef.y + choice * LINEHEIGHT - 4;
    I_StartTextInput(x, y, x + 8 + 24 * 8 + 8, y + LINEHEIGHT - 2);

    saveSlot = choice;
    M_StringCopy(saveOldString,savegamestrings[choice], SAVESTRINGSIZE);
    if (!strcmp(savegamestrings[choice], EMPTYSTRING))
    {
        savegamestrings[choice][0] = 0;

        if (joypadSave)
        {
            SetDefaultSaveName(choice);
        }
    }
    saveCharIndex = strlen(savegamestrings[choice]);
}

//
// Selected from DOOM menu
//
void M_SaveGame (int choice)
{
    if (!usergame)
    {
	M_StartMessage(DEH_String(SAVEDEAD),NULL,false);
	return;
    }
	
    if (gamestate != GS_LEVEL)
	return;
	
#ifdef __PSP__
    M_PSPSelectLoadedSlot(&SaveDef);
#endif
    M_SetupNextMenu(&SaveDef);
    M_ReadSaveStrings();
}



//
//      M_QuickSave
//
static char tempstring[90];

void M_QuickSaveResponse(int key)
{
    if (key == key_menu_confirm)
    {
	M_DoSave(quickSaveSlot);
	S_StartSound(NULL,sfx_swtchx);
    }
}

void M_QuickSave(void)
{
    if (!usergame)
    {
	S_StartSound(NULL,sfx_oof);
	return;
    }

    if (gamestate != GS_LEVEL)
	return;
	
    if (quickSaveSlot < 0)
    {
	M_StartControlPanel();
	M_ReadSaveStrings();
	M_SetupNextMenu(&SaveDef);
	quickSaveSlot = -2;	// means to pick a slot now
	return;
    }
    DEH_snprintf(tempstring, sizeof(tempstring),
                 QSPROMPT, savegamestrings[quickSaveSlot]);
    M_StartMessage(tempstring, M_QuickSaveResponse, true);
}



//
// M_QuickLoad
//
void M_QuickLoadResponse(int key)
{
    if (key == key_menu_confirm)
    {
	M_LoadSelect(quickSaveSlot);
	S_StartSound(NULL,sfx_swtchx);
    }
}


void M_QuickLoad(void)
{
    if (netgame)
    {
	M_StartMessage(DEH_String(QLOADNET),NULL,false);
	return;
    }
	
    if (quickSaveSlot < 0)
    {
	M_StartMessage(DEH_String(QSAVESPOT),NULL,false);
	return;
    }
    DEH_snprintf(tempstring, sizeof(tempstring),
                 QLPROMPT, savegamestrings[quickSaveSlot]);
    M_StartMessage(tempstring, M_QuickLoadResponse, true);
}




//
// Read This Menus
// Had a "quick hack to fix romero bug"
//
void M_DrawReadThis1(void)
{
    inhelpscreens = true;

    V_DrawPatchDirect(0, 0, W_CacheLumpName(DEH_String("HELP2"), PU_CACHE));
#ifdef __PSP__
    if (psp_help_two_pages)
    {
        M_PSPHelpPageHint(PSP_JOYB_DPAD_RIGHT);     // on to the controls page
    }
#endif
}



//
// Read This Menus - optional second page.
//
void M_DrawReadThis2(void)
{
    inhelpscreens = true;

    // We only ever draw the second page if this is 
    // gameversion == exe_doom_1_9 and gamemode == registered

    V_DrawPatchDirect(0, 0, W_CacheLumpName(DEH_String("HELP1"), PU_CACHE));
}

void M_DrawReadThisCommercial(void)
{
    inhelpscreens = true;

    V_DrawPatchDirect(0, 0, W_CacheLumpName(DEH_String("HELP"), PU_CACHE));
}


//
// Change Sfx & Music volumes
//
void M_DrawSound(void)
{
#ifdef __PSP__
    if (psp_sound_patch != NULL)
    {
        V_DrawPatchDirect(160 - SHORT(psp_sound_patch->width) / 2, 38,
                          psp_sound_patch);
    }
    else
#endif
    V_DrawPatchDirect (60, 38, W_CacheLumpName(DEH_String("M_SVOL"), PU_CACHE));

    M_DrawThermo(SoundDef.x,SoundDef.y+LINEHEIGHT*(sfx_vol+1),
		 16,sfxVolume);

    M_DrawThermo(SoundDef.x,SoundDef.y+LINEHEIGHT*(music_vol+1),
		 16,musicVolume);

#ifdef __PSP__
    // As "Always Run" in M_DrawOptions, then what plays it.
    {
        const char *text = "MUSIC:";
        int type = psp_music_type == PSP_MUSIC_ADLIB
                || psp_music_type == PSP_MUSIC_ULTRASOUND ? psp_music_type
                                                          : PSP_MUSIC_MP3;
        int x = SoundDef.x;
        int y = SoundDef.y + LINEHEIGHT * psp_musictype
              + PSP_CONTROLS_ENTRY_DROP;

        if (psp_music_patch != NULL)
        {
            // (Doom's picture has 2 empty columns at its end.)
            y -= PSP_FREEDOOM_CONTROLS_RAISE;
            V_DrawPatchDirect(x, y, psp_music_patch);
            x += SHORT(psp_music_patch->width)
               + (gamevariant == freedoom ? 6 : 4);
        }
        else
        {
            M_PSPWriteTextScaled(x, y + 1, text, 2);
            x += M_StringWidth(text) * 2 + 8;
        }
        if (psp_music_type_patch[type] != NULL)
        {
            // Doom's are 12 px tall: on the baseline of the 15 px "Music:".
            V_DrawPatchDirect(x, y + (gamevariant == freedoom ? 0 : 3),
                              psp_music_type_patch[type]);
        }
        else
        {
            M_PSPWriteTextScaled(x, y + 1,
                                 type == PSP_MUSIC_ADLIB ? "ADLIB" :
                                 type == PSP_MUSIC_ULTRASOUND ? "GRAVIS"
                                                              : "MP3", 2);
        }
    }

    // Where the AdLib and Ultrasound music is rendered (not on the
    // PSP-1000, M_Init): as Music above,
    // then the WAD's On/Off (as Always Run) or the Trial picture. Without
    // the pictures, text at 4/3: 2x doesn't fit the screen.
    if (SoundDef.numitems > psp_mediaengine)
    {
        int on = PSPMe_Active(), y_row = SoundDef.y
                                       + LINEHEIGHT * psp_mediaengine;

        if (psp_me_patch != NULL
         && (psp_me_trial_patch != NULL || !psp_me_trial))
        {
            int x = SoundDef.x;
            int y = y_row + PSP_CONTROLS_ENTRY_DROP
                  - PSP_FREEDOOM_CONTROLS_RAISE;

            V_DrawPatchDirect(x, y, psp_me_patch);
            x += SHORT(psp_me_patch->width)
               + (gamevariant == freedoom ? 6 : 4);
            if (on && psp_me_trial)
            {
                V_DrawPatchDirect(x, y, psp_me_trial_patch);
            }
            else
            {
                // Freedoom's M_MSGON/OFF have a left offset of 20.
                V_DrawPatchDirect(x + (gamevariant == freedoom ? 20 : 0),
                                  y_row, W_CacheLumpName(DEH_String(
                                      msgNames[on ? 1 : 0]), PU_CACHE));
            }
        }
        else
        {
            char text[32];

            M_snprintf(text, sizeof(text), "MEDIA ENGINE: %s",
                       !on ? "OFF" : psp_me_trial ? "TRIAL" : "ON");
            M_PSPMenuText(SoundDef.x, y_row + 3, text, NULL, true);
        }
    }
#endif
}

void M_Sound(int choice)
{
    M_SetupNextMenu(&SoundDef);
}

void M_SfxVol(int choice)
{
    switch(choice)
    {
      case 0:
	if (sfxVolume)
	    sfxVolume--;
	break;
      case 1:
	if (sfxVolume < 15)
	    sfxVolume++;
	break;
    }
	
    S_SetSfxVolume(sfxVolume * 8);
}

void M_MusicVol(int choice)
{
    switch(choice)
    {
      case 0:
	if (musicVolume)
	    musicVolume--;
	break;
      case 1:
	if (musicVolume < 15)
	    musicVolume++;
	break;
    }
	
    S_SetMusicVolume(musicVolume * 8);
}




//
// M_DrawMainMenu
//
void M_DrawMainMenu(void)
{
    V_DrawPatchDirect(94, 2,
                      W_CacheLumpName(DEH_String("M_DOOM"), PU_CACHE));
}




//
// M_NewGame
//
void M_DrawNewGame(void)
{
    V_DrawPatchDirect(96, 14, W_CacheLumpName(DEH_String("M_NEWG"), PU_CACHE));
    V_DrawPatchDirect(54, 38, W_CacheLumpName(DEH_String("M_SKILL"), PU_CACHE));
}

void M_NewGame(int choice)
{
    if (netgame && !demoplayback)
    {
	M_StartMessage(DEH_String(NEWGAME),NULL,false);
	return;
    }
	
    // Chex Quest disabled the episode select screen, as did Doom II.

    if (gamemode == commercial || gameversion == exe_chex)
	M_SetupNextMenu(&NewDef);
    else
	M_SetupNextMenu(&EpiDef);
}


//
//      M_Episode
//
int     epi;

void M_DrawEpisode(void)
{
    V_DrawPatchDirect(54, 38, W_CacheLumpName(DEH_String("M_EPISOD"), PU_CACHE));
}

void M_VerifyNightmare(int key)
{
    if (key != key_menu_confirm)
	return;
		
    G_DeferedInitNew(nightmare,epi+1,1);
#ifdef __PSP__
    psp_loaded_slot = -1;   // a new game isn't any save's
#endif
    M_ClearMenus ();
}

void M_ChooseSkill(int choice)
{
    if (choice == nightmare)
    {
	M_StartMessage(DEH_String(NIGHTMARE),M_VerifyNightmare,true);
	return;
    }
	
    G_DeferedInitNew(choice,epi+1,1);
#ifdef __PSP__
    psp_loaded_slot = -1;   // a new game isn't any save's
#endif
    M_ClearMenus ();
}

void M_Episode(int choice)
{
    if ( (gamemode == shareware)
	 && choice)
    {
	M_StartMessage(DEH_String(SWSTRING),NULL,false);
	M_SetupNextMenu(&ReadDef1);
	return;
    }

    epi = choice;
    M_SetupNextMenu(&NewDef);
}



//
// M_Options
//
static const char *detailNames[2] = {"M_GDHIGH","M_GDLOW"};
static const char *msgNames[2] = {"M_MSGOFF","M_MSGON"};

void M_DrawOptions(void)
{
    V_DrawPatchDirect(108, 15, W_CacheLumpName(DEH_String("M_OPTTTL"),
                                               PU_CACHE));
	
    V_DrawPatchDirect(OptionsDef.x + 175, OptionsDef.y + LINEHEIGHT * detail,
		      W_CacheLumpName(DEH_String(detailNames[detailLevel]),
			              PU_CACHE));

    V_DrawPatchDirect(OptionsDef.x + 120, OptionsDef.y + LINEHEIGHT * messages,
                      W_CacheLumpName(DEH_String(msgNames[showMessages]),
                                      PU_CACHE));

#ifdef __PSP__
    // "Always Run:" the same way as "Controls" below, then On or Off.
    {
        const char *text = "ALWAYS RUN:";
        int y = OptionsDef.y + LINEHEIGHT * (psp_alwaysrun
                                             - (psp_no_screensize ? 1 : 0));
        int x = OptionsDef.x;

        if (psp_alwaysrun_patch != NULL)
        {
            V_DrawPatchDirect(x, y + PSP_CONTROLS_ENTRY_DROP
                                   - PSP_RUN_RAISE,
                              psp_alwaysrun_patch);
            x += SHORT(psp_alwaysrun_patch->width) + 6;    // no colon
            x += PSP_FREEDOOM_ONOFF_NUDGE;
        }
        else
        {
            M_PSPWriteTextScaled(x, y + 1 + PSP_CONTROLS_ENTRY_DROP, text, 2);
            x += M_StringWidth(text) * 2;
        }
        V_DrawPatchDirect(x + 2, y, W_CacheLumpName(DEH_String(
                              msgNames[psp_always_run ? 1 : 0]), PU_CACHE));
    }

    // "Controls" has no graphic in the IWAD: the user's picture (as tall as
    // the others plus a pixel, lowered like the text was), else the HUD
    // font at 2x.
    {
        int y = OptionsDef.y + LINEHEIGHT * (psp_controls
                                             - (psp_no_screensize ? 1 : 0));

        if (psp_controls_patch != NULL)
        {
            V_DrawPatchDirect(OptionsDef.x, y + PSP_CONTROLS_ENTRY_DROP
                                              - PSP_FREEDOOM_CONTROLS_RAISE,
                              psp_controls_patch);
        }
        else
        {
            M_PSPWriteTextScaled(OptionsDef.x,
                                 y + 1 + PSP_CONTROLS_ENTRY_DROP,
                                 "CONTROLS", 2);
        }
    }

    {
        int y = OptionsDef.y + LINEHEIGHT * (psp_cheats
                                             - (psp_no_screensize ? 1 : 0))
              + PSP_CONTROLS_ENTRY_DROP;

        if (psp_cheats_patch != NULL)
        {
            V_DrawPatchDirect(OptionsDef.x, y - PSP_FREEDOOM_CONTROLS_RAISE,
                              psp_cheats_patch);
        }
        else
        {
            M_PSPWriteTextScaled(OptionsDef.x, y + 1, "CHEATS", 2);
        }
    }

    // (M_Init clears the entry's own picture for this one.)
    if (psp_sound_patch != NULL)
    {
        V_DrawPatchDirect(OptionsDef.x,
                          OptionsDef.y + LINEHEIGHT * (soundvol
                              - (psp_no_screensize ? 1 : 0)),
                          psp_sound_patch);
    }
#endif

#ifdef __PSP__
    if (psp_no_screensize)
    {
        static const char *const names[PSP_NUM_HUDS] =
        {
            "CLASSIC", "MINIMAL 1", "MINIMAL 2", "OFF",
        };
        const char *text = "HUD:";
        int x = OptionsDef.x;
        int y = OptionsDef.y + LINEHEIGHT * scrnsize
              + PSP_CONTROLS_ENTRY_DROP;

        if (psp_hud_patch != NULL)
        {
            // (Doom's picture has 2 empty columns at its end.)
            y -= PSP_FREEDOOM_CONTROLS_RAISE;
            V_DrawPatchDirect(x, y, psp_hud_patch);
            x += SHORT(psp_hud_patch->width)
               + (gamevariant == freedoom ? 6 : 4);
        }
        else
        {
            M_PSPWriteTextScaled(x, y + 1, text, 2);
            x += M_StringWidth(text) * 2 + 8;
        }
        if (psp_hud_choice_patch[psp_hud] != NULL)
        {
            V_DrawPatchDirect(x, y, psp_hud_choice_patch[psp_hud]);
        }
        else
        {
            M_PSPWriteTextScaled(x, y + 1, names[psp_hud], 2);
        }
	return;
    }
#else
    M_DrawThermo(OptionsDef.x, OptionsDef.y + LINEHEIGHT * (mousesens + 1),
		 10, mouseSensitivity);
#endif

    M_DrawThermo(OptionsDef.x,OptionsDef.y+LINEHEIGHT*(scrnsize+1),
		 9,screenSize);
}

#ifdef __PSP__
//
// Larger text for PSP menu entries: the IWAD has no big font (menu items
// are pictures of whole words), so the HUD font is drawn scaled up, each
// pixel as a scale x scale block (whole pixels, nothing blurred).
//

// tr: a colour translation for the patch's pixels, or NULL.
static void M_PSPDrawPatchScaled(int x, int y, patch_t *patch, int scale,
                                 const byte *tr)
{
    int col, w = SHORT(patch->width);

    x -= SHORT(patch->leftoffset) * scale;
    y -= SHORT(patch->topoffset) * scale;

    for (col = 0; col < w; ++col)
    {
        column_t *column =
            (column_t *) ((byte *) patch + LONG(patch->columnofs[col]));

        while (column->topdelta != 0xff)
        {
            byte *source = (byte *) column + 3;
            int i, bx, by;

            for (i = 0; i < column->length; ++i)
            {
                int px = x + col * scale;
                int py = y + (column->topdelta + i) * scale;

                for (by = py; by < py + scale; ++by)
                {
                    if (by < 0 || by >= SCREENHEIGHT)
                    {
                        continue;
                    }
                    for (bx = px; bx < px + scale; ++bx)
                    {
                        if (bx >= 0 && bx < SCREENWIDTH)
                        {
                            I_VideoBuffer[by * SCREENWIDTH + bx] =
                                tr != NULL ? tr[source[i]] : source[i];
                        }
                    }
                }
            }

            column = (column_t *) ((byte *) column + column->length + 4);
        }
    }
}

static void M_PSPWriteTextScaled(int x, int y, const char *string, int scale)
{
    const char *ch;
    int cx = x;

    for (ch = string; *ch != '\0'; ++ch)
    {
        int c = toupper(*ch) - HU_FONTSTART;

        if (c < 0 || c >= HU_FONTSIZE)
        {
            cx += 4 * scale;    // same space width as M_WriteText
            continue;
        }

        M_PSPDrawPatchScaled(cx, y, hu_font[c], scale, NULL);
        cx += SHORT(hu_font[c]->width) * scale;
    }
}

// An 11x6 triangle pointing up or down, centred on cx, in the HUD font's red.
static void M_PSPDrawArrow(int cx, int y, boolean up)
{
    int row, x;

    for (row = 0; row < 6; ++row)
    {
        int half = up ? row : 5 - row;

        for (x = cx - half; x <= cx + half; ++x)
        {
            I_VideoBuffer[(y + row) * SCREENWIDTH + x] = 176;
        }
    }
}

// Button glyphs for menu text ("{X}" Cross, "{O}" Circle, "{T}" Triangle,
// "{S}" Square; see M_WriteText): Remapper's and the game picker's dark round
// badge with the symbol in its colour, built once from the palette colours
// nearest to theirs. The badge edge is hard (the
// 2D layer can't blend with what's under it); the cross is anti-aliased
// against the badge.
#define PSP_GLYPH_SIZE      11      // badge diameter; text is 7 px tall
#define PSP_GLYPH_ADVANCE   PSP_GLYPH_SIZE

static int M_PSPNearestColor(const byte *pal, int r, int g, int b)
{
    int i, best = 0, best_d = 0x7fffffff;

    for (i = 0; i < 256; ++i)
    {
        int dr = pal[i * 3] - r, dg = pal[i * 3 + 1] - g, db = pal[i * 3 + 2] - b;
        int d = dr * dr + dg * dg + db * db;

        // Skip the native widescreen's transparent index.
        if (i != 251 && d < best_d)
        {
            best = i;
            best_d = d;
        }
    }
    return best;
}

static float M_PSPSegmentDist(float px, float py, float ax, float ay,
                              float bx, float by)
{
    float dx = bx - ax, dy = by - ay;
    float t = ((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy);

    if (t < 0) t = 0;
    if (t > 1) t = 1;
    dx = px - (ax + t * dx);
    dy = py - (ay + t * dy);
    return sqrtf(dx * dx + dy * dy);
}

// Button glyph kinds: 0-3 in "{X}" "{O}" "{T}" "{S}" order, then (help page
// only, no text token) the D-pad with its up, down, left or right arm lit,
// and the analog stick.
#define PSP_GLYPH_KINDS     13
#define PSP_GLYPH_DPAD      4       // + 0 up, 1 down, 2 left, 3 right
#define PSP_GLYPH_STICK     8
#define PSP_GLYPH_STICKDIR  9       // + 0 up, 1 down, 2 left, 3 right

// How much of pixel i, j the rectangle x0-x1, y0-y1 covers.
static float M_PSPRectCover(int i, int j, float x0, float y0,
                            float x1, float y1)
{
    float w = fminf(i + 1, x1) - fmaxf(i, x0);
    float h = fminf(j + 1, y1) - fmaxf(j, y0);

    return w > 0 && h > 0 ? w * h : 0;
}

static void M_PSPBlend(float *rgb, int r, int g, int b, float a)
{
    if (a < 0) a = 0;
    if (a > 1) a = 1;
    rgb[0] += (r - rgb[0]) * a;
    rgb[1] += (g - rgb[1]) * a;
    rgb[2] += (b - rgb[2]) * a;
}

static int M_PSPGlyphKind(char c)
{
    switch (c)
    {
        case 'X': return 0;     // Cross
        case 'O': return 1;     // Circle
        case 'T': return 2;     // Triangle
        case 'S': return 3;     // Square
        default:  return -1;
    }
}

// Whether s starts with a glyph token ("{X}" etc.).
static boolean M_PSPIsGlyph(const char *s)
{
    return s[0] == '{' && M_PSPGlyphKind(s[1]) >= 0 && s[2] == '}';
}

// Distance from p to the symbol's centre line (cx, cy: badge centre).
static float M_PSPSymbolDist(int kind, float px, float py, float c)
{
    float d, e;

    switch (kind)
    {
        case 0:     // two diagonal arms
            d = M_PSPSegmentDist(px, py, c - 2.6f, c - 2.6f, c + 2.6f, c + 2.6f);
            e = M_PSPSegmentDist(px, py, c - 2.6f, c + 2.6f, c + 2.6f, c - 2.6f);
            return d < e ? d : e;

        case 1:     // ring
            d = sqrtf((px - c) * (px - c) + (py - c) * (py - c)) - 2.7f;
            return d < 0 ? -d : d;

        case 2:     // hollow equilateral triangle, corners 3.7 from centre
        {
            float r = 3.7f, ax = c, ay = c - r;
            float bx = c - 0.866f * r, by = c + 0.5f * r;
            float qx = c + 0.866f * r, qy = c + 0.5f * r;

            d = M_PSPSegmentDist(px, py, ax, ay, bx, by);
            e = M_PSPSegmentDist(px, py, bx, by, qx, qy);
            if (e < d) d = e;
            e = M_PSPSegmentDist(px, py, qx, qy, ax, ay);
            return e < d ? e : d;
        }

        default:    // square outline, half-size 2.5
            d = fabsf(px - c);
            e = fabsf(py - c);
            d = (d > e ? d : e) - 2.5f;
            return d < 0 ? -d : d;
    }
}

// A button glyph (kind: M_PSPGlyphKind) at x, y, where the text line starts
// (its top row); the badge is centred on the text's middle row.
static void M_PSPDrawGlyph(int kind, int x, int y)
{
    // Remapper's symbol colours: Cross, Circle, Triangle, Square.
    static const int colors[4][3] =
    {
        { 0x8c, 0xb8, 0xff }, { 0xff, 0x70, 0x70 },
        { 0x55, 0xe0, 0xb0 }, { 0xf5, 0x92, 0xe0 },
    };
    // D-pad arms and the stick, as the game picker's D-pad glyph.
    static const int lit[3] = { 0xec, 0xee, 0xf2 };
    static const int dim[3] = { 0x6a, 0x70, 0x7c };
    // -1: outside the badge.
    static short glyphs[PSP_GLYPH_KINDS][PSP_GLYPH_SIZE][PSP_GLYPH_SIZE];
    static boolean built = false;
    int i, j, k;

    if (!built)
    {
        const byte *pal = W_CacheLumpName(DEH_String("PLAYPAL"), PU_CACHE);
        float c = PSP_GLYPH_SIZE / 2.0f, r = PSP_GLYPH_SIZE / 2.0f;
        float th = 0.8f;                // stroke half-width

        for (k = 0; k < PSP_GLYPH_KINDS; ++k)
        {
            for (j = 0; j < PSP_GLYPH_SIZE; ++j)
            {
                for (i = 0; i < PSP_GLYPH_SIZE; ++i)
                {
                    float px = i + 0.5f, py = j + 0.5f;
                    float rgb[3] = { 0x3a, 0x40, 0x4c };    // the badge

                    if ((px - c) * (px - c) + (py - c) * (py - c) > r * r)
                    {
                        glyphs[k][j][i] = -1;
                        continue;
                    }

                    if (k < PSP_GLYPH_DPAD)
                    {
                        M_PSPBlend(rgb, colors[k][0], colors[k][1],
                                   colors[k][2],
                                   th + 0.5f - M_PSPSymbolDist(k, px, py, c));
                    }
                    else if (k < PSP_GLYPH_STICK)
                    {
                        // Arms h either side of the centre line, reaching
                        // l from the centre; one of them lit.
                        float h = 1.55f, l = 3.96f, a;
                        static const float arm[4][4] =
                        {
                            { -1, -2, 1, -1 }, { -1, 1, 1, 2 },
                            { -2, -1, -1, 1 }, { 1, -1, 2, 1 },
                        };
                        const float *e = arm[k - PSP_GLYPH_DPAD];
                        float v[4];
                        int n;

                        a = M_PSPRectCover(i, j, c - h, c - l, c + h, c + l)
                          + M_PSPRectCover(i, j, c - l, c - h, c + l, c + h)
                          - M_PSPRectCover(i, j, c - h, c - h, c + h, c + h);
                        M_PSPBlend(rgb, dim[0], dim[1], dim[2], a);

                        // -2/2: the arm's end, -1/1: the centre square's
                        // edge.
                        for (n = 0; n < 4; ++n)
                        {
                            v[n] = c + (e[n] == -2 ? -l : e[n] == 2 ? l
                                                     : e[n] * h);
                        }
                        M_PSPBlend(rgb, lit[0], lit[1], lit[2],
                                   M_PSPRectCover(i, j, v[0], v[1],
                                                  v[2], v[3]));
                    }
                    else if (k >= PSP_GLYPH_STICKDIR)
                    {
                        // The stick tilted: a lit disc against the side of
                        // a dim one.
                        static const float tilt[4][2] =
                        {
                            { 0, -1 }, { 0, 1 }, { -1, 0 }, { 1, 0 },
                        };
                        const float *t = tilt[k - PSP_GLYPH_STICKDIR];
                        float dx = px - c, dy = py - c;

                        M_PSPBlend(rgb, dim[0], dim[1], dim[2],
                                   4.5f - sqrtf(dx * dx + dy * dy));
                        dx -= t[0] * 2.0f;
                        dy -= t[1] * 2.0f;
                        M_PSPBlend(rgb, lit[0], lit[1], lit[2],
                                   2.9f - sqrtf(dx * dx + dy * dy));
                    }
                    else
                    {
                        // The stick: a filled disc.
                        float d = sqrtf((px - c) * (px - c)
                                      + (py - c) * (py - c));

                        M_PSPBlend(rgb, lit[0], lit[1], lit[2], 3.5f - d);
                    }

                    glyphs[k][j][i] = M_PSPNearestColor(pal,
                        (int) rgb[0], (int) rgb[1], (int) rgb[2]);
                }
            }
        }
        built = true;
    }

    y += 3 - PSP_GLYPH_SIZE / 2;
    for (j = 0; j < PSP_GLYPH_SIZE; ++j)
    {
        for (i = 0; i < PSP_GLYPH_SIZE; ++i)
        {
            if (glyphs[kind][j][i] >= 0 && x + i >= 0 && x + i < SCREENWIDTH
             && y + j >= 0 && y + j < SCREENHEIGHT)
            {
                I_VideoBuffer[(y + j) * SCREENWIDTH + x + i] =
                    glyphs[kind][j][i];
            }
        }
    }
}
#endif

#ifdef __PSP__
//
// The Controls and Cheats pages' text: the HUD font a third larger (user,
// 2026-12-21: hard to read at its own size; half as large again doesn't fit).
// Each pixel is the average of the font's pixels it covers, so the strokes
// stay even.
//

#define PSP_MENUFONT_NUM    4
#define PSP_MENUFONT_DEN    3
#define PSP_MENUFONT_W      20
#define PSP_MENUFONT_H      16

// PSP_TRANSPARENT_INDEX where there is nothing.
static byte psp_menufont[HU_FONTSIZE][PSP_MENUFONT_H][PSP_MENUFONT_W];

// The length two pixels share: one of the enlarged glyph (at) and one of the
// font (from), in units of which a font pixel has NUM and the other DEN.
static int M_PSPMenuFontOverlap(int at, int from)
{
    int a0 = at * PSP_MENUFONT_DEN, a1 = a0 + PSP_MENUFONT_DEN;
    int b0 = from * PSP_MENUFONT_NUM, b1 = b0 + PSP_MENUFONT_NUM;
    int lo = a0 > b0 ? a0 : b0, hi = a1 < b1 ? a1 : b1;

    return hi > lo ? hi - lo : 0;
}

static void M_PSPBuildMenuFont(void)
{
    // Red, green, blue and the area covered, per pixel.
    static int sum[PSP_MENUFONT_H][PSP_MENUFONT_W][4];
    const byte *pal = W_CacheLumpName(DEH_String("PLAYPAL"), PU_STATIC);
    int full = PSP_MENUFONT_DEN * PSP_MENUFONT_DEN;
    int c, col, i, x, y;

    for (c = 0; c < HU_FONTSIZE; ++c)
    {
        const patch_t *patch = hu_font[c];

        memset(sum, 0, sizeof(sum));
        for (col = 0; col < SHORT(patch->width); ++col)
        {
            const column_t *column = (const column_t *)
                ((const byte *) patch + LONG(patch->columnofs[col]));
            int fx = col - SHORT(patch->leftoffset);

            for (; column->topdelta != 0xff;
                 column = (const column_t *)
                     ((const byte *) column + column->length + 4))
            {
                for (i = 0; i < column->length; ++i)
                {
                    const byte *rgb = pal + ((const byte *) column)[3 + i] * 3;
                    int fy = column->topdelta + i - SHORT(patch->topoffset);

                    // A font pixel reaches into at most three of ours.
                    for (y = fy; y <= fy * 4 / 3 + 2; ++y)
                    {
                        for (x = fx; x <= fx * 4 / 3 + 2; ++x)
                        {
                            int area;

                            if (x < 0 || x >= PSP_MENUFONT_W
                             || y < 0 || y >= PSP_MENUFONT_H)
                            {
                                continue;
                            }
                            area = M_PSPMenuFontOverlap(x, fx)
                                 * M_PSPMenuFontOverlap(y, fy);
                            sum[y][x][0] += rgb[0] * area;
                            sum[y][x][1] += rgb[1] * area;
                            sum[y][x][2] += rgb[2] * area;
                            sum[y][x][3] += area;
                        }
                    }
                }
            }
        }
        for (y = 0; y < PSP_MENUFONT_H; ++y)
        {
            for (x = 0; x < PSP_MENUFONT_W; ++x)
            {
                const int *p = sum[y][x];

                psp_menufont[c][y][x] = p[3] * 2 < full
                    ? PSP_TRANSPARENT_INDEX
                    : M_PSPNearestColor(pal, p[0] / p[3], p[1] / p[3],
                                        p[2] / p[3]);
            }
        }
    }
    W_ReleaseLumpName(DEH_String("PLAYPAL"));
}

// Writes text ({X} and so on are button glyphs, at their usual size) if draw
// is set; returns its width. tr: a colour translation, or NULL.
static int M_PSPMenuText(int x, int y, const char *text, const byte *tr,
                         boolean draw)
{
    static boolean built = false;
    int at = 0;             // in 1/DEN pixels
    const char *ch;

    if (!built)
    {
        M_PSPBuildMenuFont();
        built = true;
    }

    for (ch = text; *ch != '\0'; ++ch)
    {
        int left = x + (at + PSP_MENUFONT_DEN / 2) / PSP_MENUFONT_DEN;
        int c, i, j;

        if (M_PSPIsGlyph(ch))
        {
            if (draw)
            {
                M_PSPDrawGlyph(M_PSPGlyphKind(ch[1]), left, y + 1);
            }
            at += PSP_GLYPH_ADVANCE * PSP_MENUFONT_DEN;
            ch += 2;
            continue;
        }
        c = toupper(*ch) - HU_FONTSTART;
        if (c < 0 || c >= HU_FONTSIZE)
        {
            at += 4 * PSP_MENUFONT_NUM;     // M_WriteText's space
            continue;
        }
        for (j = 0; draw && j < PSP_MENUFONT_H; ++j)
        {
            for (i = 0; i < PSP_MENUFONT_W; ++i)
            {
                int pixel = psp_menufont[c][j][i];

                if (pixel != PSP_TRANSPARENT_INDEX
                 && left + i >= 0 && left + i < SCREENWIDTH
                 && y + j >= 0 && y + j < SCREENHEIGHT)
                {
                    I_VideoBuffer[(y + j) * SCREENWIDTH + left + i] =
                        tr != NULL ? tr[pixel] : pixel;
                }
            }
        }
        at += SHORT(hu_font[c]->width) * PSP_MENUFONT_NUM;
    }
    return (at + PSP_MENUFONT_DEN - 1) / PSP_MENUFONT_DEN;
}

static int M_PSPMenuTextWidth(const char *text)
{
    return M_PSPMenuText(0, 0, text, NULL, false);
}

// In a row of a list: y is where text of the font's own size would start.
static void M_PSPRowText(int x, int y, const char *text)
{
    M_PSPMenuText(x, y - 1, text, NULL, true);
}

// The line below a list.
static void M_PSPListHint(const char *text)
{
    M_PSPMenuText(160 - M_PSPMenuTextWidth(text) / 2, 156, text, NULL, true);
}

//
// Options > Controls: rebind the PSP buttons. Bindings are
// SDL_GameControllerButton numbers (see m_controls.c). Menu navigation
// itself is fixed (Cross confirms, Circle goes back, Start opens/closes),
// so a bad binding can't lock the player out.
//

typedef struct
{
    const char *label;
    int *binding;
    int automap;    // an automap control: may share a button with the rest
                    // (PSP_CONTROL_ANYWHERE: shares none)
} psp_control_t;

// A control that acts everywhere (game, automap, menus): its button is taken
// from every other control.
#define PSP_CONTROL_ANYWHERE 2

static psp_control_t psp_control_list[] =
{
    // Movement first, in pairs (PSP_MOVE_CONTROLS; Read This! relies on it).
    { "MOVE FORWARD",   &joybforward },
    { "MOVE BACK",      &joybbackward },
    { "TURN LEFT",      &joybturnleft },
    { "TURN RIGHT",     &joybturnright },
    { "STRAFE LEFT",    &joybstrafeleft },
    { "STRAFE RIGHT",   &joybstraferight },
    { "FIRE",           &joybfire },
    { "USE",            &joybuse },
    { "NEXT WEAPON",    &joybnextweapon },
    { "PREV WEAPON",    &joybprevweapon },
    { "RUN (HOLD)",     &joybspeed },
    { "STRAFE (HOLD)",  &joybstrafe },
    { "AUTOMAP",        &joybautomap },
    { "QUICK SAVE",     &joybquicksave },
    { "QUICK LOAD",     &joybquickload },
    { "GAMMA UP",       &joybgammaup },
    { "GAMMA DOWN",     &joybgammadown },
    { "SCREENSHOT",     &joybscreenshot,   PSP_CONTROL_ANYWHERE },
    { "MAP ZOOM IN",    &joybmapzoomin,    1 },
    { "MAP ZOOM OUT",   &joybmapzoomout,   1 },
    { "MAP MARK",       &joybmapmark,      1 },
    { "MAP CLEAR MARKS", &joybmapclearmark, 1 },
    { "MAP FOLLOW",     &joybmapfollow,    1 },
    { "MAP FULL/ZOOM",  &joybmapmaxzoom,   1 },
};

#define NUM_PSP_CONTROLS ((int) arrlen(psp_control_list))
#define PSP_MOVE_CONTROLS 6

// Start opens the menu and cancels a rebind; it can't be assigned.
#define PSP_BUTTON_START 6

static void M_PSPControlsSelect(int choice);
static void M_DrawPSPControls(void);

#define PSP_CONTROLS_TOP     40     // y of the first visible row
#define PSP_CONTROLS_TITLE_Y 21     // centre row of the page title
#define PSP_CONTROLS_X       28     // the labels
#define PSP_CONTROLS_VALUE_X (PSP_CONTROLS_X + 184)     // buttons, sliders
#define PSP_LIST_SKULL_NUDGE 8      // the skull, nearer to them than usual

static void M_PSPDeadZone(int choice);
static void M_PSPPrecisionZone(int choice);
static void M_PSPPrecisionSpeed(int choice);
static void M_PSPTurnSpeed(int choice);
static void M_PSPEdgeSpeed(int choice);
static void M_PSPEdgeRamp(int choice);
static void M_PSPButtonStartSpeed(int choice);
static void M_PSPButtonStartTime(int choice);
static void M_PSPButtonRamp(int choice);
static void M_PSPButtonRunSpeed(int choice);
static void M_PSPButtonWalkSpeed(int choice);

// Slider ranges: stick dead zone 0-40% in steps of 1.
#define PSP_DEAD_ZONE_MAX   40
// Two-stage turn curve: precision zone 0-90% of the travel, precision speed
// 1-50% of the top turn speed.
#define PSP_ZONE_MAX        90
#define PSP_SPEED_MIN       1
#define PSP_SPEED_MAX       50
// Turn speed 30-360 degrees per second in steps of 10; edge speed 0 (off)
// to 720 in steps of 20; edge ramp 0-1 s in steps of 0.05 s.
#define PSP_TURN_SPEED_MIN  30
#define PSP_TURN_SPEED_MAX  360
#define PSP_EDGE_SPEED_MAX  720
#define PSP_EDGE_RAMP_MAX   100
// Button turn speeds 8-369 degrees per second, in angleturn units, in steps
// that vanilla's speeds are multiples of; start time 0-18 tics (0.51 s);
// ramp 0-1 s in steps of 0.02 s.
#define PSP_BUTTON_SPEED_MIN  40
#define PSP_BUTTON_SPEED_MAX  1920
#define PSP_BUTTON_SPEED_STEP 40
#define PSP_BUTTON_TIME_MAX   18
#define PSP_BUTTON_RAMP_MAX   100

// The rows: the dead zone, one per control, then the turn
// settings under two headings, and "Reset to defaults".
enum
{
    PSP_ROW_DEAD_ZONE,
    PSP_ROW_CONTROLS,               // + psp_control_list index
    PSP_ROW_STICK_HEADING = PSP_ROW_CONTROLS + NUM_PSP_CONTROLS,
    PSP_ROW_TURN_SPEED,
    PSP_ROW_EDGE_SPEED,
    PSP_ROW_EDGE_RAMP,
    PSP_ROW_PRECISION_ZONE,
    PSP_ROW_PRECISION_SPEED,
    PSP_ROW_BUTTON_HEADING,
    PSP_ROW_BUTTON_START_SPEED,
    PSP_ROW_BUTTON_START_TIME,
    PSP_ROW_BUTTON_RAMP,
    PSP_ROW_BUTTON_RUN_SPEED,
    PSP_ROW_BUTTON_WALK_SPEED,
    PSP_ROW_RESET_GAP,              // empty, so it isn't under the heading
    PSP_ROW_RESET,
};

// Status -1: the cursor skips the row.
static menuitem_t PSPControlsMenu[] =
{
    {2, "", M_PSPDeadZone, 0},              // PSP_ROW_DEAD_ZONE
    // PSP_ROW_CONTROLS:
    {1, "", M_PSPControlsSelect, 0},
    {1, "", M_PSPControlsSelect, 0},
    {1, "", M_PSPControlsSelect, 0},
    {1, "", M_PSPControlsSelect, 0},
    {1, "", M_PSPControlsSelect, 0},
    {1, "", M_PSPControlsSelect, 0},
    {1, "", M_PSPControlsSelect, 0},
    {1, "", M_PSPControlsSelect, 0},
    {1, "", M_PSPControlsSelect, 0},
    {1, "", M_PSPControlsSelect, 0},
    {1, "", M_PSPControlsSelect, 0},
    {1, "", M_PSPControlsSelect, 0},
    {1, "", M_PSPControlsSelect, 0},
    {1, "", M_PSPControlsSelect, 0},
    {1, "", M_PSPControlsSelect, 0},
    {1, "", M_PSPControlsSelect, 0},
    {1, "", M_PSPControlsSelect, 0},
    {1, "", M_PSPControlsSelect, 0},
    {1, "", M_PSPControlsSelect, 0},
    {1, "", M_PSPControlsSelect, 0},
    {1, "", M_PSPControlsSelect, 0},
    {1, "", M_PSPControlsSelect, 0},
    {1, "", M_PSPControlsSelect, 0},
    {1, "", M_PSPControlsSelect, 0},
    {-1, "", NULL, 0},                      // PSP_ROW_STICK_HEADING
    {2, "", M_PSPTurnSpeed, 0},             // PSP_ROW_TURN_SPEED
    {2, "", M_PSPEdgeSpeed, 0},             // PSP_ROW_EDGE_SPEED
    {2, "", M_PSPEdgeRamp, 0},              // PSP_ROW_EDGE_RAMP
    {2, "", M_PSPPrecisionZone, 0},         // PSP_ROW_PRECISION_ZONE
    {2, "", M_PSPPrecisionSpeed, 0},        // PSP_ROW_PRECISION_SPEED
    {-1, "", NULL, 0},                      // PSP_ROW_BUTTON_HEADING
    {2, "", M_PSPButtonStartSpeed, 0},      // PSP_ROW_BUTTON_START_SPEED
    {2, "", M_PSPButtonStartTime, 0},       // PSP_ROW_BUTTON_START_TIME
    {2, "", M_PSPButtonRamp, 0},            // PSP_ROW_BUTTON_RAMP
    {2, "", M_PSPButtonRunSpeed, 0},        // PSP_ROW_BUTTON_RUN_SPEED
    {2, "", M_PSPButtonWalkSpeed, 0},       // PSP_ROW_BUTTON_WALK_SPEED
    {-1, "", NULL, 0},                      // PSP_ROW_RESET_GAP
    {1, "", M_PSPControlsSelect, 0},        // PSP_ROW_RESET
};

// One item per row.
typedef char psp_controls_rows_check
    [arrlen(PSPControlsMenu) == PSP_ROW_RESET + 1 ? 1 : -1];

static menu_t PSPControlsDef =
{
    arrlen(PSPControlsMenu),
    &OptionsDef,
    PSPControlsMenu,
    M_DrawPSPControls,
    PSP_CONTROLS_X, PSP_CONTROLS_TOP,
    0
};

typedef enum
{
    PSP_BIND_IDLE,
    PSP_BIND_WAIT_RELEASE,          // the Cross that chose the row
    PSP_BIND_CAPTURE,               // the next button pressed is bound
    PSP_BIND_WAIT_RELEASE_DONE,     // ...and must not reach the menu
} psp_bind_state_t;

static psp_bind_state_t psp_bind_state;
static int psp_bind_row;            // psp_control_list index

static const char *M_PSPButtonName(int button)
{
    switch (button)
    {
        case 0:  return "CROSS";
        case 1:  return "CIRCLE";
        case 2:  return "SQUARE";
        case 3:  return "TRIANGLE";
        case 4:  return "SELECT";
        case 6:  return "START";
        case 9:  return "L";
        case 10: return "R";
        case 11: return "D-PAD UP";
        case 12: return "D-PAD DOWN";
        case 13: return "D-PAD LEFT";
        case 14: return "D-PAD RIGHT";
        case PSP_STICK_UP:       return "STICK UP";
        case PSP_STICK_DOWN:     return "STICK DOWN";
        case PSP_STICK_LEFT:     return "STICK LEFT";
        case PSP_STICK_RIGHT:    return "STICK RIGHT";
        case PSP_SYSBTN_NOTE:    return "NOTE";
        case PSP_SYSBTN_SCREEN:  return "SCREEN";
        case PSP_SYSBTN_VOLUP:   return "VOL +";
        case PSP_SYSBTN_VOLDOWN: return "VOL -";
        default: return "---";
    }
}

// Options: run unless the run button is held (g_game.c).
static void M_PSPAlwaysRun(int choice)
{
    psp_always_run = !psp_always_run;
    M_SaveDefaults();       // leaving with HOME doesn't
}

// Options: status bar, minimal HUDs, nothing. Seen at once behind the menu.
static void M_PSPHud(int choice)
{
    psp_hud = (psp_hud + 1) % PSP_NUM_HUDS;
    R_SetViewSize(screenblocks, detailLevel);
    M_SaveDefaults();
}

// Sound Volume: what plays the music, if it can. The Ultrasound is left out
// without its patches.
static void M_PSPMusicType(int choice)
{
    psp_music_type = (psp_music_type + 1) % PSP_NUM_MUSIC_TYPES;
    if (psp_music_type == PSP_MUSIC_ULTRASOUND && !PSPGus_Available())
    {
        psp_music_type = PSP_MUSIC_ADLIB;
    }
    S_PSPRestartMusic();
    M_SaveDefaults();
}

// Sound Volume > MEDIA ENGINE: where the AdLib and Ultrasound music is
// rendered (psp_me.h), on models whose Media Engine program hasn't been
// tried on hardware (PSP-2000 and later; the PSP-1000 has no such row).
// Switching it on is a trial for this session: psp_media_engine is saved as 2 only once the player keeps
// it (Cross on the row again), so a freeze leaves it off at the next start.
static int psp_me_want;

static void M_PSPMeSwitch(void)
{
    PSPMe_Enable(psp_me_want);
}

static void M_PSPMeSet(int on)
{
    psp_me_want = on;
    S_PSPRestartMusicAround(M_PSPMeSwitch);
}

static void M_PSPMeKeepResponse(int key)
{
    psp_message_keeps_menu = true;
    psp_me_trial = false;
    if (key == key_menu_confirm)
    {
        psp_media_engine = 2;
        M_SaveDefaults();
    }
    else
    {
        M_PSPMeSet(0);
    }
}

static void M_PSPMediaEngine(int choice)
{
    if (PSPMe_Active())
    {
        if (psp_me_trial)
        {
            M_StartMessage("keep the media engine on?\n"
                           "this saves the setting.\n"
                           "yes {X} no {O}", M_PSPMeKeepResponse, true);
            psp_message_gap_line = 1;
            return;
        }
        M_PSPMeSet(0);
        psp_media_engine = 1;
        M_SaveDefaults();
        return;
    }

    M_PSPMeSet(1);
    if (!PSPMe_Active())
    {
        M_StartMessage("the media engine can't be used\n"
                       "on this psp: the music stays\n"
                       "on the main processor.\n\n" PRESSKEY, NULL, false);
        psp_message_keeps_menu = true;
    }
    else
    {
        psp_me_trial = true;
        M_StartMessage("this feature is untested for models\n"
                       "2000 and above and may be unstable.\n\n"
                       "the music now plays on the media\n"
                       "engine, as a trial: it isn't saved.\n"
                       "play for a while, then choose\n"
                       "media engine again to keep it.\n\n" PRESSKEY,
                       NULL, false);
        psp_message_keeps_menu = true;
    }
}

static void M_PSPControls(int choice)
{
    M_SetupNextMenu(&PSPControlsDef);
}

// Back to the Controls page either way.
static void M_PSPResetResponse(int key)
{
    psp_message_keeps_menu = true;
    if (key == key_menu_confirm)
    {
        PSP_SetDefaultJoyButtons();
        M_SaveDefaults();
    }
}

// Triangle anywhere on the Controls page, or its "Reset to defaults" row.
static void M_PSPResetControls(void)
{
    M_StartMessage("are you sure you want to reset controls?\n"
                   "yes {X} no {O}", M_PSPResetResponse, true);
    psp_message_gap_line = 0;
}

static void M_PSPControlsSelect(int choice)
{
    if (choice == PSP_ROW_RESET)
    {
        M_PSPResetControls();
        return;
    }

    psp_bind_row = choice - PSP_ROW_CONTROLS;
    psp_bind_state = PSP_BIND_WAIT_RELEASE;
}

// A slider moved since the last save.
static boolean psp_config_dirty;

// Sliders: choice 0 = left (smaller), 1 = right (larger), one step.
static void M_PSPStepBy(int *value, int choice, int min, int max, int step)
{
    *value += choice ? step : -step;
    *value = *value < min ? min : *value > max ? max : *value;

    // Saved by M_Ticker when the page is left (HOME doesn't save).
    psp_config_dirty = true;
}

static void M_PSPStep(int *value, int choice, int min, int max)
{
    M_PSPStepBy(value, choice, min, max, 1);
}

static void M_PSPTurnSpeed(int choice)
{
    M_PSPStepBy(&psp_turn_speed, choice, PSP_TURN_SPEED_MIN,
                PSP_TURN_SPEED_MAX, 10);
}

static void M_PSPEdgeSpeed(int choice)
{
    M_PSPStepBy(&psp_edge_speed, choice, 0, PSP_EDGE_SPEED_MAX, 20);
}

static void M_PSPEdgeRamp(int choice)
{
    M_PSPStepBy(&psp_edge_ramp, choice, 0, PSP_EDGE_RAMP_MAX, 5);
}

static void M_PSPButtonSpeedStep(int *speed, int choice)
{
    M_PSPStepBy(speed, choice, PSP_BUTTON_SPEED_MIN, PSP_BUTTON_SPEED_MAX,
                PSP_BUTTON_SPEED_STEP);
}

static void M_PSPButtonStartSpeed(int choice)
{
    M_PSPButtonSpeedStep(&psp_button_start_speed, choice);
}

static void M_PSPButtonStartTime(int choice)
{
    M_PSPStep(&psp_button_start_tics, choice, 0, PSP_BUTTON_TIME_MAX);
}

static void M_PSPButtonRamp(int choice)
{
    M_PSPStepBy(&psp_button_ramp, choice, 0, PSP_BUTTON_RAMP_MAX, 2);
}

static void M_PSPButtonRunSpeed(int choice)
{
    M_PSPButtonSpeedStep(&psp_button_run_speed, choice);
}

static void M_PSPButtonWalkSpeed(int choice)
{
    M_PSPButtonSpeedStep(&psp_button_walk_speed, choice);
}

static void M_PSPDeadZone(int choice)
{
    M_PSPStep(&psp_stick_dead_zone, choice, 0, PSP_DEAD_ZONE_MAX);
}

static void M_PSPPrecisionZone(int choice)
{
    M_PSPStep(&psp_precision_zone, choice, 0, PSP_ZONE_MAX);
}

static void M_PSPPrecisionSpeed(int choice)
{
    M_PSPStep(&psp_precision_speed, choice, PSP_SPEED_MIN, PSP_SPEED_MAX);
}

// A slider for a value in min..max: the menu thermometer, 10 segments wide,
// with the knob placed in proportion (the value itself is in the label).
static void M_PSPDrawSlider(int x, int y, int value, int min, int max)
{
    int i, pos;

    value = value < min ? min : value > max ? max : value;

    V_DrawPatchDirect(x, y, W_CacheLumpName(DEH_String("M_THERML"),
                                            PU_CACHE));
    for (i = 0; i < 10; ++i)
    {
        V_DrawPatchDirect(x + 8 + i * 8, y,
                          W_CacheLumpName(DEH_String("M_THERMM"), PU_CACHE));
    }
    V_DrawPatchDirect(x + 88, y, W_CacheLumpName(DEH_String("M_THERMR"),
                                                 PU_CACHE));

    // The knob anywhere along the 80-pixel track (knob 8 wide).
    pos = (value - min) * 72 / (max - min);
    V_DrawPatchDirect(x + 8 + pos, y, W_CacheLumpName(DEH_String("M_THERMO"),
                                                      PU_CACHE));
}

static void M_PSPBind(int button)
{
    int i;

    // A button does one thing: take it away from any other control of the
    // same kind (automap controls may share buttons with game controls;
    // the screenshot shares with none).
    for (i = 0; i < NUM_PSP_CONTROLS; ++i)
    {
        int kind = psp_control_list[i].automap;
        int bind_kind = psp_control_list[psp_bind_row].automap;

        if (*psp_control_list[i].binding == button
         && (kind == bind_kind || kind == PSP_CONTROL_ANYWHERE
          || bind_kind == PSP_CONTROL_ANYWHERE))
        {
            *psp_control_list[i].binding = -1;
        }
    }

    *psp_control_list[psp_bind_row].binding = button;

    // Save now: leaving with HOME doesn't save the configuration.
    M_SaveDefaults();
}

// Square on a control's row: no button for it at all.
static void M_PSPUnbind(int row)
{
    int control = row - PSP_ROW_CONTROLS;

    if (control >= 0 && control < NUM_PSP_CONTROLS
     && *psp_control_list[control].binding != -1)
    {
        *psp_control_list[control].binding = -1;
        M_SaveDefaults();
        S_StartSound(NULL, sfx_pistol);
    }
}

// The screenshot button: the frame on screen, saved by the video code.
static void M_PSPScreenshot(void)
{
    const char *path = PSPVideo_Screenshot();

    // In a level, as vanilla's "screen shot" (only the HUD shows messages).
    if (gamestate == GS_LEVEL)
    {
        players[consoleplayer].message =
            DEH_String(path != NULL ? "screen shot" : "screen shot failed");
    }
}

// The system buttons (note, screen, volume) bound to a control are taken
// from the system; all of them while the Controls page waits for a button,
// so any can be bound.
static void M_PSPUpdateSysButtons(void)
{
    unsigned int bits = 0;
    int i;

    if (psp_bind_state != PSP_BIND_IDLE)
    {
        bits = (1u << PSP_SYSBTN_COUNT) - 1;
    }
    for (i = 0; i < NUM_PSP_CONTROLS; ++i)
    {
        int button = *psp_control_list[i].binding;

        if (PSP_IS_SYSBTN(button))
        {
            bits |= 1u << (button - PSP_SYSBTN_FIRST);
        }
    }
    PSP_SysButtonsSetBlocked(bits);
}

static boolean M_PSPControlsResponder(event_t *ev)
{
    int button;

    if (psp_bind_state == PSP_BIND_IDLE)
    {
        return false;
    }

    // While rebinding, only gamepad state matters; swallow everything.
    if (ev->type != ev_joystick)
    {
        return true;
    }

    switch (psp_bind_state)
    {
        case PSP_BIND_WAIT_RELEASE:
            if (ev->data1 == 0)
            {
                psp_bind_state = PSP_BIND_CAPTURE;
            }
            break;

        case PSP_BIND_CAPTURE:
            if (ev->data1 == 0)
            {
                break;
            }

            for (button = 0; !(ev->data1 & (1 << button)); ++button)
            {
            }

            // The stick pushed diagonally: wait for one direction.
            if (PSP_IS_STICK(button) && (ev->data1 & (ev->data1 - 1)) != 0)
            {
                break;
            }

            if (button == PSP_BUTTON_START)
            {
                S_StartSound(NULL, sfx_swtchx);
            }
            else
            {
                M_PSPBind(button);
                S_StartSound(NULL, sfx_pistol);
            }
            psp_bind_state = PSP_BIND_WAIT_RELEASE_DONE;
            break;

        case PSP_BIND_WAIT_RELEASE_DONE:
            if (ev->data1 == 0)
            {
                psp_bind_state = PSP_BIND_IDLE;
            }
            break;

        default:
            break;
    }

    return true;
}

// The list scrolls inside rows that stay above the status bar.
#define PSP_CONTROLS_ROWS    7      // rows visible at once
static int psp_controls_scroll;

// Gold headings, as on the Read This! page.
static byte psp_help_gold[256];
static void M_PSPHelpInit(void);
static void M_PSPWriteTextTr(int x, int y, const char *s, const byte *tr);

static void M_PSPHeadingRow(int y, const char *heading)
{
    M_PSPHelpInit();
    M_PSPMenuText(160 - M_PSPMenuTextWidth(heading) / 2, y - 1, heading,
                  psp_help_gold, true);
}

// A button turn speed, shown in degrees per second.
static void M_PSPButtonSpeedRow(int y, const char *name, int speed)
{
    char label[24];

    M_snprintf(label, sizeof(label), "%s %d", name,
               (speed * 360 * TICRATE + 32768) / 65536);
    M_PSPRowText(PSPControlsDef.x, y, label);
    M_PSPDrawSlider(PSP_CONTROLS_VALUE_X, y - 3, speed,
                    PSP_BUTTON_SPEED_MIN, PSP_BUTTON_SPEED_MAX);
}

static void M_PSPControlsRow(int row, int y)
{
    int control = row - PSP_ROW_CONTROLS;

    if (control >= 0 && control < NUM_PSP_CONTROLS)
    {
        // With always run on, the run button walks.
        M_PSPRowText(PSPControlsDef.x, y,
                    psp_control_list[control].binding == &joybspeed
                        && psp_always_run
                        ? "WALK (HOLD)" : psp_control_list[control].label);

        if (psp_bind_state != PSP_BIND_IDLE && control == psp_bind_row)
        {
            M_PSPRowText(PSP_CONTROLS_VALUE_X, y, "PRESS NOW");
        }
        else
        {
            M_PSPRowText(PSP_CONTROLS_VALUE_X, y,
                        M_PSPButtonName(*psp_control_list[control].binding));
        }
    }
    else if (row == PSP_ROW_DEAD_ZONE)
    {
        char label[24];

        M_snprintf(label, sizeof(label), "STICK DEADZONE %d%%",
                   psp_stick_dead_zone);
        M_PSPRowText(PSPControlsDef.x, y, label);

        // The thermometer (13 px tall) centred on the 7 px text line.
        M_PSPDrawSlider(PSP_CONTROLS_VALUE_X, y - 3, psp_stick_dead_zone,
                        0, PSP_DEAD_ZONE_MAX);
    }
    else if (row == PSP_ROW_TURN_SPEED)
    {
        char label[24];

        // Degrees per second at full deflection.
        M_snprintf(label, sizeof(label), "TURN SPEED %d", psp_turn_speed);
        M_PSPRowText(PSPControlsDef.x, y, label);
        M_PSPDrawSlider(PSP_CONTROLS_VALUE_X, y - 3, psp_turn_speed,
                        PSP_TURN_SPEED_MIN, PSP_TURN_SPEED_MAX);
    }
    else if (row == PSP_ROW_EDGE_SPEED)
    {
        char label[24];

        // Degrees per second after holding the edge; off unless faster
        // than the turn speed.
        if (psp_edge_speed > psp_turn_speed)
        {
            M_snprintf(label, sizeof(label), "EDGE SPEED %d",
                       psp_edge_speed);
        }
        else
        {
            M_snprintf(label, sizeof(label), "EDGE SPEED OFF");
        }
        M_PSPRowText(PSPControlsDef.x, y, label);
        M_PSPDrawSlider(PSP_CONTROLS_VALUE_X, y - 3, psp_edge_speed,
                        0, PSP_EDGE_SPEED_MAX);
    }
    else if (row == PSP_ROW_EDGE_RAMP)
    {
        char label[24];

        M_snprintf(label, sizeof(label), "EDGE RAMP %d.%02d S",
                   psp_edge_ramp / 100, psp_edge_ramp % 100);
        M_PSPRowText(PSPControlsDef.x, y, label);
        if (psp_edge_speed > psp_turn_speed)
        {
            M_PSPDrawSlider(PSP_CONTROLS_VALUE_X, y - 3, psp_edge_ramp,
                            0, PSP_EDGE_RAMP_MAX);
        }
        else
        {
            M_PSPRowText(PSP_CONTROLS_VALUE_X, y, "NOT USED");
        }
    }
    else if (row == PSP_ROW_PRECISION_ZONE
          || row == PSP_ROW_PRECISION_SPEED)
    {
        boolean zone = row == PSP_ROW_PRECISION_ZONE;
        char label[24];

        M_snprintf(label, sizeof(label), zone ? "PRECISION ZONE %d%%"
                                              : "PRECISION SPEED %d%%",
                   zone ? psp_precision_zone : psp_precision_speed);
        M_PSPRowText(PSPControlsDef.x, y, label);

        if (zone)
        {
            M_PSPDrawSlider(PSP_CONTROLS_VALUE_X, y - 3,
                            psp_precision_zone, 0, PSP_ZONE_MAX);
        }
        else
        {
            M_PSPDrawSlider(PSP_CONTROLS_VALUE_X, y - 3,
                            psp_precision_speed, PSP_SPEED_MIN,
                            PSP_SPEED_MAX);
        }
    }
    else if (row == PSP_ROW_STICK_HEADING)
    {
        M_PSPHeadingRow(y, "THUMBSTICK TURN SETTINGS");
    }
    else if (row == PSP_ROW_BUTTON_HEADING)
    {
        M_PSPHeadingRow(y, "BUTTON TURN SETTINGS");
    }
    else if (row == PSP_ROW_BUTTON_START_SPEED)
    {
        M_PSPButtonSpeedRow(y, "START SPEED", psp_button_start_speed);
    }
    else if (row == PSP_ROW_BUTTON_START_TIME)
    {
        char label[24];
        int hundredths = (psp_button_start_tics * 100 + TICRATE / 2)
                       / TICRATE;

        M_snprintf(label, sizeof(label), "START TIME %d.%02d S",
                   hundredths / 100, hundredths % 100);
        M_PSPRowText(PSPControlsDef.x, y, label);
        M_PSPDrawSlider(PSP_CONTROLS_VALUE_X, y - 3, psp_button_start_tics,
                        0, PSP_BUTTON_TIME_MAX);
    }
    else if (row == PSP_ROW_BUTTON_RAMP)
    {
        char label[24];

        M_snprintf(label, sizeof(label), "RAMP TIME %d.%02d S",
                   psp_button_ramp / 100, psp_button_ramp % 100);
        M_PSPRowText(PSPControlsDef.x, y, label);
        M_PSPDrawSlider(PSP_CONTROLS_VALUE_X, y - 3, psp_button_ramp,
                        0, PSP_BUTTON_RAMP_MAX);
    }
    else if (row == PSP_ROW_BUTTON_RUN_SPEED)
    {
        M_PSPButtonSpeedRow(y, "RUNNING SPEED", psp_button_run_speed);
    }
    else if (row == PSP_ROW_BUTTON_WALK_SPEED)
    {
        M_PSPButtonSpeedRow(y, "WALKING SPEED", psp_button_walk_speed);
    }
    else if (row == PSP_ROW_RESET)
    {
        M_PSPRowText(PSPControlsDef.x, y, "RESET TO DEFAULTS");
    }
}

static void M_DrawPSPControls(void)
{
    int rows = arrlen(PSPControlsMenu);
    int row, top;

    // Title at 2x; while rebinding it says how to cancel instead.
    if (psp_bind_state != PSP_BIND_IDLE)
    {
        const char *hint = "START CANCELS";

        M_PSPWriteTextScaled(160 - M_StringWidth(hint),
                             PSP_CONTROLS_TITLE_Y - 7, hint, 2);
    }
    else if (psp_controls_title_patch != NULL)
    {
        V_DrawPatchDirect(160 - SHORT(psp_controls_title_patch->width) / 2,
                          PSP_CONTROLS_TITLE_Y - SHORT(psp_controls_title_patch->height) / 2,
                          psp_controls_title_patch);
    }
    else
    {
        M_PSPWriteTextScaled(160 - M_StringWidth("CONTROLS"),
                             PSP_CONTROLS_TITLE_Y - 7,
                             "CONTROLS", 2);
    }

    // Keep the selected row visible. The skull is drawn at
    // PSPControlsDef.y + itemOn * LINEHEIGHT after this, so moving y
    // scrolls it with the list.
    // Going up to the first row under a heading shows the heading too.
    top = itemOn > 0 && PSPControlsMenu[itemOn - 1].status == -1 ? itemOn - 1
                                                                 : itemOn;
    if (top < psp_controls_scroll)
    {
        psp_controls_scroll = top;
    }
    if (itemOn >= psp_controls_scroll + PSP_CONTROLS_ROWS)
    {
        psp_controls_scroll = itemOn - PSP_CONTROLS_ROWS + 1;
    }
    PSPControlsDef.y = PSP_CONTROLS_TOP - psp_controls_scroll * LINEHEIGHT;

    for (row = psp_controls_scroll;
         row < rows && row < psp_controls_scroll + PSP_CONTROLS_ROWS; ++row)
    {
        M_PSPControlsRow(row, PSPControlsDef.y + LINEHEIGHT * row + 1);
    }

    // Arrows when there is more above or below.
    if (psp_controls_scroll > 0)
    {
        M_PSPDrawArrow(160, PSP_CONTROLS_TOP - 10, true);
    }
    if (psp_controls_scroll + PSP_CONTROLS_ROWS < rows)
    {
        M_PSPDrawArrow(160,
                       PSP_CONTROLS_TOP + LINEHEIGHT * PSP_CONTROLS_ROWS - 4,
                       false);
    }

    // Triangle resets everything; Square clears the selected control's button.
    if (psp_bind_state == PSP_BIND_IDLE)
    {
        const char *hint = itemOn >= PSP_ROW_CONTROLS
                        && itemOn < PSP_ROW_CONTROLS + NUM_PSP_CONTROLS
                         ? "{T} reset all   {S} unbind" : "{T} reset all";

        M_PSPListHint(hint);
    }
    else
    {
        M_PSPListHint("any button or stick direction");
    }
}

//
// Options > Cheats: Doom's cheat codes as a list. They go through the code
// that handles the typed ones, so they do and say the same.
//

typedef struct
{
    const char *label;
    const char *code;
    cheatseq_t *cheat;
} psp_cheat_t;

enum
{
    PSP_CHEAT_GOD,
    PSP_CHEAT_KFA,
    PSP_CHEAT_FA,
    PSP_CHEAT_NOCLIP,
    PSP_CHEAT_CHOPPERS,
    PSP_CHEAT_MAP,
    PSP_CHEAT_POWERS,           // six, in powertype_t's order
    PSP_CHEAT_LEVEL = PSP_CHEAT_POWERS + 6,
    PSP_CHEAT_MUSIC,
    PSP_CHEAT_POSITION,
    PSP_NUM_CHEATS
};

static const psp_cheat_t psp_cheat_list[PSP_NUM_CHEATS] =
{
    {"GOD MODE",             "IDDQD",      &cheat_god},
    {"WEAPONS, AMMO, KEYS",  "IDKFA",      &cheat_ammo},
    {"WEAPONS, AMMO",        "IDFA",       &cheat_ammonokey},
    {"WALK THROUGH WALLS",   "IDCLIP",     &cheat_commercial_noclip},
    {"CHAINSAW",             "IDCHOPPERS", &cheat_choppers},
    {"FULL AUTOMAP",         "IDDT",       NULL},
    {"INVULNERABILITY",      "IDBEHOLDV",  &cheat_powerup[0]},
    {"BERSERK STRENGTH",     "IDBEHOLDS",  &cheat_powerup[1]},
    {"PARTIAL INVISIBILITY", "IDBEHOLDI",  &cheat_powerup[2]},
    {"RADIATION SUIT",       "IDBEHOLDR",  &cheat_powerup[3]},
    {"COMPUTER MAP",         "IDBEHOLDA",  &cheat_powerup[4]},
    {"LIGHT AMPLIFICATION",  "IDBEHOLDL",  &cheat_powerup[5]},
    {"WARP TO LEVEL",        "IDCLEV",     NULL},
    {"CHANGE MUSIC",         "IDMUS",      NULL},
    {"SHOW COORDINATES",     "IDMYPOS",    &cheat_mypos},
};

static void M_DrawPSPCheats(void);
static void M_PSPCheatSelect(int choice);
static void M_PSPCheatLevel(int choice);
static void M_PSPCheatMusic(int choice);

static menuitem_t PSPCheatsMenu[PSP_NUM_CHEATS] =
{
    {1, "", M_PSPCheatSelect, 0},
    {1, "", M_PSPCheatSelect, 0},
    {1, "", M_PSPCheatSelect, 0},
    {1, "", M_PSPCheatSelect, 0},
    {1, "", M_PSPCheatSelect, 0},
    {1, "", M_PSPCheatSelect, 0},
    {1, "", M_PSPCheatSelect, 0},
    {1, "", M_PSPCheatSelect, 0},
    {1, "", M_PSPCheatSelect, 0},
    {1, "", M_PSPCheatSelect, 0},
    {1, "", M_PSPCheatSelect, 0},
    {1, "", M_PSPCheatSelect, 0},
    // Left / right choose; Cross does it (M_Responder).
    {2, "", M_PSPCheatLevel, 0},            // PSP_CHEAT_LEVEL
    {2, "", M_PSPCheatMusic, 0},            // PSP_CHEAT_MUSIC
    {1, "", M_PSPCheatSelect, 0},
};

#define PSP_CHEATS_X        28      // what it does
#define PSP_CHEATS_VALUE_X  316     // right end of its state

static menu_t PSPCheatsDef =
{
    PSP_NUM_CHEATS,
    &OptionsDef,
    PSPCheatsMenu,
    M_DrawPSPCheats,
    PSP_CHEATS_X, PSP_CONTROLS_TOP,
    0
};

static int psp_cheats_scroll;
static int psp_cheat_episode = 1, psp_cheat_map = 1;
static int psp_cheat_music;             // index into S_music, 0: none yet

static void M_PSPCheatLevelName(char *name, int episode, int map)
{
    if (gamemode == commercial)
    {
        M_snprintf(name, 9, "MAP%02d", map);
    }
    else
    {
        M_snprintf(name, 9, "E%dM%d", episode, map);
    }
}

// The next (choice 1) or previous level the WAD has.
static void M_PSPCheatLevel(int choice)
{
    int maps = gamemode == commercial ? 32 : 9;
    int count = gamemode == commercial ? maps : 4 * maps;
    int n = (psp_cheat_episode - 1) * maps + psp_cheat_map - 1;
    int i;

    for (i = 0; i < count; ++i)
    {
        char name[9];

        n = (n + (choice ? 1 : count - 1)) % count;
        M_PSPCheatLevelName(name, n / maps + 1, n % maps + 1);
        if (W_CheckNumForName(name) >= 0)
        {
            psp_cheat_episode = n / maps + 1;
            psp_cheat_map = n % maps + 1;
            return;
        }
    }
}

// The next (choice 1) or previous song the WAD has.
static void M_PSPCheatMusic(int choice)
{
    int first = gamemode == commercial ? mus_runnin : mus_e1m1;
    int count = (gamemode == commercial ? mus_dm2int : mus_introa)
              - first + 1;
    int n = psp_cheat_music - first;
    int i;

    for (i = 0; i < count; ++i)
    {
        char name[9];

        n = (n + (choice ? 1 : count - 1)) % count;
        M_snprintf(name, sizeof(name), "D_%s",
                   DEH_String(S_music[first + n].name));
        if (W_CheckNumForName(name) >= 0)
        {
            psp_cheat_music = first + n;
            return;
        }
    }
}

static void M_PSPCheats(int choice)
{
    // Start at the level being played, and at the first song.
    if (usergame)
    {
        psp_cheat_episode = gamemode == commercial ? 1 : gameepisode;
        psp_cheat_map = gamemap;
    }
    if (psp_cheat_music == 0)
    {
        psp_cheat_music = gamemode == commercial ? mus_runnin : mus_e1m1;
    }
    M_SetupNextMenu(&PSPCheatsDef);
}

static void M_PSPCheatSelect(int choice)
{
    player_t *player = &players[consoleplayer];
    cheatseq_t *cheat = psp_cheat_list[choice].cheat;
    event_t ev;
    int i;

    if (choice == PSP_CHEAT_LEVEL)
    {
        // A new game there, at the current game's skill.
        G_DeferedInitNew(usergame ? gameskill : sk_medium,
                         psp_cheat_episode, psp_cheat_map);
        psp_loaded_slot = -1;
        M_ClearMenus();
        return;
    }
    if (choice == PSP_CHEAT_MUSIC)
    {
        S_ChangeMusic(psp_cheat_music, 1);
        return;
    }

    if (!usergame || gamestate != GS_LEVEL
     || player->playerstate != PST_LIVE)
    {
        M_StartMessage("you have to be playing a level\n"
                       "to use this cheat!\n\n" PRESSKEY, NULL, false);
        return;
    }
    if (gameskill == sk_nightmare && choice != PSP_CHEAT_MAP)
    {
        M_StartMessage("this cheat doesn't work\nin nightmare!\n\n" PRESSKEY,
                       NULL, false);
        return;
    }

    if (choice == PSP_CHEAT_MAP)
    {
        AM_PSPMapCheat(true);
        return;
    }
    if (choice == PSP_CHEAT_NOCLIP && logical_gamemission == doom)
    {
        cheat = &cheat_noclip;
    }

    // Type it. The 0 ends any code begun before.
    memset(&ev, 0, sizeof(ev));
    ev.type = ev_keydown;
    ST_Responder(&ev);
    for (i = 0; cheat->sequence[i] != '\0'; ++i)
    {
        ev.data1 = ev.data2 = cheat->sequence[i];
        ST_Responder(&ev);
    }

    // Its message shows even with messages off.
    message_dontfuckwithme = true;
}

static void M_PSPCheatsRow(int row, int y)
{
    const player_t *player = &players[consoleplayer];
    const char *value = "";
    char text[16];
    int on = -1;

    if (row == PSP_CHEAT_LEVEL)
    {
        M_PSPCheatLevelName(text, psp_cheat_episode, psp_cheat_map);
        value = text;
    }
    else if (row == PSP_CHEAT_MUSIC)
    {
        M_StringCopy(text, DEH_String(S_music[psp_cheat_music].name),
                     sizeof(text));
        M_ForceUppercase(text);
        value = text;
    }
    else if (usergame && gamestate == GS_LEVEL)
    {
        if (row == PSP_CHEAT_GOD)
        {
            on = (player->cheats & CF_GODMODE) != 0;
        }
        else if (row == PSP_CHEAT_NOCLIP)
        {
            on = (player->cheats & CF_NOCLIP) != 0;
        }
        else if (row == PSP_CHEAT_MAP)
        {
            int map = AM_PSPMapCheat(false);

            value = map == 0 ? "OFF" : map == 1 ? "ON" : "+THINGS";
        }
        else if (row >= PSP_CHEAT_POWERS && row < PSP_CHEAT_POWERS + 6)
        {
            int power = row - PSP_CHEAT_POWERS;

            // The timed ones are switched off by leaving them one tic.
            on = player->powers[power]
               > (power == pw_strength || power == pw_allmap ? 0 : 1);
        }
        if (on >= 0)
        {
            value = on ? "ON" : "OFF";
        }
    }

    M_PSPRowText(PSP_CHEATS_X, y, psp_cheat_list[row].label);
    M_PSPRowText(PSP_CHEATS_VALUE_X - M_PSPMenuTextWidth(value), y, value);
}

// Scrolls like the Controls page.
static void M_DrawPSPCheats(void)
{
    int row;

    if (psp_cheats_patch != NULL)
    {
        V_DrawPatchDirect(160 - SHORT(psp_cheats_patch->width) / 2,
                          PSP_CONTROLS_TITLE_Y
                              - SHORT(psp_cheats_patch->height) / 2,
                          psp_cheats_patch);
    }
    else
    {
        M_PSPWriteTextScaled(160 - M_StringWidth("CHEATS"),
                             PSP_CONTROLS_TITLE_Y - 7, "CHEATS", 2);
    }

    if (itemOn < psp_cheats_scroll)
    {
        psp_cheats_scroll = itemOn;
    }
    if (itemOn >= psp_cheats_scroll + PSP_CONTROLS_ROWS)
    {
        psp_cheats_scroll = itemOn - PSP_CONTROLS_ROWS + 1;
    }
    PSPCheatsDef.y = PSP_CONTROLS_TOP - psp_cheats_scroll * LINEHEIGHT;

    for (row = psp_cheats_scroll;
         row < PSP_NUM_CHEATS && row < psp_cheats_scroll + PSP_CONTROLS_ROWS;
         ++row)
    {
        M_PSPCheatsRow(row, PSPCheatsDef.y + LINEHEIGHT * row + 1);
    }

    if (psp_cheats_scroll > 0)
    {
        M_PSPDrawArrow(160, PSP_CONTROLS_TOP - 10, true);
    }
    if (psp_cheats_scroll + PSP_CONTROLS_ROWS < PSP_NUM_CHEATS)
    {
        M_PSPDrawArrow(160,
                       PSP_CONTROLS_TOP + LINEHEIGHT * PSP_CONTROLS_ROWS - 4,
                       false);
    }

    // The selected one's code: no room for it in the rows.
    {
        char text[24];

        M_snprintf(text, sizeof(text), "CODE: %s",
                   itemOn == PSP_CHEAT_NOCLIP && logical_gamemission == doom
                       ? "IDSPISPOPD" : psp_cheat_list[itemOn].code);
        M_PSPListHint(text);
    }
}

//
// Read This!: the PSP controls, drawn from the current bindings (the IWADs'
// HELP1/HELP pages are pictures of the keyboard layout). Game controls on
// the left, automap and menu buttons on the right; unbound controls are
// left out. Every game shows this one page.
//

#define PSP_HELP_TITLE_Y    13      // centre row of the title
#define PSP_HELP_HEAD_Y     27      // column headings
#define PSP_HELP_ROW_STEP   11      // a glyph's height
#define PSP_HELP_DARKEN     22      // background flat's COLORMAP level
#define PSP_HELP_STICK      100     // "button" number for the analog stick
#define PSP_HELP_PANEL      9       // background beyond 320, screen px a side
// Columns: label x and the buttons' right edge. 1 and 317 leave the same
// margin to the panel's edges as 4 and 314 did with a 6 px panel; the gap
// between the columns is 14 (user: 6 more).
#define PSP_HELP_LEFT_X     1
#define PSP_HELP_LEFT_END   157
#define PSP_HELP_RIGHT_X    171
#define PSP_HELP_RIGHT_END  317
#define PSP_HELP_LEFT       PSP_HELP_LEFT_X, PSP_HELP_LEFT_END
#define PSP_HELP_RIGHT      PSP_HELP_RIGHT_X, PSP_HELP_RIGHT_END

// The HUD font recoloured white (pill labels) and gold (headings).
static byte psp_help_white[256];
static int psp_help_badge = -1;

static void M_PSPHelpInit(void)
{
    const byte *pal;
    int i;

    if (psp_help_badge >= 0)
    {
        return;
    }

    pal = W_CacheLumpName(DEH_String("PLAYPAL"), PU_CACHE);
    for (i = 0; i < 256; ++i)
    {
        int v = pal[i * 3];     // the font is red: red is its brightness

        psp_help_white[i] = M_PSPNearestColor(pal, v * 0xec / 255,
                                              v * 0xee / 255, v * 0xf2 / 255);
        psp_help_gold[i] = M_PSPNearestColor(pal, v, v * 200 / 255,
                                             v * 64 / 255);
    }
    psp_help_badge = M_PSPNearestColor(pal, 0x3a, 0x40, 0x4c);
}

static void M_PSPWriteTextTr(int x, int y, const char *s, const byte *tr)
{
    for (; *s != '\0'; ++s)
    {
        int c = toupper(*s) - HU_FONTSTART;

        if (c < 0 || c >= HU_FONTSIZE)
        {
            x += 4;
            continue;
        }
        M_PSPDrawPatchScaled(x, y, hu_font[c], 1, tr);
        x += SHORT(hu_font[c]->width);
    }
}

// A button's glyph kind, or -1 if it is drawn as a labelled pill.
static int M_PSPButtonGlyph(int button)
{
    switch (button)
    {
        case 0:  return 0;      // Cross
        case 1:  return 1;      // Circle
        case 2:  return 3;      // Square
        case 3:  return 2;      // Triangle
        case 11: case 12: case 13: case 14:
                 return PSP_GLYPH_DPAD + button - 11;
        case PSP_STICK_UP: case PSP_STICK_DOWN:
        case PSP_STICK_LEFT: case PSP_STICK_RIGHT:
                 return PSP_GLYPH_STICKDIR + button - PSP_STICK_UP;
        case PSP_HELP_STICK:
                 return PSP_GLYPH_STICK;
        default: return -1;
    }
}

static const char *M_PSPPillLabel(int button)
{
    switch (button)
    {
        case 4:  return "SELECT";
        case 6:  return "START";
        case 9:  return "L";
        case 10: return "R";
        case PSP_SYSBTN_NOTE:    return "NOTE";
        case PSP_SYSBTN_SCREEN:  return "SCREEN";
        case PSP_SYSBTN_VOLUP:   return "VOL +";
        case PSP_SYSBTN_VOLDOWN: return "VOL -";
        default: return NULL;
    }
}

// A button's glyph, or its name on a rounded dark label (as the game
// picker's), right edge at right, beside text whose top row is y. Returns
// its width.
static int M_PSPDrawButton(int button, int right, int y)
{
    int kind = M_PSPButtonGlyph(button);
    const char *label = M_PSPPillLabel(button);
    int w, i, j, top;
    float r = PSP_GLYPH_SIZE / 2.0f;

    if (kind >= 0)
    {
        M_PSPDrawGlyph(kind, right - PSP_GLYPH_SIZE, y);
        return PSP_GLYPH_SIZE;
    }
    if (label == NULL)
    {
        return 0;
    }

    w = M_StringWidth(label) + 8;
    if (w < PSP_GLYPH_SIZE)
    {
        w = PSP_GLYPH_SIZE;
    }
    top = y + 3 - PSP_GLYPH_SIZE / 2;
    for (j = 0; j < PSP_GLYPH_SIZE; ++j)
    {
        for (i = 0; i < w; ++i)
        {
            float px = i + 0.5f, py = j + 0.5f - r;
            float dx = px < r ? r - px : px > w - r ? px - (w - r) : 0;
            int sx = right - w + i, sy = top + j;

            if (dx * dx + py * py <= r * r && sx >= 0 && sx < SCREENWIDTH
             && sy >= 0 && sy < SCREENHEIGHT)
            {
                I_VideoBuffer[sy * SCREENWIDTH + sx] = psp_help_badge;
            }
        }
    }
    M_PSPWriteTextTr(right - w + (w - M_StringWidth(label)) / 2, y, label,
                     psp_help_white);
    return w;
}

// One row: label at x, the button at the column's right edge. Returns the
// next row's y (the same y if the control is unbound).
static int M_PSPHelpRow(int x, int right, int y, const char *label,
                        int button)
{
    if (M_PSPButtonGlyph(button) < 0 && M_PSPPillLabel(button) == NULL)
    {
        return y;
    }
    M_WriteText(x, y, label);
    M_PSPDrawButton(button, right, y);
    return y + PSP_HELP_ROW_STEP;
}

// The movement controls. The default stick layout is one row, plus strafe
// left and right; any other is a row for each pair with both its buttons,
// so that the column stays as long. A pair with only one bound shows that
// one under its own name.
static int M_PSPHelpMoves(int x, int right, int y)
{
    static const char *const names[] = { "MOVE", "TURN", "STRAFE" };
    boolean stick = joybforward == PSP_STICK_UP
                 && joybbackward == PSP_STICK_DOWN
                 && joybturnleft == PSP_STICK_LEFT
                 && joybturnright == PSP_STICK_RIGHT;
    int i;

    if (stick)
    {
        y = M_PSPHelpRow(x, right, y, "MOVE / TURN", PSP_HELP_STICK);
    }

    for (i = stick ? 4 : 0; i < PSP_MOVE_CONTROLS; i += 2)
    {
        const psp_control_t *c = &psp_control_list[i];

        if (!stick && *c[0].binding >= 0 && *c[1].binding >= 0)
        {
            int w = M_PSPDrawButton(*c[1].binding, right, y);

            y = M_PSPHelpRow(x, right - w - 3, y, names[i / 2],
                             *c[0].binding);
        }
        else
        {
            y = M_PSPHelpRow(x, right, y, c[0].label, *c[0].binding);
            y = M_PSPHelpRow(x, right, y, c[1].label, *c[1].binding);
        }
    }
    return y;
}

// Shareware's two Read This! pages (user, 2026-12-17): the button that
// turns the page, at twice the size, outside the page beside its bottom
// corner: D-pad right beside the first page, 8 screen pixels from its edge,
// D-pad left beside the second, 16 (that page's background is wider), both
// 4 above the bottom (PSPVideo_SetSideLabel). The glyph is drawn at 1x into
// a scratch screen (I_VideoBuffer pointed at it), then doubled.
#define PSP_HELP_PAGE_HINT_GAP_RIGHT  8
#define PSP_HELP_PAGE_HINT_GAP_LEFT   16
#define PSP_HELP_PAGE_HINT_GAP_BOTTOM 4

static void M_PSPHelpPageHint(int button)
{
    static byte scratch[SCREENWIDTH * SCREENHEIGHT];
    static byte big[PSPVIDEO_LABEL_W * PSPVIDEO_LABEL_H];
    pixel_t *screen = I_VideoBuffer;
    int right = 40, top = 4;        // glyph rows top..top+10
    int w, x, y;

    M_PSPHelpInit();
    memset(scratch, PSP_TRANSPARENT_INDEX, SCREENWIDTH * (top + 16));
    I_VideoBuffer = scratch;
    w = M_PSPDrawButton(button, right, top + PSP_GLYPH_SIZE / 2 - 3);
    I_VideoBuffer = screen;

    if (w <= 0 || w * 2 > PSPVIDEO_LABEL_W
     || PSP_GLYPH_SIZE * 2 > PSPVIDEO_LABEL_H)
    {
        return;
    }
    for (y = 0; y < PSP_GLYPH_SIZE * 2; ++y)
    {
        for (x = 0; x < w * 2; ++x)
        {
            big[y * w * 2 + x] =
                scratch[(top + y / 2) * SCREENWIDTH + right - w + x / 2];
        }
    }
    PSPVideo_SetSideLabel(big, w * 2, PSP_GLYPH_SIZE * 2,
                          button == PSP_JOYB_DPAD_RIGHT,
                          button == PSP_JOYB_DPAD_RIGHT
                              ? PSP_HELP_PAGE_HINT_GAP_RIGHT
                              : PSP_HELP_PAGE_HINT_GAP_LEFT,
                          PSP_HELP_PAGE_HINT_GAP_BOTTOM, PSP_TRANSPARENT_INDEX);
}

static void M_DrawPSPHelp(void)
{
    const byte *flat;
    byte shaded[64 * 64];
    int x, y, i;
    int heading_y = 0;

    inhelpscreens = true;
    M_PSPHelpInit();

    // Background: the border flat, darkened, also PSP_HELP_PANEL screen
    // pixels beyond the 320 columns on both sides (the text would
    // otherwise sit nearly against the edges).
    flat = W_CacheLumpName(DEH_String(gamemode == commercial ? "GRNROCK"
                                                             : "FLOOR7_2"),
                           PU_CACHE);
    for (i = 0; i < 64 * 64; ++i)
    {
        byte p = colormaps[PSP_HELP_DARKEN * 256 + flat[i]];

        shaded[i] = p == PSP_TRANSPARENT_INDEX ? 0 : p;
    }
    for (y = 0; y < SCREENHEIGHT; ++y)
    {
        for (x = 0; x < SCREENWIDTH; ++x)
        {
            I_VideoBuffer[y * SCREENWIDTH + x] =
                shaded[((y & 63) << 6) + (x & 63)];
        }
    }
    PSPVideo_SetPanel(shaded, PSP_HELP_PANEL);

    if (psp_help_title_patch != NULL)
    {
        V_DrawPatchDirect(160 - SHORT(psp_help_title_patch->width) / 2,
                          PSP_HELP_TITLE_Y
                              - SHORT(psp_help_title_patch->height) / 2,
                          psp_help_title_patch);
    }
    else
    {
        M_PSPWriteTextScaled(160 - M_StringWidth("CONTROLS"),
                             PSP_HELP_TITLE_Y - 7, "CONTROLS", 2);
    }

    // Left: playing.
    M_PSPWriteTextTr(PSP_HELP_LEFT_X, PSP_HELP_HEAD_Y, "GAME",
                     psp_help_gold);
    y = PSP_HELP_HEAD_Y + 13;
    y = M_PSPHelpMoves(PSP_HELP_LEFT, y);
    for (i = PSP_MOVE_CONTROLS; i < NUM_PSP_CONTROLS; ++i)
    {
        if (psp_control_list[i].automap == 0)
        {
            y = M_PSPHelpRow(PSP_HELP_LEFT, y,
                             psp_control_list[i].binding == &joybspeed
                                 && psp_always_run
                                 ? "WALK (HOLD)" : psp_control_list[i].label,
                             *psp_control_list[i].binding);
        }
    }

    // Right: the automap (labels without their "MAP "), then the menu.
    M_PSPWriteTextTr(PSP_HELP_RIGHT_X, PSP_HELP_HEAD_Y, "AUTOMAP",
                     psp_help_gold);
    y = PSP_HELP_HEAD_Y + 13;
    for (i = 0; i < NUM_PSP_CONTROLS; ++i)
    {
        if (psp_control_list[i].automap == 1)
        {
            y = M_PSPHelpRow(PSP_HELP_RIGHT, y,
                             psp_control_list[i].label + 4,
                             *psp_control_list[i].binding);
        }
    }
    y = M_PSPHelpRow(PSP_HELP_RIGHT, y, "PAN (FOLLOW OFF)", PSP_HELP_STICK);

    y += 6;
    M_PSPWriteTextTr(PSP_HELP_RIGHT_X, y, "MENU", psp_help_gold);
    y += 13;
    y = M_PSPHelpRow(PSP_HELP_RIGHT, y, "OPEN / CLOSE", PSP_BUTTON_START);
    y = M_PSPHelpRow(PSP_HELP_RIGHT, y, "CONFIRM", 0);
    y = M_PSPHelpRow(PSP_HELP_RIGHT, y, "BACK", 1);

    // Then what works everywhere (the screenshot), if bound: below the
    // menu, where there is room (the game column can be full).
    for (i = 0; i < NUM_PSP_CONTROLS; ++i)
    {
        int button = *psp_control_list[i].binding;

        if (psp_control_list[i].automap != PSP_CONTROL_ANYWHERE
         || (M_PSPButtonGlyph(button) < 0 && M_PSPPillLabel(button) == NULL))
        {
            continue;
        }
        if (heading_y == 0)
        {
            heading_y = y + 6;
            M_PSPWriteTextTr(PSP_HELP_RIGHT_X, heading_y, "ANYWHERE",
                             psp_help_gold);
            y = heading_y + 13;
        }
        y = M_PSPHelpRow(PSP_HELP_RIGHT, y, psp_control_list[i].label,
                         button);
    }

    if (psp_help_two_pages)
    {
        M_PSPHelpPageHint(PSP_JOYB_DPAD_LEFT);      // back to the first page
    }
}
#endif

void M_Options(int choice)
{
    M_SetupNextMenu(&OptionsDef);
}



//
//      Toggle messages on/off
//
void M_ChangeMessages(int choice)
{
    // warning: unused parameter `int choice'
    choice = 0;
    showMessages = 1 - showMessages;
	
    if (!showMessages)
	players[consoleplayer].message = DEH_String(MSGOFF);
    else
	players[consoleplayer].message = DEH_String(MSGON);

    message_dontfuckwithme = true;
}


//
// M_EndGame
//
void M_EndGameResponse(int key)
{
    if (key != key_menu_confirm)
	return;
		
    currentMenu->lastOn = itemOn;
    M_ClearMenus ();
    D_StartTitle ();
}

void M_EndGame(int choice)
{
    choice = 0;
    if (!usergame)
    {
	S_StartSound(NULL,sfx_oof);
	return;
    }
	
    if (netgame)
    {
	M_StartMessage(DEH_String(NETEND),NULL,false);
	return;
    }
	
    M_StartMessage(DEH_String(ENDGAME),M_EndGameResponse,true);
}




//
// M_ReadThis
//
void M_ReadThis(int choice)
{
    choice = 0;
    M_SetupNextMenu(&ReadDef1);
}

void M_ReadThis2(int choice)
{
    choice = 0;
    M_SetupNextMenu(&ReadDef2);
}

void M_FinishReadThis(int choice)
{
    choice = 0;
    M_SetupNextMenu(&MainDef);
}




//
// M_QuitDOOM
//
int     quitsounds[8] =
{
    sfx_pldeth,
    sfx_dmpain,
    sfx_popain,
    sfx_slop,
    sfx_telept,
    sfx_posit1,
    sfx_posit3,
    sfx_sgtatk
};

int     quitsounds2[8] =
{
    sfx_vilact,
    sfx_getpow,
    sfx_boscub,
    sfx_slop,
    sfx_skeswg,
    sfx_kntdth,
    sfx_bspact,
    sfx_sgtatk
};



void M_QuitResponse(int key)
{
    if (key != key_menu_confirm)
	return;
    if (!netgame)
    {
	if (gamemode == commercial)
	    S_StartSound(NULL,quitsounds2[(gametic>>2)&7]);
	else
	    S_StartSound(NULL,quitsounds[(gametic>>2)&7]);
	I_WaitVBL(105);
    }
#ifdef __PSP__
    // Quit Game goes back to the game picker (HOME still leaves to the XMB).
    PSP_RequestRestart();
#endif
    I_Quit ();
}


static const char *M_SelectEndMessage(void)
{
    const char **endmsg;

    if (logical_gamemission == doom)
    {
        // Doom 1

        endmsg = doom1_endmsg;
    }
    else
    {
        // Doom 2
        
        endmsg = doom2_endmsg;
    }

    return endmsg[gametic % NUM_QUITMESSAGES];
}


void M_QuitDOOM(int choice)
{
#ifdef __PSP__
    // Quit Game returns to the game picker; {X} is the Cross glyph.
    DEH_snprintf(endstring, sizeof(endstring), "%s\n\n(press {X} to quit)",
                 DEH_String(M_SelectEndMessage()));
#else
    DEH_snprintf(endstring, sizeof(endstring), "%s\n\n" DOSY,
                 DEH_String(M_SelectEndMessage()));
#endif

#ifdef __PSP__
    {
        // From the menu, Circle on the prompt goes back to it.
        boolean from_menu = menuactive;

        M_StartMessage(endstring, M_QuitResponse, true);
        psp_message_keeps_menu = from_menu;
        return;
    }
#endif
    M_StartMessage(endstring,M_QuitResponse,true);
}




void M_ChangeSensitivity(int choice)
{
    switch(choice)
    {
      case 0:
	if (mouseSensitivity)
	    mouseSensitivity--;
	break;
      case 1:
	if (mouseSensitivity < 9)
	    mouseSensitivity++;
	break;
    }
}




void M_ChangeDetail(int choice)
{
    choice = 0;
    detailLevel = 1 - detailLevel;

    R_SetViewSize (screenblocks, detailLevel);

    if (!detailLevel)
	players[consoleplayer].message = DEH_String(DETAILHI);
    else
	players[consoleplayer].message = DEH_String(DETAILLO);
}




void M_SizeDisplay(int choice)
{
    switch(choice)
    {
      case 0:
	if (screenSize > 0)
	{
	    screenblocks--;
	    screenSize--;
	}
	break;
      case 1:
	if (screenSize < 8)
	{
	    screenblocks++;
	    screenSize++;
	}
	break;
    }
	

    R_SetViewSize (screenblocks, detailLevel);
}




//
//      Menu Functions
//
void
M_DrawThermo
( int	x,
  int	y,
  int	thermWidth,
  int	thermDot )
{
    int		xx;
    int		i;

    xx = x;
    V_DrawPatchDirect(xx, y, W_CacheLumpName(DEH_String("M_THERML"), PU_CACHE));
    xx += 8;
    for (i=0;i<thermWidth;i++)
    {
	V_DrawPatchDirect(xx, y, W_CacheLumpName(DEH_String("M_THERMM"), PU_CACHE));
	xx += 8;
    }
    V_DrawPatchDirect(xx, y, W_CacheLumpName(DEH_String("M_THERMR"), PU_CACHE));

    V_DrawPatchDirect((x + 8) + thermDot * 8, y,
		      W_CacheLumpName(DEH_String("M_THERMO"), PU_CACHE));
}


void
M_StartMessage
( const char	*string,
  void*		routine,
  boolean	input )
{
    messageLastMenuActive = menuactive;
    messageToPrint = 1;
#ifdef __PSP__
    psp_message_gap_line = -1;
#endif
    messageString = string;
    messageRoutine = routine;
    messageNeedsInput = input;
    menuactive = true;
    return;
}


//
// Find string width from hu_font chars
//
int M_StringWidth(const char *string)
{
    size_t             i;
    int             w = 0;
    int             c;
	
    for (i = 0;i < strlen(string);i++)
    {
#ifdef __PSP__
        if (M_PSPIsGlyph(string + i))
        {
            w += PSP_GLYPH_ADVANCE;
            i += 2;
            continue;
        }
#endif
	c = toupper(string[i]) - HU_FONTSTART;
	if (c < 0 || c >= HU_FONTSIZE)
	    w += 4;
	else
	    w += SHORT (hu_font[c]->width);
    }
		
    return w;
}



//
//      Find string height from hu_font chars
//
int M_StringHeight(const char* string)
{
    size_t             i;
    int             h;
    int             height = SHORT(hu_font[0]->height);
	
    h = height;
    for (i = 0;i < strlen(string);i++)
	if (string[i] == '\n')
	    h += height;
		
    return h;
}


//
//      Write a string using the hu_font
//
void
M_WriteText
( int		x,
  int		y,
  const char *string)
{
    int		w;
    const char *ch;
    int		c;
    int		cx;
    int		cy;
		

    ch = string;
    cx = x;
    cy = y;
	
    while(1)
    {
	c = *ch++;
	if (!c)
	    break;
	if (c == '\n')
	{
	    cx = x;
	    cy += 12;
	    continue;
	}
#ifdef __PSP__
        if (M_PSPIsGlyph(ch - 1))
        {
            M_PSPDrawGlyph(M_PSPGlyphKind(ch[0]), cx, cy);
            cx += PSP_GLYPH_ADVANCE;
            ch += 2;
            continue;
        }
#endif
		
	c = toupper(c) - HU_FONTSTART;
	if (c < 0 || c>= HU_FONTSIZE)
	{
	    cx += 4;
	    continue;
	}
		
	w = SHORT (hu_font[c]->width);
	if (cx+w > SCREENWIDTH)
	    break;
	V_DrawPatchDirect(cx, cy, hu_font[c]);
	cx+=w;
    }
}

// These keys evaluate to a "null" key in Vanilla Doom that allows weird
// jumping in the menus. Preserve this behavior for accuracy.

static boolean IsNullKey(int key)
{
    return key == KEY_PAUSE || key == KEY_CAPSLOCK
        || key == KEY_SCRLCK || key == KEY_NUMLOCK;
}

//
// CONTROL PANEL
//

//
// M_Responder
//
boolean M_Responder (event_t* ev)
{
    int             ch;
    int             key;
    int             i;
    static  int     mousewait = 0;
    static  int     mousey = 0;
    static  int     lasty = 0;
    static  int     mousex = 0;
    static  int     lastx = 0;
    int dir;

    // In testcontrols mode, none of the function keys should do anything
    // - the only key is escape to quit.

    if (testcontrols)
    {
        if (ev->type == ev_quit
         || (ev->type == ev_keydown
          && (ev->data1 == key_menu_activate || ev->data1 == key_menu_quit)))
        {
            I_Quit();
            return true;
        }

        return false;
    }

#ifdef __PSP__
    if (M_PSPControlsResponder(ev))
    {
        return true;
    }

    // The screenshot button, anywhere. No other control has its button, so
    // the press is only taken out of the event (it would open the menu
    // over the demos, which any new press does).
    if (ev->type == ev_joystick && joybscreenshot >= 0
     && joybscreenshot < 32
     && (ev->data7 & (1 << joybscreenshot)) != 0)
    {
        ev->data7 &= ~(1 << joybscreenshot);
        M_PSPScreenshot();
    }
#endif

    // "close" button pressed on window?
    if (ev->type == ev_quit)
    {
        // First click on close button = bring up quit confirm message.
        // Second click on close button = confirm quit

        if (menuactive && messageToPrint && messageRoutine == M_QuitResponse)
        {
            M_QuitResponse(key_menu_confirm);
        }
        else
        {
            S_StartSound(NULL,sfx_swtchn);
            M_QuitDOOM(0);
        }

        return true;
    }

    // key is the key pressed, ch is the actual character typed
  
    ch = 0;
    key = -1;
	
    if (ev->type == ev_joystick)
    {
        // Simulate key presses from joystick events to interact with the menu.

        if (menuactive)
        {
            if (JOY_GET_DPAD(ev->data6) != JOY_DIR_NONE)
            {
                dir = JOY_GET_DPAD(ev->data6);
            }
            else if (JOY_GET_LSTICK(ev->data6) != JOY_DIR_NONE)
            {
                dir = JOY_GET_LSTICK(ev->data6);
            }
            else
            {
                dir = JOY_GET_RSTICK(ev->data6);
            }

            if (dir & JOY_DIR_UP)
            {
                key = key_menu_up;
                joywait = I_GetTime() + 5;
            }
            else if (dir & JOY_DIR_DOWN)
            {
                key = key_menu_down;
                joywait = I_GetTime() + 5;
            }
            if (dir & JOY_DIR_LEFT)
            {
                key = key_menu_left;
                joywait = I_GetTime() + 5;
            }
            else if (dir & JOY_DIR_RIGHT)
            {
                key = key_menu_right;
                joywait = I_GetTime() + 5;
            }

#define JOY_BUTTON_MAPPED(x) ((x) >= 0)
#ifdef __PSP__
            // Buttons act once per press (data7: newly pressed), without
            // joywait; only the directions above repeat while held.
#define JOY_BUTTON_PRESSED(x) (JOY_BUTTON_MAPPED(x) && (ev->data7 & (1 << (x))) != 0)
#define JOY_BUTTON_WAIT()
#else
#define JOY_BUTTON_PRESSED(x) (JOY_BUTTON_MAPPED(x) && (ev->data1 & (1 << (x))) != 0)
#define JOY_BUTTON_WAIT() (joywait = I_GetTime() + 5)
#endif

#ifdef __PSP__
            // PSP convention: Cross confirms, Circle goes back.
#define MENU_JOYB_CONFIRM 0
#define MENU_JOYB_BACK    1
#define MENU_JOYB_RENAME  3     // Triangle, on the save list
#define MENU_JOYB_UNBIND  2     // Square, on the Controls page
#define MENU_JOYB_RESET   3     // Triangle, on the Controls page
#define MENU_JOYB_DELETE  2     // Square, on the save and load lists
#else
#define MENU_JOYB_CONFIRM joybfire
#define MENU_JOYB_BACK    joybuse
#endif

#ifdef __PSP__
            // Shareware Read This!: D-pad / stick right or R to the controls
            // page, left or L back to HELP2.
            if (psp_help_two_pages && !messageToPrint
             && (currentMenu == &ReadDef1 || currentMenu == &ReadDef2))
            {
                boolean next = (dir & JOY_DIR_RIGHT) != 0
                            || JOY_BUTTON_PRESSED(PSP_JOYB_R);
                boolean prev = (dir & JOY_DIR_LEFT) != 0
                            || JOY_BUTTON_PRESSED(PSP_JOYB_L);

                if (next && currentMenu == &ReadDef1)
                {
                    M_SetupNextMenu(&ReadDef2);
                    S_StartSound(NULL, sfx_pstop);
                    return true;
                }
                if (prev && currentMenu == &ReadDef2)
                {
                    M_SetupNextMenu(&ReadDef1);
                    S_StartSound(NULL, sfx_pstop);
                    return true;
                }
            }
            if (JOY_BUTTON_PRESSED(MENU_JOYB_RENAME) && currentMenu == &SaveDef
             && !messageToPrint && !saveStringEnter)
            {
                M_PSPRenameSave(itemOn);
                return true;
            }
            if (JOY_BUTTON_PRESSED(MENU_JOYB_DELETE)
             && (currentMenu == &SaveDef || currentMenu == &LoadDef)
             && !messageToPrint && !saveStringEnter)
            {
                M_PSPDeleteSave(itemOn);
                return true;
            }
            if (JOY_BUTTON_PRESSED(MENU_JOYB_UNBIND)
             && currentMenu == &PSPControlsDef && !messageToPrint)
            {
                M_PSPUnbind(itemOn);
                return true;
            }
            if (JOY_BUTTON_PRESSED(MENU_JOYB_RESET)
             && currentMenu == &PSPControlsDef && !messageToPrint)
            {
                S_StartSound(NULL, sfx_pistol);
                M_PSPResetControls();
                return true;
            }
#endif
            if (JOY_BUTTON_PRESSED(MENU_JOYB_CONFIRM))
            {
                // Simulate a 'Y' keypress when Doom show a Y/N dialog with Fire button.
                if (messageToPrint && messageNeedsInput)
                {
                    key = key_menu_confirm;
                }
                // Simulate pressing "Enter" when we are supplying a save slot name
                else if (saveStringEnter)
                {
                    key = KEY_ENTER;
                }
                else
                {
                    // if selecting a save slot via joypad, set a flag
                    if (currentMenu == &SaveDef)
                    {
                        joypadSave = true;
                    }
                    key = key_menu_forward;
                }
                JOY_BUTTON_WAIT();
            }
            if (JOY_BUTTON_PRESSED(MENU_JOYB_BACK))
            {
                // Simulate a 'N' keypress when Doom show a Y/N dialog with Use button.
                if (messageToPrint && messageNeedsInput)
                {
                    key = key_menu_abort;
                }
                // If user was entering a save name, back out
                else if (saveStringEnter)
                {
                    key = KEY_ESCAPE;
                }
                else
                {
                    key = key_menu_back;
                }
                JOY_BUTTON_WAIT();
            }
        }
        if (JOY_BUTTON_PRESSED(joybmenu))
        {
            key = key_menu_activate;
            JOY_BUTTON_WAIT();
        }
#ifdef __PSP__
        // Quick save / load buttons act as F6 / F9; the gamma buttons step
        // it up or down (all outside the menu).
        // Not on a button the automap is using (AM_PSPJoyMask).
#define PSP_FREE_PRESSED(b) (!menuactive && JOY_BUTTON_PRESSED(b) \
                             && !(AM_PSPJoyMask() & (1u << (b))))
        else if (PSP_FREE_PRESSED(joybquicksave))
        {
            key = key_menu_qsave;
        }
        else if (PSP_FREE_PRESSED(joybquickload))
        {
            key = key_menu_qload;
        }
        else if (PSP_FREE_PRESSED(joybgammaup))
        {
            M_PSPStepGamma(1);
            return true;
        }
        else if (PSP_FREE_PRESSED(joybgammadown))
        {
            M_PSPStepGamma(-1);
            return true;
        }
#endif
    }
    else
    {
	if (ev->type == ev_mouse && mousewait < I_GetTime() && menuactive)
	{
	    mousey += ev->data3;
	    if (mousey < lasty-30)
	    {
		key = key_menu_down;
		mousewait = I_GetTime() + 5;
		mousey = lasty -= 30;
	    }
	    else if (mousey > lasty+30)
	    {
		key = key_menu_up;
		mousewait = I_GetTime() + 5;
		mousey = lasty += 30;
	    }
		
	    mousex += ev->data2;
	    if (mousex < lastx-30)
	    {
		key = key_menu_left;
		mousewait = I_GetTime() + 5;
		mousex = lastx -= 30;
	    }
	    else if (mousex > lastx+30)
	    {
		key = key_menu_right;
		mousewait = I_GetTime() + 5;
		mousex = lastx += 30;
	    }
		
	    if (ev->data1&1)
	    {
		key = key_menu_forward;
		mousewait = I_GetTime() + 15;
	    }
			
	    if (ev->data1&2)
	    {
		key = key_menu_back;
		mousewait = I_GetTime() + 15;
	    }
	}
	else
	{
	    if (ev->type == ev_keydown)
	    {
		key = ev->data1;
		ch = ev->data2;
	    }
	}
    }
    
    if (key == -1)
	return false;

    // Save Game string input
    if (saveStringEnter)
    {
	switch(key)
	{
	  case KEY_BACKSPACE:
	    if (saveCharIndex > 0)
	    {
		saveCharIndex--;
		savegamestrings[saveSlot][saveCharIndex] = 0;
	    }
	    break;

          case KEY_ESCAPE:
            saveStringEnter = 0;
            I_StopTextInput();
            M_StringCopy(savegamestrings[saveSlot], saveOldString,
                         SAVESTRINGSIZE);
            break;

	  case KEY_ENTER:
	    saveStringEnter = 0;
            I_StopTextInput();
	    if (savegamestrings[saveSlot][0])
		M_DoSave(saveSlot);
	    break;

	  default:
            // Savegame name entry. This is complicated.
            // Vanilla has a bug where the shift key is ignored when entering
            // a savegame name. If vanilla_keyboard_mapping is on, we want
            // to emulate this bug by using ev->data1. But if it's turned off,
            // it implies the user doesn't care about Vanilla emulation:
            // instead, use ev->data3 which gives the fully-translated and
            // modified key input.

            if (ev->type != ev_keydown)
            {
                break;
            }
            if (vanilla_keyboard_mapping)
            {
                ch = ev->data1;
            }
            else
            {
                ch = ev->data3;
            }

            ch = toupper(ch);

            if (ch != ' '
             && (ch - HU_FONTSTART < 0 || ch - HU_FONTSTART >= HU_FONTSIZE))
            {
                break;
            }

	    if (ch >= 32 && ch <= 127 &&
		saveCharIndex < SAVESTRINGSIZE-1 &&
		M_StringWidth(savegamestrings[saveSlot]) <
		(SAVESTRINGSIZE-2)*8)
	    {
		savegamestrings[saveSlot][saveCharIndex++] = ch;
		savegamestrings[saveSlot][saveCharIndex] = 0;
	    }
	    break;
	}
	return true;
    }

    // Take care of any messages that need input
    if (messageToPrint)
    {
	if (messageNeedsInput)
        {
            if (key != ' ' && key != KEY_ESCAPE
             && key != key_menu_confirm && key != key_menu_abort)
            {
                return false;
            }
	}
#ifdef __PSP__
        // A held D-pad direction repeats as menu up/down/left/right, so the
        // D-pad button that opened a "press {X}" message (quick load with
        // no quick save slot) dismissed it at once. Directions never do.
        else if (key == key_menu_up || key == key_menu_down
              || key == key_menu_left || key == key_menu_right)
        {
            return true;
        }
#endif

	menuactive = messageLastMenuActive;
	messageToPrint = 0;
	if (messageRoutine)
	    messageRoutine(key);

#ifdef __PSP__
        // Circle on a "press {X}" message opened from the menu (such as
        // "you can't save if you aren't playing") goes back to the menu.
        if (psp_message_keeps_menu
         || (!messageNeedsInput && messageLastMenuActive
          && key == key_menu_back))
        {
            psp_message_keeps_menu = false;
            menuactive = true;
        }
        else
#endif
	menuactive = false;
	S_StartSound(NULL,sfx_swtchx);
	return true;
    }

    if ((devparm && key == key_menu_help) ||
        (key != 0 && key == key_menu_screenshot))
    {
	G_ScreenShot ();
	return true;
    }

    // F-Keys
    if (!menuactive)
    {
	if (key == key_menu_decscreen)      // Screen size down
        {
	    if (automapactive || chat_on)
		return false;
	    M_SizeDisplay(0);
	    S_StartSound(NULL,sfx_stnmov);
	    return true;
	}
        else if (key == key_menu_incscreen) // Screen size up
        {
	    if (automapactive || chat_on)
		return false;
	    M_SizeDisplay(1);
	    S_StartSound(NULL,sfx_stnmov);
	    return true;
	}
        else if (key == key_menu_help)     // Help key
        {
	    M_StartControlPanel ();

	    if (gameversion >= exe_ultimate)
	      currentMenu = &ReadDef2;
	    else
	      currentMenu = &ReadDef1;

	    itemOn = 0;
	    S_StartSound(NULL,sfx_swtchn);
	    return true;
	}
        else if (key == key_menu_save)     // Save
        {
	    M_StartControlPanel();
	    S_StartSound(NULL,sfx_swtchn);
	    M_SaveGame(0);
	    return true;
        }
        else if (key == key_menu_load)     // Load
        {
	    M_StartControlPanel();
	    S_StartSound(NULL,sfx_swtchn);
	    M_LoadGame(0);
	    return true;
        }
        else if (key == key_menu_volume)   // Sound Volume
        {
	    M_StartControlPanel ();
	    currentMenu = &SoundDef;
	    itemOn = sfx_vol;
	    S_StartSound(NULL,sfx_swtchn);
	    return true;
	}
        else if (key == key_menu_detail)   // Detail toggle
        {
	    M_ChangeDetail(0);
	    S_StartSound(NULL,sfx_swtchn);
	    return true;
        }
        else if (key == key_menu_qsave)    // Quicksave
        {
	    S_StartSound(NULL,sfx_swtchn);
	    M_QuickSave();
	    return true;
        }
        else if (key == key_menu_endgame)  // End game
        {
	    S_StartSound(NULL,sfx_swtchn);
	    M_EndGame(0);
	    return true;
        }
        else if (key == key_menu_messages) // Toggle messages
        {
	    M_ChangeMessages(0);
	    S_StartSound(NULL,sfx_swtchn);
	    return true;
        }
        else if (key == key_menu_qload)    // Quickload
        {
	    S_StartSound(NULL,sfx_swtchn);
	    M_QuickLoad();
	    return true;
        }
        else if (key == key_menu_quit)     // Quit DOOM
        {
	    S_StartSound(NULL,sfx_swtchn);
	    M_QuitDOOM(0);
	    return true;
        }
        else if (key == key_menu_gamma)    // gamma toggle
        {
#ifdef __PSP__
	    M_PSPStepGamma(0);
#else
	    usegamma++;
	    if (usegamma > 4)
		usegamma = 0;
	    players[consoleplayer].message = DEH_String(gammamsg[usegamma]);
            I_SetPalette (W_CacheLumpName (DEH_String("PLAYPAL"),PU_CACHE));
#endif
	    return true;
	}
    }

    // Pop-up menu?
    if (!menuactive)
    {
	if (key == key_menu_activate)
	{
	    M_StartControlPanel ();
	    S_StartSound(NULL,sfx_swtchn);
	    return true;
	}
	return false;
    }

    // Keys usable within menu

#ifdef __PSP__
    // The Controls and Cheats lists stop at their ends instead of wrapping round.
    if ((currentMenu == &PSPControlsDef || currentMenu == &PSPCheatsDef)
     && (key == key_menu_down || key == key_menu_up))
    {
        if (key == key_menu_down && itemOn < currentMenu->numitems - 1)
        {
            // Past headings (never the first or last row).
            do
            {
                ++itemOn;
            } while (currentMenu->menuitems[itemOn].status == -1);
            S_StartSound(NULL, sfx_pstop);
        }
        else if (key == key_menu_up && itemOn > 0)
        {
            // Past headings (never the first or last row).
            do
            {
                --itemOn;
            } while (currentMenu->menuitems[itemOn].status == -1);
            S_StartSound(NULL, sfx_pstop);
        }
        return true;
    }
#endif

    if (key == key_menu_down)
    {
        // Move down to next item

        do
	{
	    if (itemOn+1 > currentMenu->numitems-1)
		itemOn = 0;
	    else itemOn++;
	    S_StartSound(NULL,sfx_pstop);
	} while(currentMenu->menuitems[itemOn].status==-1);

	return true;
    }
    else if (key == key_menu_up)
    {
        // Move back up to previous item

	do
	{
	    if (!itemOn)
		itemOn = currentMenu->numitems-1;
	    else itemOn--;
	    S_StartSound(NULL,sfx_pstop);
	} while(currentMenu->menuitems[itemOn].status==-1);

	return true;
    }
    else if (key == key_menu_left)
    {
        // Slide slider left

	if (currentMenu->menuitems[itemOn].routine &&
	    currentMenu->menuitems[itemOn].status == 2)
	{
	    S_StartSound(NULL,sfx_stnmov);
	    currentMenu->menuitems[itemOn].routine(0);
	}
	return true;
    }
    else if (key == key_menu_right)
    {
        // Slide slider right

	if (currentMenu->menuitems[itemOn].routine &&
	    currentMenu->menuitems[itemOn].status == 2)
	{
	    S_StartSound(NULL,sfx_stnmov);
	    currentMenu->menuitems[itemOn].routine(1);
	}
	return true;
    }
    else if (key == key_menu_forward)
    {
        // Activate menu item

	if (currentMenu->menuitems[itemOn].routine &&
	    currentMenu->menuitems[itemOn].status)
	{
	    currentMenu->lastOn = itemOn;
	    if (currentMenu->menuitems[itemOn].status == 2)
	    {
#ifndef __PSP__
		// (On PSP, confirm leaves sliders alone: left/right move them.)
		currentMenu->menuitems[itemOn].routine(1);      // right arrow
		S_StartSound(NULL,sfx_stnmov);
#else
		// Except the Cheats page's level and song.
		if (currentMenu == &PSPCheatsDef)
		{
		    M_PSPCheatSelect(itemOn);
		    S_StartSound(NULL,sfx_pistol);
		}
#endif
	    }
	    else
	    {
		currentMenu->menuitems[itemOn].routine(itemOn);
		S_StartSound(NULL,sfx_pistol);
	    }
	}
	return true;
    }
    else if (key == key_menu_activate)
    {
        // Deactivate menu

	currentMenu->lastOn = itemOn;
	M_ClearMenus ();
	S_StartSound(NULL,sfx_swtchx);
	return true;
    }
    else if (key == key_menu_back)
    {
        // Go back to previous menu

	currentMenu->lastOn = itemOn;
#ifdef __PSP__
	// The save list opened by quick save (no slot picked yet) closes
	// completely instead of going back to the main menu.
	if (currentMenu == &SaveDef && quickSaveSlot == -2)
	{
	    quickSaveSlot = -1;
	    M_ClearMenus();
	    S_StartSound(NULL, sfx_swtchx);
	    return true;
	}
#endif
	if (currentMenu->prevMenu)
	{
	    currentMenu = currentMenu->prevMenu;
	    itemOn = currentMenu->lastOn;
	    S_StartSound(NULL,sfx_swtchn);
	}
#ifdef __PSP__
	// Circle on the top menu closes it (in a game or over the demos).
	else
	{
	    M_ClearMenus();
	    S_StartSound(NULL, sfx_swtchx);
	}
#endif
	return true;
    }

    // Keyboard shortcut?
    // Vanilla Doom has a weird behavior where it jumps to the scroll bars
    // when the certain keys are pressed, so emulate this.

    else if (ch != 0 || IsNullKey(key))
    {
	for (i = itemOn+1;i < currentMenu->numitems;i++)
        {
	    if (currentMenu->menuitems[i].alphaKey == ch)
	    {
		itemOn = i;
		S_StartSound(NULL,sfx_pstop);
		return true;
	    }
        }

	for (i = 0;i <= itemOn;i++)
        {
	    if (currentMenu->menuitems[i].alphaKey == ch)
	    {
		itemOn = i;
		S_StartSound(NULL,sfx_pstop);
		return true;
	    }
        }
    }

    return false;
}



//
// M_StartControlPanel
//
void M_StartControlPanel (void)
{
    // intro might call this repeatedly
    if (menuactive)
	return;
    
    menuactive = 1;
    currentMenu = &MainDef;         // JDC
    itemOn = currentMenu->lastOn;   // JDC
#ifdef __PSP__
    // A quick save slot pick left unfinished (the menu was closed) is over:
    // the save list opened from here is the normal one. M_QuickSave sets
    // -2 again after calling this.
    if (quickSaveSlot == -2)
    {
        quickSaveSlot = -1;
    }
#endif
}

// Display OPL debug messages - hack for GENMIDI development.

static void M_DrawOPLDev(void)
{
    char debug[1024];
    char *curr, *p;
    int line;

    I_OPL_DevMessages(debug, sizeof(debug));
    curr = debug;
    line = 0;

    for (;;)
    {
        p = strchr(curr, '\n');

        if (p != NULL)
        {
            *p = '\0';
        }

        M_WriteText(0, line * 8, curr);
        ++line;

        if (p == NULL)
        {
            break;
        }

        curr = p + 1;
    }
}

//
// M_Drawer
// Called after the view has been rendered,
// but before it has been blitted.
//
void M_Drawer (void)
{
    static short	x;
    static short	y;
    unsigned int	i;
    unsigned int	max;
    char		string[80];
    const char          *name;
    int			start;
#ifdef __PSP__
    int                 line;
#endif

    inhelpscreens = false;
    
    // Horiz. & Vertically center string and print it.
    if (messageToPrint)
    {
	start = 0;
	y = SCREENHEIGHT/2 - M_StringHeight(messageString) / 2;
#ifdef __PSP__
        if (psp_message_gap_line >= 0)
        {
            y -= PSP_MESSAGE_GAP / 2;
        }
        line = 0;
#endif
	while (messageString[start] != '\0')
	{
	    boolean foundnewline = false;

            for (i = 0; messageString[start + i] != '\0'; i++)
            {
                if (messageString[start + i] == '\n')
                {
                    M_StringCopy(string, messageString + start,
                                 sizeof(string));
                    if (i < sizeof(string))
                    {
                        string[i] = '\0';
                    }

                    foundnewline = true;
                    start += i + 1;
                    break;
                }
            }

            if (!foundnewline)
            {
                M_StringCopy(string, messageString + start, sizeof(string));
                start += strlen(string);
            }

	    x = SCREENWIDTH/2 - M_StringWidth(string) / 2;
	    M_WriteText(x, y, string);
	    y += SHORT(hu_font[0]->height);
#ifdef __PSP__
            if (line++ == psp_message_gap_line)
            {
                y += PSP_MESSAGE_GAP;
            }
#endif
	}

	return;
    }

    if (opldev)
    {
        M_DrawOPLDev();
    }

    if (!menuactive)
	return;

    if (currentMenu->routine)
	currentMenu->routine();         // call Draw routine
    
    // DRAW MENU
    x = currentMenu->x;
    y = currentMenu->y;
    max = currentMenu->numitems;

    for (i=0;i<max;i++)
    {
        name = DEH_String(currentMenu->menuitems[i].name);

	if (name[0] && W_CheckNumForName(name) > 0)
	{
	    V_DrawPatchDirect (x, y, W_CacheLumpName(name, PU_CACHE));
	}
	y += LINEHEIGHT;
    }

    
    // DRAW SKULL
    y = currentMenu->y - 5 + itemOn*LINEHEIGHT;
#ifdef __PSP__
    // Follow the lowered Options > Controls entry.
    if (currentMenu == &OptionsDef
     && itemOn == psp_controls - (psp_no_screensize ? 1 : 0))
    {
        y += PSP_CONTROLS_ENTRY_DROP
           - (psp_controls_patch != NULL ? PSP_FREEDOOM_CONTROLS_RAISE : 0);
    }
    if (currentMenu == &OptionsDef
     && itemOn == psp_alwaysrun - (psp_no_screensize ? 1 : 0))
    {
        y += PSP_CONTROLS_ENTRY_DROP
           - (psp_alwaysrun_patch != NULL ? PSP_RUN_RAISE : 0);
    }
    if (currentMenu == &OptionsDef && psp_no_screensize
     && itemOn == scrnsize)
    {
        y += PSP_CONTROLS_ENTRY_DROP
           - (psp_hud_patch != NULL ? PSP_FREEDOOM_CONTROLS_RAISE : 0);
    }
    if (currentMenu == &SoundDef && itemOn == psp_musictype)
    {
        y += PSP_CONTROLS_ENTRY_DROP
           - (psp_music_patch != NULL ? PSP_FREEDOOM_CONTROLS_RAISE : 0);
    }
    if (currentMenu == &SoundDef && itemOn == psp_mediaengine)
    {
        y += psp_me_patch != NULL ? PSP_CONTROLS_ENTRY_DROP
                                    - PSP_FREEDOOM_CONTROLS_RAISE
                                  : -2;     // on the smaller text
    }
    if (currentMenu == &OptionsDef
     && itemOn == psp_cheats - (psp_no_screensize ? 1 : 0))
    {
        y += PSP_CONTROLS_ENTRY_DROP
           - (psp_cheats_patch != NULL ? PSP_FREEDOOM_CONTROLS_RAISE : 0);
    }
#endif
#ifdef __PSP__
    if (currentMenu == &PSPControlsDef || currentMenu == &PSPCheatsDef)
    {
        x += PSP_LIST_SKULL_NUDGE;
    }
    // No skull on the Read This! pages (user, 2026-12-17).
    if (currentMenu != &ReadDef1 && currentMenu != &ReadDef2)
#endif
    V_DrawPatchDirect(x + SKULLXOFF, y,
		      W_CacheLumpName(DEH_String(skullName[whichSkull]),
				      PU_CACHE));
}


//
// M_ClearMenus
//
void M_ClearMenus (void)
{
    menuactive = 0;
    // if (!netgame && usergame && paused)
    //       sendpause = true;
}




//
// M_SetupNextMenu
//
void M_SetupNextMenu(menu_t *menudef)
{
    currentMenu = menudef;
    itemOn = currentMenu->lastOn;
}


//
// M_Ticker
//
void M_Ticker (void)
{
#ifdef __PSP__
    M_PSPUpdateSysButtons();

    // Slider changes are saved once the Controls page is left (a save to
    // the memory stick takes ~80 ms: saving every step stuttered).
    if (psp_config_dirty && (!menuactive || currentMenu != &PSPControlsDef))
    {
        psp_config_dirty = false;
        M_SaveDefaults();
    }
#endif
    if (--skullAnimCounter <= 0)
    {
	whichSkull ^= 1;
	skullAnimCounter = 8;
    }
}


//
// M_Init
//
void M_Init (void)
{
    currentMenu = &MainDef;
    menuactive = 0;
    itemOn = currentMenu->lastOn;
    whichSkull = 0;
    skullAnimCounter = 10;
    screenSize = screenblocks - 3;

#ifdef __PSP__
    if (psp_widescreen == 1 && psp_native_video)
    {
	int i;

	// "HUD" in place of "Screen Size", without the slider row below it.
	OptionsMenu[scrnsize].status = 1;
	OptionsMenu[scrnsize].name[0] = '\0';   // drawn in M_DrawOptions
	OptionsMenu[scrnsize].routine = M_PSPHud;
	OptionsMenu[scrnsize].alphaKey = 'h';
	for (i = option_empty1; i + 1 < opt_end; ++i)
	{
	    OptionsMenu[i] = OptionsMenu[i + 1];
	}
	OptionsDef.numitems = opt_end - 1;
	psp_no_screensize = true;
	if (psp_hud < 0 || psp_hud >= PSP_NUM_HUDS)
	{
	    psp_hud = PSP_HUD_CLASSIC;
	}
    }

    // The PSP-1000 always uses the Media Engine (user, 2026-12-23; only
    // psp_media_engine 0 in the config turns it off): no Media Engine row.
    if (PSPMe_Program() == 1)
    {
	SoundDef.numitems = psp_mediaengine;
    }
#endif
    messageToPrint = 0;
    messageString = NULL;
    messageLastMenuActive = menuactive;
    quickSaveSlot = -1;

    // Here we could catch other version dependencies,
    //  like HELP1/2, and four episodes.

    // The same hacks were used in the original Doom EXEs.

    if (gameversion >= exe_ultimate)
    {
        MainMenu[readthis].routine = M_ReadThis2;
        ReadDef2.prevMenu = NULL;
    }

    if (gameversion >= exe_final && gameversion <= exe_final2)
    {
        ReadDef2.routine = M_DrawReadThisCommercial;
    }

    if (gamemode == commercial)
    {
#ifndef __PSP__
        // On PSP Read This! stays: it shows the PSP controls in every game.
        MainMenu[readthis] = MainMenu[quitdoom];
        MainDef.numitems--;
        MainDef.y += 8;
#endif
        NewDef.prevMenu = &MainDef;
        ReadDef1.routine = M_DrawReadThisCommercial;
        ReadDef1.x = 330;
        ReadDef1.y = 165;
        ReadMenu1[rdthsempty1].routine = M_FinishReadThis;
    }

#ifdef __PSP__
    // Circle on any Read This! page goes back to the menu (Ultimate Doom
    // had no way back: its page's prevMenu was NULL).
    ReadDef1.prevMenu = &MainDef;
    ReadDef2.prevMenu = &MainDef;

    // Read This! is one page in every game, the PSP controls (M_DrawPSPHelp)
    // instead of the WAD's keyboard picture; Cross goes back to the menu as
    // Circle does. Both menus show it, so the F1 path (ReadDef1 or
    // ReadDef2) agrees with the menu entry. No skull on these pages (see
    // M_Drawer).
    MainMenu[readthis].routine = M_ReadThis2;
    ReadDef1.routine = M_DrawPSPHelp;
    ReadDef2.routine = M_DrawPSPHelp;
    ReadMenu1[rdthsempty1].routine = M_FinishReadThis;
    ReadMenu2[rdthsempty2].routine = M_FinishReadThis;
    ReadDef1.x = ReadDef2.x = 330;
    ReadDef1.y = ReadDef2.y = 175;

    // The shareware WAD's HELP2 (ordering information) stays as the first
    // page, before the controls; Cross on it goes on to the controls, as
    // in vanilla. M_Responder flips the pages with left / right and L / R.
    if (gamemode == shareware && W_CheckNumForName(DEH_String("HELP2")) >= 0)
    {
        psp_help_two_pages = true;
        MainMenu[readthis].routine = M_ReadThis;
        ReadDef1.routine = M_DrawReadThis1;
        ReadMenu1[rdthsempty1].routine = M_ReadThis2;
        ReadDef1.x = 280;       // vanilla's skull spot on this page
        ReadDef1.y = 185;
    }

    // The user's "Controls" (Options entry) and "CONTROLS" (page title)
    // pictures, at Doom's pixel size, as menu patches in this IWAD's
    // palette. NULL: the HUD font at 2x. Freedoom's menus use its own font:
    // its "Controls" picture is both the entry and the page title.
    // Freedoom's "Controls" and "Always Run" are drawn 0.908 wide to match
    // the size of Freedoom's menu font (the user's font generator differs).
    {
        boolean fd = gamevariant == freedoom;
        int xn = fd ? 908 : 1, xd = fd ? 1000 : 1;
        int yn = 1, yd = 1;

        psp_controls_patch =
            PSP_ArtPatchXY(fd ? "freedoom-big-controls"
                              : "doom-bigupper-controls", xn, xd, yn, yd,
                           W_CacheLumpName(DEH_String("PLAYPAL"), PU_CACHE),
                           PSP_TRANSPARENT_INDEX);
        psp_alwaysrun_patch =
            PSP_ArtPatchXY(fd ? "freedoom-big-always-run"
                              : "doom-bigupper-always-run", xn, xd, yn, yd,
                           W_CacheLumpName(DEH_String("PLAYPAL"), PU_CACHE),
                           PSP_TRANSPARENT_INDEX);
        psp_controls_title_patch =
            PSP_ArtPatchXY(fd ? "freedoom-big-controls"
                              : "doom-bigupper-controls_caps", xn, xd, yn, yd,
                           W_CacheLumpName(DEH_String("PLAYPAL"), PU_CACHE),
                           PSP_TRANSPARENT_INDEX);

        {
            const byte *pal = W_CacheLumpName(DEH_String("PLAYPAL"),
                                              PU_STATIC);
            static const struct
            {
                patch_t **patch;
                const char *doom, *freedoom;
            } art[] =
            {
                {&psp_sound_patch, "doom-bigupper-sound",
                                   "freedoom-big-sound"},
                {&psp_cheats_patch, "doom-bigupper-cheats",
                                    "freedoom-big-cheats"},
                {&psp_music_patch, "doom-bigupper-music",
                                   "freedoom-big-music"},
                {&psp_music_type_patch[PSP_MUSIC_MP3],
                    "doom-bigfont-mp3", "freedoom-big-mp3"},
                {&psp_music_type_patch[PSP_MUSIC_ULTRASOUND],
                    "doom-bigfont-gravis", "freedoom-big-gravis"},
                {&psp_music_type_patch[PSP_MUSIC_ADLIB],
                    "doom-bigfont-adlib", "freedoom-big-adlib"},
                {&psp_hud_patch, "doom-bigupper-hud", "freedoom-big-hud"},
                {&psp_hud_choice_patch[PSP_HUD_CLASSIC],
                    "doom-bigupper-classic", "freedoom-big-classic"},
                {&psp_hud_choice_patch[PSP_HUD_MINIMAL1],
                    "doom-bigupper-minimal-1", "freedoom-big-minimal-1"},
                {&psp_hud_choice_patch[PSP_HUD_MINIMAL2],
                    "doom-bigupper-minimal-2", "freedoom-big-minimal-2"},
                {&psp_hud_choice_patch[PSP_HUD_OFF],
                    "doom-bigupper-off", "freedoom-big-off"},
                {&psp_me_patch, "doom-bigupper-media-engine",
                                "freedoom-big-media-engine"},
                {&psp_me_trial_patch, "doom-bigupper-trial",
                                      "freedoom-big-trial"},
            };
            int i;

            for (i = 0; i < arrlen(art); ++i)
            {
                *art[i].patch = PSP_ArtPatchXY(fd ? art[i].freedoom
                                                  : art[i].doom,
                                               xn, xd, yn, yd, pal,
                                               PSP_TRANSPARENT_INDEX);
            }
            W_ReleaseLumpName(DEH_String("PLAYPAL"));
            if (psp_sound_patch != NULL)
            {
                OptionsMenu[soundvol - (psp_no_screensize ? 1 : 0)].name[0]
                    = '\0';
            }
        }

        // Read This! is titled CONTROLS in Doom, READ THIS! in Freedoom.
        psp_help_title_patch = psp_controls_title_patch;
        if (fd)
        {
            patch_t *p = PSP_ArtPatch("freedoom-big-read-this", 1, 1,
                                      W_CacheLumpName(DEH_String("PLAYPAL"),
                                                      PU_CACHE),
                                      PSP_TRANSPARENT_INDEX);

            if (p != NULL)
            {
                psp_help_title_patch = p;
            }
        }
    }
#endif

    // Versions of doom.exe before the Ultimate Doom release only had
    // three episodes; if we're emulating one of those then don't try
    // to show episode four. If we are, then do show episode four
    // (should crash if missing).
    if (gameversion < exe_ultimate)
    {
        EpiDef.numitems--;
    }
    // chex.exe shows only one episode.
    else if (gameversion == exe_chex)
    {
        EpiDef.numitems = 1;
    }

    opldev = M_CheckParm("-opldev") > 0;
}

