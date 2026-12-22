//
// Copyright(C) 1993-1996 Id Software, Inc.
// Copyright(C) 1999 id Software, Chi Hoang, Lee Killough, Jim Flynn,
//              Rand Phares, Ty Halderman
// Copyright(C) 2015-2018 Fabian Greffrath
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
// DoomPSP: map data beyond vanilla's formats, after Crispy Doom's
// p_extnodes.c and p_blockmap.c (from PrBoom+ and MBF):
//  - nodes for maps with more than 32767 segs: DeePBSP's, and ZDBSP's as
//    XNOD, or XGLN/XGL2/XGL3 (GL nodes), plain or compressed;
//  - a blockmap made here if the map has none or one that is too large.
//
// The numbers in these lumps aren't aligned, which the PSP's CPU can't load
// directly: they are read byte by byte.
//

#ifdef __PSP__

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "doomdef.h"
#include "doomstat.h"
#include "i_system.h"
#include "p_local.h"
#include "r_state.h"
#include "w_wad.h"
#include "z_zone.h"

#include "p_extnodes.h"

sector_t *GetSectorAtNullAddress(void);

// The lump being read. ZDBSP's are megabytes for a large map, too much beside
// the segs made from them: they go through a window, from the WAD or, if
// packed, through zlib from the (much smaller) cached lump.
static const byte *data_p, *data_end;
static byte window[8192];
static enum { IN_MEMORY, IN_WAD, PACKED } source;
static int source_lump;
static int source_pos;                  // where in the data data_end is
static byte *packed_data;
static z_stream unpacker;

static void OpenPacked(void)
{
    memset(&unpacker, 0, sizeof(unpacker));
    unpacker.next_in = packed_data + 4;
    unpacker.avail_in = W_LumpLength(source_lump) - 4;
    if (inflateInit(&unpacker) != Z_OK)
    {
        I_Error("P_LoadExtendedNodes: no memory to unpack the nodes");
    }
}

static int Fill(byte *to, int size)
{
    lumpinfo_t *info = lumpinfo[source_lump];

    if (source == IN_WAD)
    {
        if (size > info->size - source_pos)
        {
            size = info->size - source_pos;
        }
        return size > 0 ? (int) W_Read(info->wad_file,
                                       info->position + source_pos, to, size)
                        : 0;
    }

    unpacker.next_out = to;
    unpacker.avail_out = size;
    while (unpacker.avail_out > 0
        && inflate(&unpacker, Z_NO_FLUSH) == Z_OK)
    {
    }
    return size - unpacker.avail_out;
}

// Makes sure that the next size bytes are at data_p.
static void Need(size_t size)
{
    size_t left = data_end - data_p;

    if (left < size && source != IN_MEMORY)
    {
        int got;

        memmove(window, data_p, left);
        got = Fill(window + left, sizeof(window) - left);
        source_pos += got;
        data_p = window;
        data_end = window + left + got;
        left += got;
    }
    if (left < size)
    {
        I_Error("P_LoadExtendedNodes: the map's nodes are cut off");
    }
}

static int Tell(void)
{
    return source_pos - (data_end - data_p);
}

// Back to a place Tell gave.
static void GoBack(int pos)
{
    data_p = data_end = window;
    source_pos = pos;
    if (source == PACKED)
    {
        inflateEnd(&unpacker);
        OpenPacked();
        while (pos > 0)
        {
            int got = Fill(window, pos < (int) sizeof(window)
                                   ? pos : (int) sizeof(window));

            if (got <= 0)
            {
                I_Error("P_LoadExtendedNodes: the packed nodes are damaged");
            }
            pos -= got;
        }
    }
}

static int Read8(void)
{
    return *data_p++;
}

static int Read16(void)
{
    int v = data_p[0] | (data_p[1] << 8);

    data_p += 2;
    return (short) v;
}

static int Read32(void)
{
    unsigned int v = data_p[0] | (data_p[1] << 8) | (data_p[2] << 16)
                   | ((unsigned int) data_p[3] << 24);

    data_p += 4;
    return (int) v;
}

