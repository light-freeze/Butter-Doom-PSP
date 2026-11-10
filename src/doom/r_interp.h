//
// DoomPSP: frame interpolation for uncapped frame rates.
//
// With psp_uncapped_fps set, frames are drawn between game tics (up to the
// display's 60 Hz) and positions are interpolated between the last two tics.
// Game logic still runs at 35 tics per second, unchanged.
//

#ifndef R_INTERP_H
#define R_INTERP_H

#ifdef __PSP__

#include "d_player.h"

// Record the state at the start of a game tic (call from P_Ticker, after
// its pause checks, before anything moves).
void R_InterpSnapshot(void);

// Around R_RenderPlayerView: replace positions with interpolated ones, then
// put the real ones back. Begin does nothing unless interpolation applies.
void R_InterpBegin(void);
void R_InterpEnd(void);

// The angle to draw mo at: interpolated if R_InterpBegin interpolated it,
// except for input_turn (angle_t units), the turn the last tic's ticcmd
// applied, which is shown in full at once. Otherwise mo->angle.
angle_t R_InterpViewAngle(mobj_t *mo, int input_turn);

// Smooth turning (g_game.c): call G_PSPFrameTurn once per frame before
// drawing; G_PSPSmoothTurnView gives the view angle to draw for player, or
// false to draw the normal one.
void G_PSPFrameTurn(void);
boolean G_PSPSmoothTurnView(player_t *player, angle_t *angle);

// The angleturn the console player's last ticcmd applied (p_user.c,
// angle_t units) and the gametic it ran in.
extern int psp_turn_applied;
extern int psp_turn_applied_tic;

#endif // __PSP__

#endif // R_INTERP_H
