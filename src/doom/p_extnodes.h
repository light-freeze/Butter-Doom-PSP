//
// This program is free software; you can redistribute it and/or
// modify it under the terms of the GNU General Public License
// as published by the Free Software Foundation; either version 2
// of the License, or (at your option) any later version.
//
// DoomPSP: map data beyond vanilla's formats. See p_extnodes.c.
//

#ifndef __P_EXTNODES__
#define __P_EXTNODES__

#ifdef __PSP__

// Loads the map's subsectors, nodes and segs if they are in one of the
// formats for large maps; false if they are in Doom's own.
boolean P_LoadExtendedNodes(int maplump);

// Makes the map's blockmap from its lines.
void P_CreateBlockMap(void);

// Whether a REJECT lump has any bit set.
boolean P_RejectUsed(int lump);

#endif

#endif
