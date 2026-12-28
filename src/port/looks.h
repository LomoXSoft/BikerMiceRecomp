// Ways to make the console's small picture big.
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { LOOK_SHARP, LOOK_SMOOTH, LOOK_ROUND, LOOK_TV, LOOK_CURVED, LOOKS };
enum { ROUND_SCALE = 4, GLOW_SCALE = 4 };

// Pictures are XRGB8888, pitches count pixels.
// Turns the steps of slanted edges into lines; the result is 2 or ROUND_SCALE times as wide and high.
void look_round(int scale, uint32_t *out, int out_pitch, const uint32_t *in, int in_pitch, int w, int h);
// The lines of a picture tube, for a display "rows" pixels high; the width stays as it is.
// strong: thinner lines with darker gaps.
void look_tv(bool strong, uint32_t *out, int out_pitch, int rows, const uint32_t *in, int in_pitch, int w, int h);
// What lies in front of the tube, to be multiplied with the picture: colour stripes, darker corners.
void look_tv_glass(bool curved, uint32_t *out, int out_pitch, int w, int h);
// The light that bright places spread around them, at 1 / GLOW_SCALE of the size.
void look_glow(uint32_t *out, int out_pitch, const uint32_t *in, int in_pitch, int w, int h);
// Where a place in the picture appears on the curved glass; both from -1 to 1.
void look_curve(float *x, float *y);