// A count of things that take size bytes each, which must be there.
static int ReadCount(size_t size)
{
    int count;

    Need(4);
    count = Read32();
    if (count < 0 || (size_t) count > (64 << 20) / size)
    {
        I_Error("P_LoadExtendedNodes: the map's nodes are cut off");
    }
    return count;
}

static vertex_t *Vertex(int i)
{
    if ((unsigned int) i >= (unsigned int) numvertexes)
    {
        I_Error("P_LoadExtendedNodes: no vertex %d in the map", i);
    }
    return &vertexes[i];
}

// Sets the seg's line, side and sectors. Its vertexes are already there.
static void SetSegLine(seg_t *seg, unsigned int linedef, int side)
{
    line_t *line;
    int back;
    float dx, dy;
    const vertex_t *from;

    if (linedef >= (unsigned int) numlines)
    {
        I_Error("P_LoadExtendedNodes: no linedef %u in the map", linedef);
    }
    side = side != 0;
    line = &lines[linedef];
    if (line->sidenum[side] >= numsides)
    {
        I_Error("P_LoadExtendedNodes: linedef %u has no side %d", linedef,
                side);
    }

    seg->linedef = line;
    seg->sidedef = &sides[line->sidenum[side]];
    seg->frontsector = seg->sidedef->sector;
    seg->backsector = NULL;
    if (line->flags & ML_TWOSIDED)
    {
        back = line->sidenum[side ^ 1];
        seg->backsector = back < numsides ? sides[back].sector
                                          : GetSectorAtNullAddress();
    }

    // How far along the line the seg starts.
    from = side ? line->v2 : line->v1;
    dx = (float) seg->v1->x - from->x;
    dy = (float) seg->v1->y - from->y;
    dx = sqrtf(dx * dx + dy * dy);
    seg->offset = dx < 2147483000.0f ? (fixed_t) dx : 0;
}

static void ReadNodes(boolean fixed)
{
    int i, j, k;

    int size = fixed ? 40 : 32;

    numnodes = ReadCount(size);
    nodes = Z_Malloc(numnodes * sizeof(node_t), PU_LEVEL, 0);
    for (i = 0; i < numnodes; ++i)
    {
        node_t *no = &nodes[i];

        Need(size);
        no->x = fixed ? Read32() : Read16() * FRACUNIT;
        no->y = fixed ? Read32() : Read16() * FRACUNIT;
        no->dx = fixed ? Read32() : Read16() * FRACUNIT;
        no->dy = fixed ? Read32() : Read16() * FRACUNIT;
        for (j = 0; j < 2; ++j)
        {
            for (k = 0; k < 4; ++k)
            {
                no->bbox[j][k] = Read16() * FRACUNIT;
            }
        }
        for (j = 0; j < 2; ++j)
        {
            no->children[j] = Read32();
        }
    }
}

// Every number the renderer will follow without a check.
static void CheckNodes(void)
{
    int i, j;

    for (i = 0; i < numsubsectors; ++i)
    {
        if (subsectors[i].numlines < 1 || subsectors[i].firstline < 0
         || subsectors[i].firstline > numsegs - subsectors[i].numlines)
        {
            I_Error("P_LoadExtendedNodes: subsector %d is damaged", i);
        }
    }
    for (i = 0; i < numnodes; ++i)
    {
        for (j = 0; j < 2; ++j)
        {
            unsigned int c = nodes[i].children[j];
            unsigned int max = c & NF_SUBSECTOR ? numsubsectors : numnodes;

            if ((c & ~NF_SUBSECTOR) >= max)
            {
                I_Error("P_LoadExtendedNodes: node %d is damaged", i);
            }
        }
    }
}

