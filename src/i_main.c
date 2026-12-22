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
//	Main program, simply calls D_DoomMain high level loop.
//

#include "config.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#ifdef __PSP__
// We supply main() and the module header ourselves (psp/psp_platform.c).
#define SDL_MAIN_HANDLED
#include "psp_launcher.h"
#include "psp_platform.h"
#endif

#include "SDL.h"

#include "doomtype.h"
#include "i_system.h"
#include "m_argv.h"
#include "m_misc.h"


//
// D_DoomMain()
// Not a globally visible function, just included for source reference,
// calls all startup code, parses command line options.
//

void D_DoomMain (void);

int main(int argc, char **argv)
{
#ifdef __PSP__
    PSP_Init(argc, argv);
    SDL_SetMainReady();
#endif

    // save arguments

    myargc = argc;
    myargv = malloc(argc * sizeof(char *));
    assert(myargv != NULL);

    for (int i = 0; i < argc; i++)
    {
        myargv[i] = M_StringDuplicate(argv[i]);
    }

#ifdef __PSP__
    // The game picker: its choice becomes "-iwad <file>", plus
    // "-merge <pwad> -dehlump" for a PWAD from its custom WAD list, and
    // "-deh <patch>" if there is a <pwad name>.deh or .bex beside it.
    // -merge is -file for WADs without sprites and flats of their own.
    if (!M_ParmExists("-iwad"))
    {
        const char *iwad = PSP_ChooseGame();

        if (iwad != NULL)
        {
            const char *pwad = PSP_ChosenPwad();

            myargv = realloc(myargv, (myargc + 7) * sizeof(char *));
            assert(myargv != NULL);
            myargv[myargc++] = M_StringDuplicate("-iwad");
            myargv[myargc++] = M_StringDuplicate(iwad);
            if (pwad != NULL)
            {
                static const char *const exts[] = { ".deh", ".bex" };

                myargv[myargc++] = M_StringDuplicate("-merge");
                myargv[myargc++] = M_StringDuplicate(pwad);
                myargv[myargc++] = M_StringDuplicate("-dehlump");
                for (int i = 0; i < arrlen(exts); ++i)
                {
                    char *patch = M_StringDuplicate(pwad);

                    // (The list only has names that end in .wad.)
                    memcpy(patch + strlen(patch) - 4, exts[i], 4);
                    if (M_FileExists(patch))
                    {
                        myargv[myargc++] = M_StringDuplicate("-deh");
                        myargv[myargc++] = patch;
                        break;
                    }
                    free(patch);
                }
            }
        }
    }
#endif

    //!
    // Print the program version and exit.
    //
    if (M_ParmExists("-version") || M_ParmExists("--version")) {
        puts(PACKAGE_STRING);
        exit(0);
    }

#if defined(_WIN32)
    // compose a proper command line from loose file paths passed as arguments
    // to allow for loading WADs and DEHACKED patches by drag-and-drop
    M_AddLooseFiles();
#endif

    M_FindResponseFile();
    M_SetExeDir();

    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");

    // start doom

    D_DoomMain ();

    return 0;
}

