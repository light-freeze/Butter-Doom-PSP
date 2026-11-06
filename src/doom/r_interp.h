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

// Record the state at the start of a game tic (call from P_Ticker, after
// its pause checks, before anything moves).
void R_InterpSnapshot(void);

// Around R_RenderPlayerView: replace positions with interpolated ones, then
// put the real ones back. Begin does nothing unless interpolation applies.
void R_InterpBegin(void);
void R_InterpEnd(void);

#endif // __PSP__

#endif // R_INTERP_H