//
// DeePBSP: Doom's three lumps with larger numbers
//
static void LoadDeePBSP(int maplump)
{
    int i, j, k;

    source = IN_MEMORY;
    data_p = W_CacheLumpNum(maplump + ML_SSECTORS, PU_STATIC);
    numsubsectors = W_LumpLength(maplump + ML_SSECTORS) / 6;
    subsectors = Z_Malloc(numsubsectors * sizeof(subsector_t), PU_LEVEL, 0);
    memset(subsectors, 0, numsubsectors * sizeof(subsector_t));
    for (i = 0; i < numsubsectors; ++i)
    {
        subsectors[i].numlines = Read16() & 0xffff;
        subsectors[i].firstline = Read32();
    }
    W_ReleaseLumpNum(maplump + ML_SSECTORS);

    data_p = W_CacheLumpNum(maplump + ML_NODES, PU_STATIC);
    data_p += 8;                        // "xNd4\0\0\0\0"
    numnodes = (W_LumpLength(maplump + ML_NODES) - 8) / 32;
    nodes = Z_Malloc(numnodes * sizeof(node_t), PU_LEVEL, 0);
    for (i = 0; i < numnodes; ++i)
    {
        nodes[i].x = Read16() * FRACUNIT;
        nodes[i].y = Read16() * FRACUNIT;
        nodes[i].dx = Read16() * FRACUNIT;
        nodes[i].dy = Read16() * FRACUNIT;
        for (j = 0; j < 2; ++j)
        {
            for (k = 0; k < 4; ++k)
            {
                nodes[i].bbox[j][k] = Read16() * FRACUNIT;
            }
        }
        nodes[i].children[0] = Read32();
        nodes[i].children[1] = Read32();
    }
    W_ReleaseLumpNum(maplump + ML_NODES);

    data_p = W_CacheLumpNum(maplump + ML_SEGS, PU_STATIC);
    numsegs = W_LumpLength(maplump + ML_SEGS) / 16;
    segs = Z_Malloc(numsegs * sizeof(seg_t), PU_LEVEL, 0);
    memset(segs, 0, numsegs * sizeof(seg_t));
    for (i = 0; i < numsegs; ++i)
    {
        unsigned int linedef;

        segs[i].v1 = Vertex(Read32());
        segs[i].v2 = Vertex(Read32());
        segs[i].angle = (angle_t) (Read16() & 0xffff) << FRACBITS;
        linedef = Read16() & 0xffff;
        SetSegLine(&segs[i], linedef, Read16());
        segs[i].offset = Read16() * FRACUNIT;
    }
    W_ReleaseLumpNum(maplump + ML_SEGS);
}

//
// ZDBSP: everything in one lump
//

static void ReadVertexes(void)
{
    int original, added, i;
    vertex_t *all;

    Need(4);
    original = Read32();
    added = ReadCount(8);
    if (original < 0 || original > numvertexes)
    {
        I_Error("P_LoadExtendedNodes: the nodes are for another map");
    }

    all = Z_Malloc((original + added) * sizeof(vertex_t), PU_LEVEL, 0);
    memcpy(all, vertexes, original * sizeof(vertex_t));
    for (i = original; i < original + added; ++i)
    {
        Need(8);
        all[i].x = Read32();
        all[i].y = Read32();
    }
    for (i = 0; i < numlines; ++i)
    {
        int v1 = lines[i].v1 - vertexes, v2 = lines[i].v2 - vertexes;

        if (v1 >= original || v2 >= original)
        {
            I_Error("P_LoadExtendedNodes: the nodes are for another map");
        }
        lines[i].v1 = &all[v1];
        lines[i].v2 = &all[v2];
    }
    Z_Free(vertexes);
    vertexes = all;
    numvertexes = original + added;
}

