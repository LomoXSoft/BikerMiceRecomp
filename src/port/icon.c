// Makes the program's icon and the picture behind the settings menu from the player's own
// cartridge dump, during the build: the logo of the game, as it stands alone on the screen
// before the first round.
//   makeicon ROM OUT.ico OUT.c
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../core/snes.h"
#include "rom.h"

enum { SELECT_SCREEN = 5, GAME_SCREEN = 6, LOGO_STEP = 2, SIDE = 256, HEIGHT = 128 };
static u8 s_art[SIDE][SIDE][4]; // blue, green, red, alpha

// The logo comes closer, stays for a second in its own colors, and then fades.
static bool reach_logo(void) {
  static u16 colors[256];
  int still = 0;
  for (int n = 0; n < 6000 && still < 20; n++) {
    bool there = g.wram[0x3a] == GAME_SCREEN && g.wram[0x80] == LOGO_STEP;
    u16 button = g.wram[0x3a] == SELECT_SCREEN ? 0x8000 : 0x1000; // B, Start
    snes_set_input(0, !there && n > 400 && n % 40 < 4 ? button : 0);
    snes_run_frame();
    s16 sound[2048 * 2];
    while (audio_read(sound, 2048) > 0) {}
    bool same = !memcmp(colors, g.cgram, sizeof colors);
    memcpy(colors, g.cgram, sizeof colors);
    still = there && same && g.inidisp == 15 && (g.bgmode & 7) == 7 ? still + 1 : 0;
  }
  return still == 20;
}

static void read_logo(void) { // from the upper left corner of the mode 7 plane
  for (int y = 0; y < HEIGHT; y++)
    for (int x = 0; x < SIDE; x++) {
      int tile = g.vram[(y >> 3) << 7 | x >> 3] & 0xff;
      int c = g.vram[tile << 6 | (y & 7) << 3 | (x & 7)] >> 8;
      if (!c) continue;
      u16 rgb = g.cgram[c];
      for (int k = 0; k < 3; k++) { int v = rgb >> (10 - 5 * k) & 31; s_art[y][x][k] = (u8)(v << 3 | v >> 2); }
      s_art[y][x][3] = 255;
    }
}

// What is around everything that was drawn; false if there is nothing like a logo.
static bool find_logo(int *left, int *top, int *w, int *h) {
  int x0 = SIDE, y0 = SIDE, x1 = -1, y1 = -1;
  for (int y = 0; y < SIDE; y++)
    for (int x = 0; x < SIDE; x++)
      if (s_art[y][x][3]) {
        if (x < x0) x0 = x;
        if (x > x1) x1 = x;
        if (y < y0) y0 = y;
        if (y > y1) y1 = y;
      }
  *left = x0;
  *top = y0;
  *w = x1 - x0 + 1;
  *h = y1 - y0 + 1;
  return *w >= SIDE / 2 && *h >= HEIGHT / 2;
}

static double overlap(double a, double b, int cell) { // of [a, b] with a pixel
  double lo = a > cell ? a : cell, hi = b < cell + 1 ? b : cell + 1;
  return hi > lo ? hi - lo : 0;
}
static void scaled_pixel(int left, int top, double step, int x, int y, u8 out[4]) {
  double sum[4] = {0}, x0 = left + x * step, y0 = top + y * step;
  for (int sy = (int)floor(y0); sy < y0 + step; sy++)
    for (int sx = (int)floor(x0); sx < x0 + step; sx++) {
      if (sx < 0 || sy < 0 || sx >= SIDE || sy >= SIDE || !s_art[sy][sx][3]) continue;
      double part = overlap(x0, x0 + step, sx) * overlap(y0, y0 + step, sy);
      for (int k = 0; k < 3; k++) sum[k] += part * s_art[sy][sx][k];
      sum[3] += part;
    }
  for (int k = 0; k < 3; k++) out[k] = sum[3] > 0 ? (u8)(sum[k] / sum[3] + 0.5) : 0;
  out[3] = (u8)(sum[3] / (step * step) * 255 + 0.5);
}

