//
// DoomPSP game picker: the list shown at launch to choose Doom, Doom II or
// one of the Final Doom games, and the per-game folders that follow from
// the choice.
//

#ifndef PSP_LAUNCHER_H
#define PSP_LAUNCHER_H

#ifdef __PSP__

// Show the picker (debug screen text list) and return the chosen IWAD's
// file name ("doom2.wad"), or NULL if none of the IWADs is present (the
// engine then reports the missing IWAD as usual). Call before the engine
// starts, after PSP_Init (which has changed into the EBOOT folder).
const char *PSP_ChooseGame(void);

// Set once the IWAD is identified, from the save game IWAD name
// ("doom2.wad"): the game's folder name ("doom2") for saves/<name>/ and
// music/<name>/.
void PSP_SetGameName(const char *iwadname);

// "doom", "doom2", "tnt", "plutonia"... or NULL before PSP_SetGameName.
const char *PSP_GameName(void);

// Doom saves made before per-game folders were in the EBOOT folder: move
// them into savedir (Doom only; files already there are kept).
void PSP_MoveOldSaves(const char *savedir);

#endif // __PSP__

#endif // PSP_LAUNCHER_H