// format: 'N' for XNOD, else the last character of XGLN, XGL2 or XGL3.
static void LoadZDBSP(int lump, boolean gl, char format, boolean packed)
{
    int first, i, j;
    int seg_size = gl && format != 'N' ? 13 : 11;

    data_p = data_end = window;
    source_lump = lump;
    source_pos = 0;
    if (packed)
    {
        source = PACKED;
        packed_data = W_CacheLumpNum(lump, PU_STATIC);
        OpenPacked();
    }
    else
    {
        source = IN_WAD;
        source_pos = 4;
    }

    ReadVertexes();

    numsubsectors = ReadCount(4);
    subsectors = Z_Malloc(numsubsectors * sizeof(subsector_t), PU_LEVEL, 0);
    memset(subsectors, 0, numsubsectors * sizeof(subsector_t));
    for (i = 0, first = 0; i < numsubsectors; ++i)
    {
        subsectors[i].firstline = first;
        Need(4);
        subsectors[i].numlines = Read32();
        first += subsectors[i].numlines;
    }

    numsegs = ReadCount(seg_size);
    segs = Z_Malloc(numsegs * sizeof(seg_t), PU_LEVEL, 0);
    memset(segs, 0, numsegs * sizeof(seg_t));
    if (first != numsegs)
    {
        I_Error("P_LoadExtendedNodes: %d segs in the map, not %d", numsegs,
                first);
    }

    // First only the vertexes, as a GL seg ends where the next one starts.
    {
        int start = Tell();
        int pass;

        for (pass = 0; pass < 2; ++pass)
        {
            if (pass == 1)
            {
                GoBack(start);
            }
            for (i = 0; i < numsubsectors; ++i)
            {
                int count = subsectors[i].numlines;

                if (count < 1 || count > numsegs - subsectors[i].firstline)
                {
                    I_Error("P_LoadExtendedNodes: subsector %d is damaged",
                            i);
                }
                for (j = 0; j < count; ++j)
                {
                    seg_t *sub = &segs[subsectors[i].firstline];
                    seg_t *seg = &sub[j];
                    unsigned int linedef;
                    int a, b, side;

                    Need(seg_size);
                    a = Read32();
                    b = Read32();
                    if (gl && format != 'N')
                    {
                        linedef = Read32();
                    }
                    else
                    {
                        linedef = Read16() & 0xffff;
                        if (gl && linedef == 0xffff)
                        {
                            linedef = 0xffffffff;
                        }
                    }
                    side = Read8();

                    if (pass == 0)
                    {
                        seg->v1 = Vertex(a);
                        if (!gl)
                        {
                            seg->v2 = Vertex(b);
                        }
                        else
                        {
                            sub[j == 0 ? count - 1 : j - 1].v2 = seg->v1;
                        }
                    }
                    else if (!gl || linedef != 0xffffffff)
                    {
                        SetSegLine(seg, linedef, side);
                        seg->angle = R_PointToAngle2(seg->v1->x, seg->v1->y,
                                                     seg->v2->x, seg->v2->y);
                    }
                    // else a side that isn't a wall: no line, never drawn
                }
            }
        }
    }

    ReadNodes(gl && format == '3');

    if (packed)
    {
        inflateEnd(&unpacker);
        W_ReleaseLumpNum(lump);
    }
}

static void ReadId(int lump, char *id)
{
    memset(id, 0, 8);
    if (W_LumpLength(lump) >= 8)
    {
        memcpy(id, W_CacheLumpNum(lump, PU_STATIC), 8);
        W_ReleaseLumpNum(lump);
    }
}

boolean P_LoadExtendedNodes(int maplump)
{
    char id[8];

    ReadId(maplump + ML_SSECTORS, id);
    if ((id[0] == 'X' || id[0] == 'Z') && id[1] == 'G' && id[2] == 'L'
     && (id[3] == 'N' || id[3] == '2' || id[3] == '3'))
    {
        LoadZDBSP(maplump + ML_SSECTORS, true, id[3], id[0] == 'Z');
        CheckNodes();
        return true;
    }

    ReadId(maplump + ML_NODES, id);
    if (memcmp(id + 1, "NOD", 3) == 0 && (id[0] == 'X' || id[0] == 'Z'))
    {
        LoadZDBSP(maplump + ML_NODES, false, 'N', id[0] == 'Z');
        CheckNodes();
        return true;
    }
    if (memcmp(id, "xNd4\0\0\0\0", 8) == 0)
    {
        LoadDeePBSP(maplump);
        CheckNodes();
        return true;
    }

    return false;
}

