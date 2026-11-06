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
//	WAD I/O functions.
//

#include <stdio.h>

#ifdef __PSP__
#include "SDL.h"
#include "doomtype.h"
#endif

#include "m_misc.h"
#include "w_file.h"
#include "z_zone.h"

typedef struct
{
    wad_file_t wad;
    FILE *fstream;
} stdc_wad_file_t;


static wad_file_t *W_StdC_OpenFile(const char *path)
{
    stdc_wad_file_t *result;
    FILE *fstream;

    fstream = M_fopen(path, "rb");

    if (fstream == NULL)
    {
        return NULL;
    }

    // Create a new stdc_wad_file_t to hold the file handle.

    result = Z_Malloc(sizeof(stdc_wad_file_t), PU_STATIC, 0);
    result->wad.file_class = &stdc_wad_file;
    result->wad.mapped = NULL;
    result->wad.length = M_FileLength(fstream);
    result->wad.path = M_StringDuplicate(path);
    result->fstream = fstream;

    return &result->wad;
}

static void W_StdC_CloseFile(wad_file_t *wad)
{
    stdc_wad_file_t *stdc_wad;

    stdc_wad = (stdc_wad_file_t *) wad;

#ifdef __PSP__
    if (stdc_wad->fstream != NULL)  // NULL after a failed reopen
#endif
    fclose(stdc_wad->fstream);
    Z_Free(stdc_wad);
}

// Read data from the specified position in the file into the 
// provided buffer.  Returns the number of bytes read.

size_t W_StdC_Read(wad_file_t *wad, unsigned int offset,
                   void *buffer, size_t buffer_len)
{
    stdc_wad_file_t *stdc_wad;
    size_t result;

    stdc_wad = (stdc_wad_file_t *) wad;

    // Jump to the specified position in the file.

#ifdef __PSP__
    if (stdc_wad->fstream != NULL)
#endif
    fseek(stdc_wad->fstream, offset, SEEK_SET);

    // Read into the buffer.

#ifdef __PSP__
    if (stdc_wad->fstream == NULL)
    {
        result = 0;
    }
    else
#endif
    result = fread(buffer, 1, buffer_len, stdc_wad->fstream);

#ifdef __PSP__
    // A suspend (power switch) cuts memory stick reads short, and a file
    // opened before it may be unreadable after it: wait for the memory
    // stick, reopen the file and read the rest (up to ~5 s).
    {
        int tries;

        for (tries = 0; result < buffer_len && tries < 50; ++tries)
        {
            if (tries == 0)
            {
                printf("W_StdC_Read: %s: read %u of %u at %u, reopening\n",
                       wad->path, (unsigned int) result,
                       (unsigned int) buffer_len, offset);
            }

            SDL_Delay(100);

            if (stdc_wad->fstream != NULL)
            {
                fclose(stdc_wad->fstream);
            }
            stdc_wad->fstream = M_fopen(wad->path, "rb");
            if (stdc_wad->fstream == NULL)
            {
                continue;
            }

            fseek(stdc_wad->fstream, offset + result, SEEK_SET);
            result += fread((byte *) buffer + result, 1, buffer_len - result,
                            stdc_wad->fstream);
        }

        if (tries > 0)
        {
            printf("W_StdC_Read: %s after %d retries\n",
                   result == buffer_len ? "recovered" : "gave up", tries);
        }
    }
#endif

    return result;
}


wad_file_class_t stdc_wad_file = 
{
    W_StdC_OpenFile,
    W_StdC_CloseFile,
    W_StdC_Read,
};


