//
// DoomPSP: frame interpolation for uncapped frame rates. See r_interp.h.
//
// At the start of each tic R_InterpSnapshot saves the "old" position of
// every thing, the old floor/ceiling height of every sector and the old view
// height and weapon offsets of every player. When a frame is drawn,
// R_InterpBegin temporarily sets each of them to old + (new - old) * f, where
// f is how far real time is into the current tic, and R_InterpEnd restores
// the real values right after the 3D view is drawn. The renderer itself is
// unchanged, and game logic never sees an interpolated value.
//
// Things spawned after the snapshot, things that teleported (interp_stamp
// reset in p_telept.c) and anything that moved more than MAX_STEP in one tic
// are drawn where they really are.
//

#ifdef __PSP__

#include <stdlib.h>

#include "doomdef.h"
#include "doomstat.h"
#include "d_player.h"
#include "i_timer.h"
#include "i_video.h"
#include "m_fixed.h"
#include "p_local.h"
#include "r_state.h"

#include "r_interp.h"

// Moves longer than this in one tic are jumps, not motion.
#define MAX_STEP (128 * FRACUNIT)

// Incremented at every snapshot; things carry the stamp of the last
// snapshot that saw them. 0 means "not snapshotted".
static unsigned int stamp;
static int snapshot_gametic = -1;
static boolean swapped;
static fixed_t interp_f;        // R_InterpBegin's fraction

void R_InterpSnapshot(void)
{
    thinker_t *th;
    int i, j;

    if (++stamp == 0)
    {
        stamp = 1;
    }

    // The first tic of a level has nothing valid to interpolate from:
    // P_SetupLevel leaves the player's viewz at a placeholder 1 until the
    // first P_PlayerThink. Interpolating from it put the camera on the
    // floor in the first frame, which the level-start wipe then showed for
    // the whole melt. Record this snapshot, but only use the next one.
    snapshot_gametic = leveltime == 0 ? -1 : gametic;

    for (th = thinkercap.next; th != &thinkercap; th = th->next)
    {
        if (th->function.acp1 == (actionf_p1) P_MobjThinker)
        {
            mobj_t *mo = (mobj_t *) th;

            mo->old_x = mo->x;
            mo->old_y = mo->y;
            mo->old_z = mo->z;
            mo->old_angle = mo->angle;
            mo->interp_stamp = stamp;
        }
    }

    for (i = 0; i < numsectors; ++i)
    {
        sectors[i].old_floorheight = sectors[i].floorheight;
        sectors[i].old_ceilingheight = sectors[i].ceilingheight;
    }

    for (i = 0; i < MAXPLAYERS; ++i)
    {
        player_t *p = &players[i];

        if (!playeringame[i])
        {
            continue;
        }

        p->old_viewz = p->viewz;
        for (j = 0; j < NUMPSPRITES; ++j)
        {
            p->psprites[j].old_sx = p->psprites[j].sx;
            p->psprites[j].old_sy = p->psprites[j].sy;
        }

        // viewz 1 is P_SetupLevel's "not calculated yet" placeholder.
        p->interp_stamp = p->viewz == 1 ? 0 : stamp;
    }
}

static fixed_t Lerp(fixed_t from, fixed_t to, fixed_t f)
{
    return from + FixedMul(to - from, f);
}

static angle_t LerpAngle(angle_t from, angle_t to, fixed_t f)
{
    // The signed difference takes the short way round.
    int delta = (int) (to - from);

    return from + (angle_t) (int) (((long long) delta * f) >> FRACBITS);
}

