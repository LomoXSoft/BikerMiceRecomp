#include "riff.h"
#include <math.h>
#include <stdlib.h>

typedef struct { float start, length, note; float damp; } Strum; // seconds, half tones above low E, 1 = rings on

static const Strum k_open[] = {{0, .085f, 0, .93f}, {.095f, .085f, 0, .93f}, {.19f, .12f, 3, .999f}, {.32f, .085f, 0, .93f},
                               {.415f, .12f, 5, .999f}, {.545f, .95f, 7, .9995f}};
static const Strum k_move[] = {{0, .07f, 0, .90f}};
static const Strum k_pick[] = {{0, .26f, 7, .998f}};
// sinks: seconds until most of the loudness is gone, so that quick repeats stand apart; 0 = it does not
static const struct { const Strum *strums; int count; float seconds, level, sinks; } k_riffs[RIFF_COUNT] = {
  {k_open, 6, 1.5f, .30f, 0}, {k_move, 1, .08f, .14f, 0}, {k_pick, 1, .3f, .28f, .07f}};

// A plucked string: a burst of noise that goes round a loop as long as the wave and gets duller.
static void pluck(float *out, int n, int rate, double freq, float damp, unsigned seed) {
  static float loop[2048];
  int len = (int)(rate / freq), at = 0;
  float dull = 0;
  if (len > 2048) len = 2048;
  for (int i = 0; i < len; i++) {
    seed = seed * 1103515245u + 12345u;
    dull += (((seed >> 16) & 0x7fff) / 16384.0f - 1 - dull) * .6f;
    loop[i] = dull;
  }
  for (int i = 0; i < n; i++, at = (at + 1) % len) {
    out[i] += loop[at];
    loop[at] = (loop[at] + loop[(at + 1) % len]) * .5f * damp;
  }
}

static int16_t *play(Riff id, int rate, int *frames) {
  int n = *frames = (int)(k_riffs[id].seconds * rate);
  float *mix = calloc(n, sizeof *mix);
  int16_t *out = calloc(n, 2 * sizeof *out);
  if (!mix || !out) { free(mix); free(out); *frames = 0; return NULL; }
  for (int s = 0; s < k_riffs[id].count; s++) {
    const Strum *t = &k_riffs[id].strums[s];
    int from = (int)(t->start * rate), len = (int)(t->length * rate);
    if (from + len > n) len = n - from;
    float *one = calloc(len, sizeof *one);
    if (!one) continue;
    static const int chord[] = {0, 7, 12}; // a power chord
    for (int c = 0; c < 3; c++) pluck(one, len, rate, 82.41 * pow(2, (t->note + chord[c]) / 12) * (1 + c * .0015), t->damp, 77u + c * 991 + s * 31);
    for (int i = 0; i < len; i++) mix[from + i] += one[i] * fminf(1, (len - i) / (.02f * rate)); // the hand stops it
    free(one);
  }
  // the amplifier: far too loud, then a loudspeaker that drops the lowest and highest tones
  float low = 0, a = 0, b = 0, cut = 1 - expf(-6.2832f * 3400 / rate), rumble = 1 - expf(-6.2832f * 90 / rate);
  for (int i = 0; i < n; i++) {
    float v = tanhf(mix[i] * 7 + .25f) - tanhf(.25f);
    low += (v - low) * rumble;
    a += (v - low - a) * cut;
    b += (a - b) * cut;
    float fade = fminf(1, (n - i) / (.35f * k_riffs[id].seconds * rate));
    if (k_riffs[id].sinks) fade *= .3f + .7f * expf(-i / (k_riffs[id].sinks * rate));
    float s = b * k_riffs[id].level * fade;
    out[i * 2] = out[i * 2 + 1] = (int16_t)(32767 * fmaxf(-1, fminf(1, s)));
  }
  free(mix);
  return out;
}

const int16_t *riff_get(Riff id, int rate, int *frames) {
  static int16_t *made[RIFF_COUNT];
  static int length[RIFF_COUNT];
  if (!made[id]) made[id] = play(id, rate, &length[id]);
  *frames = length[id];
  return made[id];
}
