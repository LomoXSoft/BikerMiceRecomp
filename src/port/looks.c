#include "looks.h"
#include <SDL.h>
#include <math.h>
#include <string.h>
#include "../core/snes.h"

enum { MAX_ROWS = 4320, MAX_HELPERS = 3 };

// ---- several cores -----------------------------------------------------------------------
// Divides rows of a picture among a few threads, this one included, and waits for all of them.
typedef struct {
  void (*run)(const void *arg, int from, int to);
  const void *arg;
  int rows, parts;
} Job;
static Job s_job;
static SDL_sem *s_start[MAX_HELPERS], *s_done;

static void run_part(int i) { s_job.run(s_job.arg, s_job.rows * i / s_job.parts, s_job.rows * (i + 1) / s_job.parts); }

static int SDLCALL helper(void *p) {
  int i = (int)(intptr_t)p;
  for (;;) {
    SDL_SemWait(s_start[i]);
    run_part(i + 1);
    SDL_SemPost(s_done);
  }
  return 0;
}

static void divide(void (*run)(const void *, int, int), const void *arg, int rows) {
  static int helpers = -1;
  if (helpers < 0) {
    int want = SDL_clamp(SDL_GetCPUCount() / 2 - 1, 0, MAX_HELPERS);
    helpers = 0;
    s_done = SDL_CreateSemaphore(0);
    while (s_done && helpers < want) {
      SDL_Thread *t = (s_start[helpers] = SDL_CreateSemaphore(0)) ? SDL_CreateThread(helper, "picture", (void *)(intptr_t)helpers) : NULL;
      if (!t) break;
      SDL_DetachThread(t); // they wait until the program ends
      helpers++;
    }
  }
  s_job = (Job){run, arg, rows, helpers + 1};
  for (int i = 0; i < helpers; i++) SDL_SemPost(s_start[i]);
  run_part(0);
  for (int i = 0; i < helpers; i++) SDL_SemWait(s_done);
}

// ---- rounded edges -----------------------------------------------------------------------
typedef struct { u32 *out; int out_pitch; const u32 *in; int in_pitch, w, h; } Picture;

// Scale2x: a corner of a pixel takes the colour of its two neighbours there when they agree.
static void twice(const void *arg, int from, int to) {
  const Picture *p = arg;
  int w = p->w;
  for (int y = from; y < to; y++) {
    const u32 *mid = p->in + y * p->in_pitch, *up = y ? mid - p->in_pitch : mid, *down = y < p->h - 1 ? mid + p->in_pitch : mid;
    u32 *restrict a = p->out + 2 * y * p->out_pitch, *restrict b = a + p->out_pitch;
    for (int x = 1; x < w - 1; x++) {
      u32 c = mid[x], u = up[x], d = down[x], l = mid[x - 1], r = mid[x + 1];
      u32 edge = u != d && l != r ? ~0u : 0;
      u32 lu = l == u ? edge : 0, ur = u == r ? edge : 0, ld = l == d ? edge : 0, dr = d == r ? edge : 0;
      a[2 * x] = (l & lu) | (c & ~lu);
      a[2 * x + 1] = (r & ur) | (c & ~ur);
      b[2 * x] = (l & ld) | (c & ~ld);
      b[2 * x + 1] = (r & dr) | (c & ~dr);
    }
    for (int k = 0; k < 2; k++) {
      a[k] = b[k] = mid[0];
      a[2 * w - 1 - k] = b[2 * w - 1 - k] = mid[w - 1];
    }
  }
}

void look_round(int scale, u32 *out, int out_pitch, const u32 *in, int in_pitch, int w, int h) {
  static u32 half[MAX_H * 2][MAX_W * 2];
  if (scale == 2) { divide(twice, &(Picture){out, out_pitch, in, in_pitch, w, h}, h); return; }
  twice(&(Picture){half[0], MAX_W * 2, in, in_pitch, w, h}, 0, h);
  divide(twice, &(Picture){out, out_pitch, half[0], MAX_W * 2, w * 2, h * 2}, h * 2);
}

// ---- picture tubes -----------------------------------------------------------------------
// How much light a line gives at some distance from its middle. Bright ones are thicker.
static double beam(bool strong, double distance, double brightness) {
  double width = strong ? 0.20 + 0.20 * brightness : 0.33 + 0.22 * brightness;
  return (strong ? 1.55 : 1.22) * exp(-distance * distance / (width * width));
}

// For every row of the display: two lines of the picture, and the light of each for dark and
// bright colours, in 1/128.
typedef struct { int line; u16 dark[2], more[2]; } Row;
static Row s_tables[2][MAX_ROWS], *s_rows; // two, for pictures of two heights that take turns

static void tv_rows(const void *arg, int from, int to) {
  const Picture *p = arg;
  const int bytes = p->w * 4; // a copy, or the loop below cannot take many at once
  for (int y = from; y < to; y++) {
    int first = s_rows[y].line, second = first + 1;
    const u8 *restrict a = (const u8 *)(p->in + (first < 0 ? 0 : first) * p->in_pitch), *restrict b = (const u8 *)(p->in + (second >= p->h ? p->h - 1 : second) * p->in_pitch);
    u8 *restrict lit = (u8 *)(p->out + y * p->out_pitch);
    u16 da = s_rows[y].dark[0], db = s_rows[y].dark[1], ma = s_rows[y].more[0], mb = s_rows[y].more[1];
    for (int i = 0; i < bytes; i++) {
      u16 m = a[i], n = b[i];
      u16 light = (u16)((u16)(m * da) >> 7) + (u16)((u16)((u16)(m * m) >> 8) * ma >> 7)
                + (u16)((u16)(n * db) >> 7) + (u16)((u16)((u16)(n * n) >> 8) * mb >> 7);
      lit[i] = (u8)(light > 255 ? 255 : light);
    }
  }
}