void R_InterpBegin(void)
{
    thinker_t *th;
    fixed_t f;
    int i, j;

    swapped = false;

    // Only when the last tic ran the game (not paused, not stopped by the
    // menu) and saw a snapshot at its start.
    if (!psp_uncapped_fps || gamestate != GS_LEVEL || paused
     || snapshot_gametic + 1 != gametic)
    {
        return;
    }

    // How far real time is into the current tic, 0 to just under 1.
    // I_GetTime() is (ms * TICRATE) / 1000 from the same base, so this is
    // the remainder of that division ((ms * 35) mod 1000 without overflow).
    f = (fixed_t) ((((I_GetTimeMS() % 1000) * TICRATE) % 1000)
                   * (FRACUNIT / 8) / (1000 / 8));
    interp_f = f;

    for (th = thinkercap.next; th != &thinkercap; th = th->next)
    {
        mobj_t *mo;

        if (th->function.acp1 != (actionf_p1) P_MobjThinker)
        {
            continue;
        }

        mo = (mobj_t *) th;
        if (mo->interp_stamp != stamp)
        {
            continue;
        }

        mo->real_x = mo->x;
        mo->real_y = mo->y;
        mo->real_z = mo->z;
        mo->real_angle = mo->angle;

        if (abs(mo->x - mo->old_x) < MAX_STEP
         && abs(mo->y - mo->old_y) < MAX_STEP
         && abs(mo->z - mo->old_z) < MAX_STEP)
        {
            mo->x = Lerp(mo->old_x, mo->x, f);
            mo->y = Lerp(mo->old_y, mo->y, f);
            mo->z = Lerp(mo->old_z, mo->z, f);
            mo->angle = LerpAngle(mo->old_angle, mo->angle, f);
        }
    }

    for (i = 0; i < numsectors; ++i)
    {
        sector_t *s = &sectors[i];

        s->real_floorheight = s->floorheight;
        s->real_ceilingheight = s->ceilingheight;
        s->floorheight = Lerp(s->old_floorheight, s->floorheight, f);
        s->ceilingheight = Lerp(s->old_ceilingheight, s->ceilingheight, f);
    }

    for (i = 0; i < MAXPLAYERS; ++i)
    {
        player_t *p = &players[i];

        if (!playeringame[i] || p->interp_stamp != stamp)
        {
            continue;
        }

        p->real_viewz = p->viewz;
        if (abs(p->viewz - p->old_viewz) < MAX_STEP)
        {
            p->viewz = Lerp(p->old_viewz, p->viewz, f);
        }

        for (j = 0; j < NUMPSPRITES; ++j)
        {
            pspdef_t *psp = &p->psprites[j];

            psp->real_sx = psp->sx;
            psp->real_sy = psp->sy;
            if (abs(psp->sx - psp->old_sx) < MAX_STEP
             && abs(psp->sy - psp->old_sy) < MAX_STEP)
            {
                psp->sx = Lerp(psp->old_sx, psp->sx, f);
                psp->sy = Lerp(psp->old_sy, psp->sy, f);
            }
        }
    }

    swapped = true;
}

angle_t R_InterpViewAngle(mobj_t *mo, int input_turn)
{
    angle_t real;

    if (!swapped || mo->interp_stamp != stamp
     || abs(mo->real_x - mo->old_x) >= MAX_STEP
     || abs(mo->real_y - mo->old_y) >= MAX_STEP
     || abs(mo->real_z - mo->old_z) >= MAX_STEP)
    {
        return mo->angle;
    }

    // The game's own turning (e.g. toward a chainsaw target) interpolated,
    // the player's input in full.
    real = mo->real_angle - (angle_t) input_turn;
    return LerpAngle(mo->old_angle, real, interp_f) + (angle_t) input_turn;
}

void R_InterpEnd(void)
{
    thinker_t *th;
    int i, j;

    if (!swapped)
    {
        return;
    }

    for (th = thinkercap.next; th != &thinkercap; th = th->next)
    {
        mobj_t *mo;

        if (th->function.acp1 != (actionf_p1) P_MobjThinker)
        {
            continue;
        }

        mo = (mobj_t *) th;
        if (mo->interp_stamp != stamp)
        {
            continue;
        }

        mo->x = mo->real_x;
        mo->y = mo->real_y;
        mo->z = mo->real_z;
        mo->angle = mo->real_angle;
    }

    for (i = 0; i < numsectors; ++i)
    {
        sectors[i].floorheight = sectors[i].real_floorheight;
        sectors[i].ceilingheight = sectors[i].real_ceilingheight;
    }

    for (i = 0; i < MAXPLAYERS; ++i)
    {
        player_t *p = &players[i];

        if (!playeringame[i] || p->interp_stamp != stamp)
        {
            continue;
        }

        p->viewz = p->real_viewz;
        for (j = 0; j < NUMPSPRITES; ++j)
        {
            p->psprites[j].sx = p->psprites[j].real_sx;
            p->psprites[j].sy = p->psprites[j].real_sy;
        }
    }

    swapped = false;
}

#endif // __PSP__
