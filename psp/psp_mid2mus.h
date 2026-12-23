// Standard MIDI file to MUS, for the Ultrasound player (psp_gussynth.c),
// which reads only MUS. Portable C, no PSP calls.

#ifndef PSP_MID2MUS_H
#define PSP_MID2MUS_H

// Converts a MIDI file (formats 0 and 1) into a MUS song: the tracks are
// merged, tempo changes become MUS's fixed 140 ticks a second, MIDI's drum
// channel 10 becomes MUS channel 16. Returns a malloc'd buffer (free it) and
// sets *mus_len, or returns NULL if the file can't be converted.
unsigned char *MidToMus(const unsigned char *mid, int len, int *mus_len);

#endif