void look_tv(bool strong, u32 *out, int out_pitch, int rows, const u32 *in, int in_pitch, int w, int h) {
  static struct { int rows, h; bool strong; } of[2];
  static int last;
  if (rows > MAX_ROWS) rows = MAX_ROWS;
  #define FITS(i) (of[i].rows == rows && of[i].h == h && of[i].strong == strong)
  bool known = FITS(last) || FITS(!last);
  if (!FITS(last)) last = !last;
  #undef FITS
  s_rows = s_tables[last];
  if (!known) {
    of[last].rows = rows;
    of[last].h = h;
    of[last].strong = strong;
    for (int y = 0; y < rows; y++) {
      s_rows[y].line = (int)floor((y + 0.5) * h / rows - 0.5);
      for (int k = 0; k < 2; k++) {
        double dark = 0, bright = 0;
        for (int i = 0; i < 8; i++) { // over the height of the row, or patterns appear at odd sizes
          double at = (y + (i + 0.5) / 8) * h / rows - 0.5 - s_rows[y].line - k;
          dark += beam(strong, at, 0) / 8;
          bright += beam(strong, at, 1) / 8;
        }
        s_rows[y].dark[k] = (u16)lround(dark * 128);
        s_rows[y].more[k] = (u16)lround((bright - dark) * 128);
      }
    }
  }
  divide(tv_rows, &(Picture){out, out_pitch, in, in_pitch, w, h}, rows);
}

static float bend_x(float y) { return 1 + 0.032f * y * y; }
static float bend_y(float x) { return 1 + 0.058f * x * x; }

void look_curve(float *x, float *y) {
  float u = *x, v = *y;
  for (int i = 0; i < 8; i++) { // comes closer each time
    float nx = *x / bend_x(v), ny = *y / bend_y(u);
    u = nx;
    v = ny;
  }
  *x = u;
  *y = v;
}

void look_glow(u32 *out, int out_pitch, const u32 *in, int in_pitch, int w, int h) {
  enum { GW = MAX_W / GLOW_SCALE, GH = MAX_H / GLOW_SCALE + 1 };
  static float a[GH + 4][GW + 4][3], b[GH + 4][GW + 4][3];
  int gw = w / GLOW_SCALE, gh = h / GLOW_SCALE;
  memset(a, 0, sizeof a);
  memset(b, 0, sizeof b);
  for (int y = 0; y < gh; y++)
    for (int x = 0; x < gw; x++)
      for (int j = 0; j < GLOW_SCALE; j++)
        for (int i = 0; i < GLOW_SCALE; i++) {
          u32 c = in[(y * GLOW_SCALE + j) * in_pitch + x * GLOW_SCALE + i];
          for (int k = 0; k < 3; k++) { float v = (float)(c >> (8 * k) & 255); a[y + 2][x + 2][k] += v * v / (255 * GLOW_SCALE * GLOW_SCALE); }
        }
  for (int y = 2; y < gh + 2; y++) // spread sideways, then up and down
    for (int x = 2; x < gw + 2; x++)
      for (int k = 0; k < 3; k++) b[y][x][k] = (a[y][x - 2][k] + a[y][x + 2][k] + 4 * (a[y][x - 1][k] + a[y][x + 1][k]) + 6 * a[y][x][k]) / 16;
  for (int y = 2; y < gh + 2; y++)
    for (int x = 2; x < gw + 2; x++) {
      u32 c = 0xff000000;
      for (int k = 0; k < 3; k++) c |= (u32)((b[y - 2][x][k] + b[y + 2][x][k] + 4 * (b[y - 1][x][k] + b[y + 1][x][k]) + 6 * b[y][x][k]) / 16) << (8 * k);
      out[(y - 2) * out_pitch + x - 2] = c;
    }
}

void look_tv_glass(bool curved, u32 *out, int out_pitch, int w, int h) {
  bool stripes = h >= 900; // below that they are wider than those of a real tube
  double radius = h * (curved ? 0.06 : 0.035);
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      double dx = (2.0 * x + 1) / w - 1, dy = (2.0 * y + 1) / h - 1;
      if (curved) {
        double u = dx * bend_x((float)dy); // back to the place in the picture
        dy *= bend_y((float)dx);
        dx = u;
      }
      double light = 1 - (curved ? 0.24 : 0.16) * (dx * dx * dx * dx + dy * dy * dy * dy);
      double left = (1 - fabs(dx)) * w / 2, top = (1 - fabs(dy)) * h / 2; // pixels to the nearest edges
      double cx = radius - left, cy = radius - top;
      if (cx > 0 && cy > 0) light *= fmax(0, fmin(1, radius - hypot(cx, cy)));
      else if (curved) light *= fmax(0, fmin(1, fmin(left, top)));
      if (light < 0) light = 0;
      u32 c = 0xff000000;
      for (int k = 0; k < 3; k++) c |= (u32)(255 * light * (stripes && x % 3 != 2 - k ? 0.86 : 1)) << (8 * k);
      out[y * out_pitch + x] = c;
    }
}