static void put(FILE *f, u32 v, int bytes) { while (bytes--) { fputc(v & 255, f); v >>= 8; } }

static bool write_icon(const char *path, int left, int top, int side) {
  static const int k_sizes[] = {256, 64, 48, 40, 32, 24, 20, 16};
  enum { N = sizeof k_sizes / sizeof *k_sizes };
  FILE *f = fopen(path, "wb");
  if (!f) return false;
  put(f, 0, 2); put(f, 1, 2); put(f, N, 2);
  u32 at = 6 + 16 * N;
  for (int i = 0; i < N; i++) {
    int n = k_sizes[i], mask = (n + 31) / 32 * 4 * n;
    u32 size = 40 + n * n * 4 + mask;
    put(f, n & 255, 1); put(f, n & 255, 1); put(f, 0, 2); // 256 is written as 0
    put(f, 1, 2); put(f, 32, 2); put(f, size, 4); put(f, at, 4);
    at += size;
  }
  for (int i = 0; i < N; i++) { // bitmaps, last line first, each with an empty mask
    int n = k_sizes[i], mask = (n + 31) / 32 * 4 * n;
    put(f, 40, 4); put(f, n, 4); put(f, n * 2, 4); put(f, 1, 2); put(f, 32, 2);
    put(f, 0, 4); put(f, n * n * 4 + mask, 4);
    for (int k = 0; k < 4; k++) put(f, 0, 4);
    for (int y = n - 1; y >= 0; y--)
      for (int x = 0; x < n; x++) {
        u8 c[4];
        scaled_pixel(left, top, (double)side / n, x, y, c);
        fwrite(c, 1, 4, f);
      }
    for (int k = 0; k < mask; k++) fputc(0, f);
  }
  bool ok = !ferror(f);
  return fclose(f) == 0 && ok;
}

static bool write_source(const char *path, int left, int top, int w, int h) {
  FILE *f = fopen(path, "w");
  if (!f) return false;
  fprintf(f, "// From the player's ROM, not for distribution.\n#include <stdint.h>\nconst int g_logo_w = %d, g_logo_h = %d;\nconst uint32_t g_logo[] = { // ARGB", w, h);
  for (int i = 0; i < w * h; i++) {
    const u8 *c = s_art[top + i / w][left + i % w];
    fprintf(f, "%s0x%02x%02x%02x%02x,", i % 12 ? "" : "\n", c[3], c[2], c[1], c[0]);
  }
  fprintf(f, "\n};\n");
  bool ok = !ferror(f);
  return fclose(f) == 0 && ok;
}

int main(int argc, char **argv) {
  if (argc != 4) { fprintf(stderr, "usage: makeicon ROM OUT.ico OUT.c\n"); return 2; }
  u8 *rom;
  u32 size;
  char err[512];
  const RomInfo *info = rom_load(argv[1], &rom, &size, err, sizeof err);
  if (!info) { fprintf(stderr, "%s\n", err); return 1; }
  const RecompImage *image = rom_image(info);
  if (!image) { fprintf(stderr, "this build has no recompiled code for %s\n", info->name); return 1; }
  g_opt.skip_render = true;
  snes_init(rom, size, info->pal);
  exec_init(image);
  int left, top, w, h;
  if (!reach_logo()) { fprintf(stderr, "the logo did not appear\n"); return 1; }
  read_logo();
  if (!find_logo(&left, &top, &w, &h)) { fprintf(stderr, "the logo was not found\n"); return 1; }
  int side = w > h ? w : h;
  if (!write_icon(argv[2], left - (side - w) / 2, top - (side - h) / 2, side)) { fprintf(stderr, "cannot write %s\n", argv[2]); return 1; }
  if (!write_source(argv[3], left, top, w, h)) { fprintf(stderr, "cannot write %s\n", argv[3]); return 1; }
  return 0;
}