//
// P_CreateBlockMap
// MBF's: each line goes into every block it passes through. Two passes, one
// to count, so that it needs no more memory than the result and one number
// a block.
//
void P_CreateBlockMap(void)
{
    int minx = INT_MAX, miny = INT_MAX, maxx = INT_MIN, maxy = INT_MIN;
    int i, pass, total, size, *fill = NULL;

    for (i = 0; i < numvertexes; ++i)
    {
        int x = vertexes[i].x >> FRACBITS, y = vertexes[i].y >> FRACBITS;

        minx = x < minx ? x : minx;
        maxx = x > maxx ? x : maxx;
        miny = y < miny ? y : miny;
        maxy = y > maxy ? y : maxy;
    }

    bmaporgx = minx * FRACUNIT;
    bmaporgy = miny * FRACUNIT;
    bmapwidth = ((maxx - minx) >> 7) + 1;
    bmapheight = ((maxy - miny) >> 7) + 1;
    total = bmapwidth * bmapheight;

    fill = Z_Malloc(total * sizeof(*fill), PU_STATIC, NULL);
    memset(fill, 0, total * sizeof(*fill));

    for (pass = 0; pass < 2; ++pass)
    {
        // The last line first, as MBF's lists have it.
        for (i = numlines - 1; i >= 0; --i)
        {
            int x = (lines[i].v1->x >> FRACBITS) - minx;
            int y = (lines[i].v1->y >> FRACBITS) - miny;
            int adx = lines[i].dx >> FRACBITS, ady = lines[i].dy >> FRACBITS;
            int dx = adx < 0 ? -1 : 1, dy = ady < 0 ? -1 : 1;
            int b = (y >> 7) * bmapwidth + (x >> 7);
            int bend = (((lines[i].v2->y >> FRACBITS) - miny) >> 7)
                     * bmapwidth
                     + (((lines[i].v2->x >> FRACBITS) - minx) >> 7);
            long long diff;

            // Whether to cross a block's side in y (> 0) or x (< 0) first.
            if (adx == 0)
            {
                diff = 1;
            }
            else if (ady == 0)
            {
                diff = -1;
            }
            else
            {
                adx = abs(adx);
                ady = abs(ady);
                diff = (long long) (((x >> 7) << 7) + (dx > 0 ? 127 : 0) - x)
                       * ady * dx
                     - (long long) (((y >> 7) << 7) + (dy > 0 ? 127 : 0) - y)
                       * adx * dy;
            }

            while (b >= 0 && b < total)
            {
                if (pass == 0)
                {
                    ++fill[b];
                }
                else
                {
                    blockmaplump[fill[b]++] = i;
                }
                if (b == bend)
                {
                    break;
                }
                if (diff < 0)
                {
                    diff += (long long) abs(ady) << 7;
                    b += dx;
                }
                else
                {
                    diff -= (long long) abs(adx) << 7;
                    b += dy * bmapwidth;
                }
            }
        }

        if (pass == 0)
        {
            // 4 numbers of header, an offset for each block, an empty list
            // for all blocks without lines, then the lists: 0, the lines, -1.
            size = 4 + total + 2;
            for (i = 0; i < total; ++i)
            {
                size += fill[i] ? fill[i] + 2 : 0;
            }
            blockmaplump = Z_Malloc(size * sizeof(*blockmaplump), PU_LEVEL,
                                    NULL);
            memset(blockmaplump, 0, 4 * sizeof(*blockmaplump));
            size = 4 + total;
            blockmaplump[size++] = 0;
            blockmaplump[size++] = -1;
            for (i = 0; i < total; ++i)
            {
                if (fill[i] == 0)
                {
                    blockmaplump[4 + i] = 4 + total;
                }
                else
                {
                    blockmaplump[4 + i] = size;
                    blockmaplump[size] = 0;
                    size += fill[i] + 2;
                    blockmaplump[size - 1] = -1;
                    fill[i] = blockmaplump[4 + i] + 1;
                }
            }
        }
    }

    Z_Free(fill);
    blockmap = blockmaplump + 4;
}

boolean P_RejectUsed(int lump)
{
    lumpinfo_t *info = lumpinfo[lump];
    static byte part[4096];
    int pos, i;

    for (pos = 0; pos < info->size; pos += sizeof(part))
    {
        int len = info->size - pos;

        len = len > (int) sizeof(part) ? (int) sizeof(part) : len;
        if (W_Read(info->wad_file, info->position + pos, part, len) < len)
        {
            return true;
        }
        for (i = 0; i < len; ++i)
        {
            if (part[i] != 0)
            {
                return true;
            }
        }
    }
    return false;
}

#endif
