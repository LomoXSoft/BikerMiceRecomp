// Scanline renderer for the S-PPU. Every line can be drawn with extra columns on
// both sides of the original 256-pixel picture (g_opt.extra).
#include <stdlib.h>
#include <string.h>
#include "snes.h"
#include "widescreen.h"
#include "lights.h"
#include "chase.h"

PER_VIEW u32 (*g_fb_room)[MAX_H][MAX_W];
int ppu_height(void) { return g.setini & 4 ? 239 : 224; }

#define OPAQUE 0x80000000u
#define PRIO 0x40000000u
#define NOMATH 0x20000000u // sprite palettes 0-3 never take part in colour math
#define WALL 0x10000000u   // a picture takes the place of this pixel
#define INDEX(i) ((u32)((i) & 0xff) << 16) // the place in the palette, for the lights
enum { L_BG1, L_BG2, L_BG3, L_BG4, L_OBJ, L_BACK, L_MATH = 5 };

static PER_VIEW int E, W; // extra columns per side, total width
typedef struct { u16 color; u8 z, layer, index; } Pixel;
static PER_VIEW Pixel s_main[MAX_W], s_sub[MAX_W];
static PER_VIEW u32 s_line[MAX_W];

static inline u16 cg(int i) { return g.cgram[i & 0xff]; }

static inline u64 spread(u8 b) { // one bitplane byte -> 8 bytes, leftmost pixel first
  return ((b * 0x0101010101010101ull & 0x0102040810204080ull) + 0x7f7f7f7f7f7f7f7full) >> 7 & 0x0101010101010101ull;
}
static void decode_tile(u8 *out, u32 addr, int bpp, bool hflip) {
  u64 px = 0;
  for (int p = 0; p < bpp; p += 2) {
    u16 w = g.vram[(addr + p * 4) & 0x7fff];
    px |= spread((u8)w) << p | spread(w >> 8) << (p + 1);
  }
  // spread() puts bit 7 (leftmost pixel) into byte 0
  for (int i = 0; i < 8; i++) out[hflip ? 7 - i : i] = px >> (i * 8) & 0xff;
}

// ---- windows ----------------------------------------------------------------------------
static bool window_mask(int layer, u8 *mask) {
  u8 sel = layer < 2 ? g.w12sel >> layer * 4 : layer < 4 ? g.w34sel >> (layer - 2) * 4 : g.wobjsel >> (layer - 4) * 4;
  sel &= 15;
  if (!(sel & 0xa)) { memset(mask, 0, W); return false; }
  int log = layer < 4 ? g.wbglog >> layer * 2 & 3 : g.wobjlog >> (layer - 4) * 2 & 3;
  // a window touching the edge of the original picture also covers the margin
  int l1 = g.wh[0] ? g.wh[0] : -E, r1 = g.wh[1] == 255 ? 255 + E : g.wh[1];
  int l2 = g.wh[2] ? g.wh[2] : -E, r2 = g.wh[3] == 255 ? 255 + E : g.wh[3];
  bool e1 = sel & 2, e2 = sel & 8;
  if (g.wh[0] > g.wh[1]) r1 = l1 - 1;
  if (g.wh[2] > g.wh[3]) r2 = l2 - 1;
  for (int i = 0; i < W; i++) {
    int x = wide_active() ? wide_window(i - E) : i - E;
    bool a = (x >= l1 && x <= r1) ^ (sel & 1), b = (x >= l2 && x <= r2) ^ (sel >> 2 & 1);
    mask[i] = !e2 ? a : !e1 ? b : log == 0 ? a | b : log == 1 ? a & b : log == 2 ? a ^ b : !(a ^ b);
  }
  return true;
}

static PER_VIEW u8 s_tm; // layers on the main screen

static void merge(int layer, u8 zlow, u8 zhigh) {
  u8 mask[MAX_W];
  bool windowed = window_mask(layer, mask);
  for (int s = 0; s < 2; s++) {
    if (!((s ? g.ts : s_tm) >> layer & 1)) continue;
    bool use = windowed && ((s ? g.tsw : g.tmw) >> layer & 1);
    Pixel *dst = s ? s_sub : s_main;
    for (int i = 0; i < W; i++) {
      u32 c = s_line[i];
      if (!(c & OPAQUE) || (use && mask[i])) continue;
      u8 z = c & PRIO ? zhigh : zlow;
      if (z > dst[i].z) dst[i] = (Pixel){c & 0x7fff, z, c & NOMATH ? 0xff : layer, c >> 16};
    }
  }
}

// ---- backgrounds ----------------------------------------------------------------------------
static int mosaic_y(int bg, int y) {
  int size = (g.mosaic >> 4) + 1;
  return g.mosaic >> bg & 1 ? y - (y - 1) % size : y;
}
static void mosaic_x(int bg) {
  int size = (g.mosaic >> 4) + 1;
  if (!(g.mosaic >> bg & 1) || size == 1) return;
  for (int i = 0; i < W; i++) {
    int x = i - E, m = x % size;
    if (m < 0) m += size;
    int src = i - m;
    s_line[i] = s_line[src < 0 ? 0 : src];
  }
}

static u16 map_entry(int bg, int tx, int ty) { // in tiles
  u8 sc = g.bgsc[bg];
  u32 a = (sc & 0xfc) << 8;
  a += (ty & 31) << 5 | (tx & 31);
  if ((sc & 1) && (tx & 32)) a += 0x400;
  if ((sc & 2) && (ty & 32)) a += sc & 1 ? 0x800 : 0x400;
  return g.vram[a & 0x7fff];
}

static u32 tile_color(int bg, int bpp, int pal, u8 px, int mode) {
  if (bpp == 8) {
    if (g.cgwsel & 1)
      return (px & 7) << 2 | (pal & 1) << 1 | (px & 0x38) << 4 | (pal & 2) << 5 | (px & 0xc0) << 7 | (pal & 4) << 10;
    return cg(px);
  }
  int i = (mode == 0 ? bg * 32 : 0) + (pal << bpp) + px;
  return cg(i) | INDEX(i);
}

// Pixel of a background, at a position of the original picture. Columns to the right
// of it may come from elsewhere: the demo's list of letters, the map of the stage.
static u32 bg_pixel(int bg, int bpp, int x, int y, int mode) {
  bool big = g.bgmode >> (4 + bg) & 1;
  int px = x + g.bghofs[bg], py = y + g.bgvofs[bg], shift = big ? 4 : 3;
  u16 t;
  if (x < 256 || !wide_entry(bg, px >> shift, py >> shift, &t)) t = map_entry(bg, px >> shift, py >> shift);
  int size = big ? 15 : 7, fx = px & size, fy = py & size;
  if (t & 0x4000) fx = size - fx;
  if (t & 0x8000) fy = size - fy;
  int tile = (t & 0x3ff) + (fx >> 3) + (fy >> 3) * 16;
  u8 pix[8];
  decode_tile(pix, ((g.bgnba[bg] & 7) << 12) + (tile & 0x3ff) * bpp * 4 + (fy & 7), bpp, false);
  u8 c = pix[fx & 7];
  if (!c) return 0;
  u32 color = tile_color(bg, bpp, t >> 10 & 7, c, mode);
  return OPAQUE | (t & 0x2000 ? PRIO : 0) | (wide_picture() && wide_wall(bg, px, t, color & 0x7fff) ? WALL : 0) | color;
}

static void draw_margins(int bg, int bpp, int y, int mode) {
  for (int i = 0; i < W; i++) {
    if (i == E && !wide_whole_line()) i += 256;
    if (i >= W) break;
    int sx = i - E, sy = y;
    s_line[i] = wide_source(bg, &sx, &sy) ? bg_pixel(bg, bpp, sx, sy, mode) : 0;
    if (wide_picture() && (s_line[i] & WALL || (bg == 1 && !s_line[i] && !(g.tm & 2)))) {
      int color = wide_picture_color(i - E, y);
      s_line[i] = color < 0 ? s_line[i] & ~WALL : (s_line[i] & PRIO) | OPAQUE | color;
    }
  }
}

static void move_panel(int line) { // the parts of the race panel, to the edges of the screen
  u32 old[256];
  memcpy(old, s_line + E, sizeof old);
  memset(s_line + E, 0, sizeof old);
  for (int x = 0; x < 256; x++)
    if (old[x]) s_line[E + x + wide_panel_shift(x, line)] = old[x];
}

// Caves: a floor shows faintly through the pixels of a tile that have the colour of the depth.
static void draw_depth(int x, int xmin, int xmax, int ox, int oy, u32 base, u32 depth) {
  u16 t = wide_depth_tile(ox + x, oy);
  u8 pix[8];
  decode_tile(pix, base + (t & 0x3ff) * 16 + ((t & 0x8000 ? ~oy : oy) & 7), 4, t & 0x4000);
  for (int c = 0; c < 8; c++, x++) {
    if (x < xmin || x >= xmax || !(s_line[x + E] & OPAQUE) || (s_line[x + E] & 0x7fff) != depth || !pix[c]) continue;
    u32 floor = cg((t >> 10 & 7) << 4 | pix[c]), mixed = 0;
    for (int s = 0; s < 15; s += 5) mixed |= ((depth >> s & 31) * 3 + (floor >> s & 31)) / 4 << s;
    s_line[x + E] = (s_line[x + E] & ~0x7fff) | mixed;
  }
}

static void draw_bg(int bg, int bpp, int line, int mode) {
  bool big = g.bgmode >> (4 + bg) & 1;
  int shift = big ? 4 : 3;
  int y0 = mosaic_y(bg, line);
  u32 base = (g.bgnba[bg] & 7) << 12;
  bool opt = mode == 2 || mode == 4 || mode == 6;
  int h = g.bghofs[bg], v = g.bgvofs[bg];
  int ox = 0, oy = 0;
  bool track = wide_track() && bg < 2 && wide_origin(bg, y0, &ox, &oy);
  int xmin = track ? -E : 0, xmax = track ? 256 + E : 256;
  int depth = track ? wide_depth_color() : -1;
  memset(s_line, 0, W * sizeof *s_line);
  for (int x = xmin; x < xmax;) {
    int hh = h, vv = v;
    if (opt) {
      int col = (x + (h & 7)) >> 3; // screen column; column 0 is unaffected
      if (col >= 1) {
        int ox = (g.bghofs[2] >> 3) + col - 1, oy = g.bgvofs[2] >> 3;
        u16 eh = map_entry(2, ox, oy), ev = mode == 4 ? 0 : map_entry(2, ox, oy + 1);
        u16 bit = 0x2000 << bg;
        if (mode == 4) { if (eh & 0x8000) { ev = eh; eh = 0; } }
        if (eh & bit) hh = (eh & 0x3f8) | (h & 7);
        if (ev & bit) vv = ev & 0x3ff;
      }
    }
    int px = x + hh, py = y0 + vv;
    // whole tiles outside the picture come from the level data, the rest from VRAM
    bool margin = track && (x - (px & 7) + 7 < 0 || x - (px & 7) > 255);
    u16 t = 0;
    if (!track || !wide_scenery(bg, ox + x, oy, &t))
      t = margin ? wide_tile(bg, ox + x, oy) : map_entry(bg, px >> shift, py >> shift);
    int tile = t & 0x3ff, fy = py & (big ? 15 : 7), sub = px & (big ? 15 : 7);
    if (t & 0x8000) fy = (big ? 15 : 7) - fy;
    if (big) {
      if (fy & 8) tile += 16;
      if (((sub & 8) != 0) != ((t & 0x4000) != 0)) tile += 1;
    }
    u8 pix[8];
    decode_tile(pix, base + (tile & 0x3ff) * bpp * 4 + (fy & 7), bpp, t & 0x4000);
    u32 attr = OPAQUE | (t & 0x2000 ? PRIO : 0);
    int pal = t >> 10 & 7, start = x - (px & 7);
    for (int c = px & 7; c < 8 && x < xmax; c++, x++)
      if (pix[c]) s_line[x + E] = attr | tile_color(bg, bpp, pal, pix[c], mode);
    if (depth >= 0) draw_depth(start, xmin, xmax, ox, oy, base, cg(depth));
  }
  if (wide_active() && !track) {
    draw_margins(bg, bpp, y0, mode);
    if (bg == 2) move_panel(line);
  }
  mosaic_x(bg);
}

static inline int s13(int v) { return (s16)(v << 3) >> 3; }
static void draw_mode7(int bg, int line) {
  int y = mosaic_y(0, line) & 0xff;
  if (g.m7sel & 2) y = 255 - y;
  int hofs = s13(g.m7h), vofs = s13(g.m7v), cx = s13(g.m7x), cy = s13(g.m7y);
  #define CLIP10(v) ((v) & 0x2000 ? ((v) | ~1023) : ((v) & 1023))
  int ox = CLIP10(hofs - cx), oy = CLIP10(vofs - cy);
  int px = ((g.m7[0] * ox) & ~63) + ((g.m7[1] * oy) & ~63) + ((g.m7[1] * y) & ~63) + (cx << 8);
  int py = ((g.m7[2] * ox) & ~63) + ((g.m7[3] * oy) & ~63) + ((g.m7[3] * y) & ~63) + (cy << 8);
  memset(s_line, 0, W * sizeof *s_line);
  for (int i = 0; i < W; i++) {
    int x = i - E;
    if (g.m7sel & 1) x = 255 - x;
    int tx = (px + g.m7[0] * x) >> 8, ty = (py + g.m7[2] * x) >> 8;
    int tile = 0;
    if ((tx | ty) & ~1023) {
      if ((g.m7sel >> 6) == 2) continue;
      if ((g.m7sel >> 6) == 3) goto have_tile;
      tx &= 1023; ty &= 1023;
    }
    tile = g.vram[(ty >> 3) << 7 | tx >> 3] & 0xff;
  have_tile:;
    u8 c = g.vram[tile << 6 | (ty & 7) << 3 | (tx & 7)] >> 8;
    if (bg == 1) {
      if (c & 0x7f) s_line[i] = OPAQUE | (c & 0x80 ? PRIO : 0) | cg(c & 0x7f);
    } else if (c) {
      s_line[i] = OPAQUE | tile_color(0, 8, 0, c, 7);
    }
  }
  mosaic_x(bg);
}

// ---- sprites ----------------------------------------------------------------------------------
static const u8 k_obj_size[8][2][2] = {
  {{8, 8}, {16, 16}}, {{8, 8}, {32, 32}}, {{8, 8}, {64, 64}}, {{16, 16}, {32, 32}},
  {{16, 16}, {64, 64}}, {{32, 32}, {64, 64}}, {{16, 32}, {32, 64}}, {{16, 32}, {32, 32}}};
static PER_VIEW u8 s_obj_prio[MAX_W];

static PER_VIEW u8 s_shade[MAX_W]; // with the lights: where a shadow lies on this line
enum { DULL = 1, DRIFT = 2 };
static PER_VIEW u8 s_effect[MAX_W]; // properties of the sprite in front

static void draw_sprites(int line) {
  int first = g.oamadd & 0x8000 ? (g.oam_addr >> 2 & 0x7f) : 0;
  int max_obj = g_opt.no_sprite_limit ? 128 : 32, max_tiles = g_opt.no_sprite_limit ? 1024 : 34;
  struct { s16 x; u16 row; u8 idx, w; } hit[128];
  int n = 0;
  for (int k = 0; k < 128; k++) {
    int i = (first + k) & 127;
    u8 hi = g.oam[512 + (i >> 2)] >> (i & 3) * 2;
    int x = g.oam[i * 4] | (hi & 1) << 8;
    const u8 *sz = k_obj_size[g.obsel >> 5][hi >> 1 & 1];
    int row = (line - 1 - g.oam[i * 4 + 1]) & 0xff;
    if (row >= sz[1]) continue;
    if (x >= 256 + E) x -= 512;
    if (x <= -E - sz[0]) continue;
    if (n == max_obj) { g.obj_range_over = true; break; }
    hit[n].x = x; hit[n].row = row; hit[n].idx = i; hit[n++].w = sz[0];
  }
  // Tiles are fetched starting from the last sprite in range; what does not fit is dropped.
  static PER_VIEW struct { s16 x; u8 pix[8], pal, prio, shade, effect; } tiles[1024];
  int nt = 0;
  for (int k = n - 1; k >= 0; k--) {
    const u8 *o = &g.oam[hit[k].idx * 4];
    int w = hit[k].w, row = hit[k].row, attr = o[3];
    if (attr & 0x80) row = row < w ? w - 1 - row : w + (w - 1 - (row - w));
    int cols = w >> 3, tile = o[2] | (attr & 1) << 8;
    bool shade = g_opt.lights && lights_shadow(tile, attr >> 1 & 7), dull = g_opt.lights && lights_dull(tile, attr >> 1 & 7);
    const bool drift = g_opt.chase && chase_drifter(hit[k].idx, tile);
    int move = wide_sprite_drifts(hit[k].idx, tile) ? wide_drifter_x(hit[k].idx, hit[k].x) - hit[k].x : wide_sprite_shift(hit[k].x);
    for (int c = 0; c < cols; c++) {
      int sx = hit[k].x + c * 8;
      if (sx <= -8 - E || sx >= 256 + E) continue;
      if (nt == max_tiles) { g.obj_time_over = true; goto fetched; }
      if (g_opt.skip_render) { nt++; continue; }
      int col = attr & 0x40 ? cols - 1 - c : c;
      int t = ((o[2] + (row >> 3 << 4)) & 0xf0) | ((o[2] + col) & 0xf);
      u32 a = ((g.obsel & 7) << 13) + (t << 4) + (row & 7);
      if (attr & 1) a += ((g.obsel >> 3 & 3) + 1) << 12;
      decode_tile(tiles[nt].pix, a, 4, attr & 0x40);
      tiles[nt].x = sx + move;
      tiles[nt].shade = shade;
      tiles[nt].effect = (dull ? DULL : 0) | (drift ? DRIFT : 0);
      tiles[nt].pal = attr >> 1 & 7; tiles[nt++].prio = attr >> 4 & 3;
    }
  }
fetched:
  if (g_opt.skip_render) return;
  int left = wide_sprites() ? 0 : E;
  memset(s_line, 0, W * sizeof *s_line);
  for (int k = 0; k < nt; k++) // later tiles belong to sprites further in front
    for (int c = 0; c < 8; c++) {
      int i = tiles[k].x + c + E;
      if (i < left || i >= W - left || !tiles[k].pix[c]) continue;
      if (tiles[k].shade) { s_shade[i] = 1; continue; }
      s_line[i] = OPAQUE | (tiles[k].pal < 4 ? NOMATH : 0) | cg(128 + tiles[k].pal * 16 + tiles[k].pix[c]) | INDEX(128 + tiles[k].pal * 16 + tiles[k].pix[c]);
      s_obj_prio[i] = tiles[k].prio;
      s_effect[i] = tiles[k].effect;
    }
}
static void merge_sprites(const u8 z[4]) {
  u8 mask[MAX_W];
  bool windowed = window_mask(L_OBJ, mask);
  for (int s = 0; s < 2; s++) {
    if (!((s ? g.ts : s_tm) >> 4 & 1)) continue;
    bool use = windowed && ((s ? g.tsw : g.tmw) >> 4 & 1);
    Pixel *dst = s ? s_sub : s_main;
    for (int i = 0; i < W; i++) {
      u32 c = s_line[i];
      if (!(c & OPAQUE) || (use && mask[i]) || z[s_obj_prio[i]] <= dst[i].z) continue;
      dst[i] = (Pixel){c & 0x7fff, z[s_obj_prio[i]], c & NOMATH ? 0xff : L_OBJ, c >> 16};
    }
  }
}

// ---- composition --------------------------------------------------------------------------------
static inline u16 blend(u16 a, u16 b, bool sub, bool half) {
  int r = 0;
  for (int s = 0; s < 15; s += 5) {
    int x = a >> s & 31, y = b >> s & 31, v = sub ? x - y : x + y;
    if (v < 0) v = 0;
    if (half) v >>= 1;
    if (v > 31) v = 31;
    r |= v << s;
  }
  return r;
}

static void record_line(int line);
static void render_line(int line);

void ppu_line(int line) {
  if (line == 1) wide_begin_frame();
  if (line == 1) g_light_back = 0;
  if (line == 1 && g_opt.lights) lights_begin_frame();
  if (line == 1 && g_opt.chase) chase_begin_frame();
  if (g_opt.interpolate) record_line(line);
  render_line(line);
  if (line == ppu_height() && g_opt.lights) lights_end_frame();
  if (line == ppu_height() && g_opt.chase) chase_end_frame();
}

static void draw_sprites(int line);

static void render_line(int line) {
  E = g_opt.extra;
  W = SCREEN_W + 2 * E;
  u32 *out = g_fb[line - 1];
  if (g.inidisp & 0x80) { if (!g_opt.skip_render) memset(out, 0, W * sizeof *out); return; }

  if (g_opt.skip_render) {
    if ((g.tm | g.ts) & 0x10) draw_sprites(line); // the game can observe the overflow flags
    if (g_opt.defer_chase && line == ppu_height()) {
      chase_apply(W, line);
      if (g_opt.lights) lights_apply(W, line);
    }
    return;
  }

  if (g_opt.lights) memset(s_shade, 0, W);
  int mode = g.bgmode & 7;
  bool hires = mode == 5 || mode == 6 || (g.setini & 8);
  const bool art = wide_backdrop();
  for (int i = 0; i < W; i++) {
    s_main[i] = (Pixel){art ? wide_backdrop_color(i - E, line) : g.cgram[0], 0, L_BACK, 0};
    s_sub[i] = (Pixel){g.fixed_color, 0, L_BACK, 0};
  }
  s_tm = g.tm | (wide_whole_wall() ? 2 : 0);
  u8 on = s_tm | g.ts;
  #define BG(n, bpp, lo, hi) if (on >> (n) & 1) { draw_bg(n, bpp, line, mode); merge(n, lo, hi); }
  static const u8 z01[4] = {3, 6, 9, 12}, z2[4] = {2, 4, 6, 8}, z7[4] = {2, 4, 6, 7};
  const u8 *zs = z2;
  switch (mode) {
    case 0: BG(0, 2, 8, 11) BG(1, 2, 7, 10) BG(2, 2, 2, 5) BG(3, 2, 1, 4) zs = z01; break;
    case 1: BG(0, 4, 8, 11) BG(1, 4, 7, 10) BG(2, 2, 2, (g.bgmode & 8 ? 13 : 5)) zs = z01; break;
    case 2: BG(0, 4, 3, 7) BG(1, 4, 1, 5) break;
    case 3: BG(0, 8, 3, 7) BG(1, 4, 1, 5) break;
    case 4: BG(0, 8, 3, 7) BG(1, 2, 1, 5) break;
    case 5: BG(0, 4, 3, 7) BG(1, 2, 1, 5) break;
    case 6: BG(0, 4, 3, 7) break;
    case 7:
      if (on & 1) { draw_mode7(0, line); merge(0, 3, 3); }
      if ((g.setini & 0x40) && (on & 2)) { draw_mode7(1, line); merge(1, 1, 5); }
      zs = z7;
      break;
  }
  if (on & 0x10) { draw_sprites(line); merge_sprites(zs); }

  u8 win[MAX_W];
  window_mask(L_MATH, win);
  int clip = g.cgwsel >> 6, prevent = g.cgwsel >> 4 & 3, bright = g.inidisp & 15;
  static PER_VIEW u8 lut[16][32];
  if (!lut[15][31])
    for (int b = 0; b < 16; b++) for (int c = 0; c < 32; c++) lut[b][c] = ((c << 3 | c >> 2) * b + 7) / 15;
  const u8 *l = lut[bright];
  u16 *tag = g_opt.lights || g_opt.chase ? g_light_tag[line - 1] : NULL;
  if (tag) lights_line(line);
  if (g_opt.chase) chase_line(line);
  for (int i = 0; i < W; i++) {
    #define REGION(sel) ((sel) == 0 ? false : (sel) == 1 ? !win[i] : (sel) == 2 ? win[i] : true)
    bool black = REGION(clip);
    u16 c = black ? 0 : s_main[i].color;
    if (s_main[i].layer <= L_BACK && (g.cgadsub >> s_main[i].layer & 1) && !REGION(prevent)) {
      bool from_sub = g.cgwsel & 2, sub_empty = s_sub[i].layer == L_BACK;
      bool half = (g.cgadsub & 0x40) && !black && !(from_sub && sub_empty);
      c = blend(c, from_sub ? s_sub[i].color : g.fixed_color, g.cgadsub >> 7, half);
    }
    if (hires) c = blend(c, s_sub[i].color, false, true);
    if (!wide_active() && (i < E || i >= E + 256)) c = 0;
    out[i] = (u32)l[c & 31] << 16 | (u32)l[c >> 5 & 31] << 8 | l[c >> 10 & 31];
    if (tag) {
      int layer = s_main[i].layer == 0xff ? L_OBJ : s_main[i].layer;
      const bool dull = layer == L_OBJ && (s_effect[i] & DULL);
      // Smoke and bats follow the side view's scroll. They share the
      // panel's priority but must not be copied over the chase view.
      if (layer == L_OBJ && s_main[i].z == zs[3] && !(s_effect[i] & DRIFT)) layer = LIGHT_PANEL;
      tag[i] = black ? LIGHT_NONE : layer << 8 | s_main[i].index | (layer < L_OBJ && s_main[i].z > zs[2] ? LIGHT_FRONT : 0) | (s_shade[i] ? LIGHT_SHADE : 0) | (dull ? LIGHT_DULL : 0);
      g_light_under[line - 1][i] = !black && s_main[i].layer == L_BACK && (g.cgwsel & 2) && s_sub[i].layer != L_BACK ? s_sub[i].index : 0;
    }
  }
  // The chase camera lights its own surfaces before drawing the panel.
  if (tag && line == ppu_height() && !(g_opt.chase && chase_apply(W, line)) && g_opt.lights) lights_apply(W, line);
}

// ---- motion interpolation -------------------------------------------------------------------------
// The registers inidisp .. fixed_color are contiguous in Snes and describe a line completely.
#define REGS_OFS offsetof(Snes, inidisp)
#define REGS_SIZE (offsetof(Snes, hlatch) - REGS_OFS)
enum { MAX_LISTS = 4, UPLOAD_LINES = 8 };
typedef struct { int dx, dy; bool known; } Motion; // since the previous frame
typedef struct {
  u8 regs[MAX_H + 1][REGS_SIZE];
  u16 cgram[MAX_H + 1][256]; // menus change colors from line to line
  // The two-player split screen loads a second sprite list for the lower view.
  struct { int line; u8 oam[544]; Motion motion[128]; } lists[MAX_LISTS];
  int num_lists;
} Recording;
static PER_VIEW Recording (*p_rec)[2];
#define s_rec (*p_rec)
static PER_VIEW int s_cur;
enum { MAX_MOTION = 32 }; // larger steps are cuts, not motion

static void track_sprites(void);

static void record_line(int line) {
  if (line == 1) s_rec[s_cur ^= 1].num_lists = 0;
  Recording *rec = &s_rec[s_cur];
  int n = rec->num_lists;
  if (!n || memcmp(rec->lists[n - 1].oam, g.oam, sizeof g.oam)) {
    // an upload takes a few lines; its intermediate states are not lists of their own
    if (n < 2 || line - rec->lists[n - 1].line >= UPLOAD_LINES) {
      if (n < MAX_LISTS) rec->num_lists = ++n;
      rec->lists[n - 1].line = line;
    }
    memcpy(rec->lists[n - 1].oam, g.oam, sizeof g.oam);
  }
  memcpy(rec->regs[line], (u8 *)&g + REGS_OFS, REGS_SIZE);
  memcpy(rec->cgram[line], g.cgram, sizeof g.cgram);
  if (line == ppu_height()) track_sprites();
}

static int wrap(int d, int period) { d &= period - 1; return d >= period / 2 ? d - period : d; }
static int round_div(double v) { return (int)(v < 0 ? v - 0.5 : v + 0.5); }

typedef struct { int x, y, size, period; u16 key; bool visible; } Obj;
static Obj get_obj(const u8 *oam, int i) {
  u8 hi = oam[512 + (i >> 2)] >> (i & 3) * 2;
  Obj o = {oam[i * 4] | (hi & 1) << 8, oam[i * 4 + 1], hi >> 1 & 1, 512, (u16)(oam[i * 4 + 2] | (oam[i * 4 + 3] & 0xcf) << 8), false};
  if (wide_sprite_drifts(i, o.key & 0x1ff)) o.period = 256;
  o.visible = o.y < 224 || o.y >= 240;
  return o;
}

// The game re-sorts its sprites every frame, so a sprite is followed by its picture
// number. That alone is not enough for the bikes: when one changes its pose, the same
// numbers stand for other pieces in other places. The pieces of an object are therefore
// moved together: as they agree, or else as the object moved in the frame before.
enum { PIECE_REACH = 24 }; // distance between neighbouring pieces of an object, at most
static int distance(const Obj *a, const Obj *b) { // of the larger axis
  int x = abs(wrap(a->x - b->x, a->period)), y = abs(wrap(a->y - b->y, 256));
  return x > y ? x : y;
}
static bool same_palette(const Obj *a, const Obj *b) { return !((a->key ^ b->key) & 0x0e00); }
static bool similar(const Motion *a, const Motion *b) { return abs(a->dx - b->dx) <= 4 && abs(a->dy - b->dy) <= 4; }

static Motion object_motion(const Obj *piece, const Motion *found, int n, const Obj *prev, const Motion *before) {
  Motion most = {0}, last = {0};
  int votes = 0, nearest = PIECE_REACH + 1;
  for (int i = 0; i < n; i++) {
    int same = 0;
    for (int k = 0; k < n; k++) same += found[i].known && found[k].known && found[i].dx == found[k].dx && found[i].dy == found[k].dy;
    if (same > votes) { votes = same; most = found[i]; }
  }
  if (votes == n) return most;
  for (int k = 0; k < 128; k++)
    for (int i = 0; before[k].known && i < n; i++) {
      if (!same_palette(&prev[k], &piece[i])) break;
      int d = distance(&prev[k], &piece[i]);
      if (d < nearest) { nearest = d; last = before[k]; }
    }
  return votes * 2 > n && last.known && similar(&most, &last) ? most : last;
}

static void track_list(const u8 *prev, const Motion *before, const u8 *cur, Motion *motion) {
  bool used[128] = {0};
  Motion found[128] = {{0}};
  Obj a[128], b[128];
  for (int i = 0; i < 128; i++) { a[i] = get_obj(prev, i); b[i] = get_obj(cur, i); }
  for (int i = 0; i < 128; i++) {
    if (!b[i].visible) continue;
    int best = -1, best_d = 2 * MAX_MOTION;
    for (int k = 0; k < 128; k++) {
      if (used[k] || !a[k].visible || a[k].key != b[i].key || a[k].size != b[i].size) continue;
      int ex = abs(wrap(b[i].x - a[k].x, b[i].period)), ey = abs(wrap(b[i].y - a[k].y, 256));
      if (ex <= MAX_MOTION && ey <= MAX_MOTION && ex + ey < best_d) { best = k; best_d = ex + ey; }
    }
    if (best < 0) continue;
    used[best] = true;
    found[i] = (Motion){wrap(b[i].x - a[best].x, b[i].period), wrap(b[i].y - a[best].y, 256), true};
  }
  for (int i = 0, end; i < 128; i = end) {
    end = i + 1;
    if (!b[i].visible) { motion[i] = (Motion){0}; continue; }
    // an object is a run of neighbours in the list that also touch on the screen
    for (bool touches = true; touches && end < 128 && b[end].visible && same_palette(&b[i], &b[end]); end += touches) {
      touches = false;
      for (int k = i; k < end && !touches; k++) touches = distance(&b[k], &b[end]) <= PIECE_REACH;
    }
    Motion m = object_motion(b + i, found + i, end - i, a, before);
    for (int k = i; k < end; k++) motion[k] = m;
  }
}

static void track_sprites(void) {
  const Recording *was = &s_rec[s_cur ^ 1];
  Recording *is = &s_rec[s_cur];
  for (int l = 0; l < is->num_lists; l++)
    if (was->num_lists == is->num_lists) track_list(was->lists[l].oam, was->lists[l].motion, is->lists[l].oam, is->lists[l].motion);
    else memset(is->lists[l].motion, 0, sizeof is->lists[l].motion);
}

static void interpolate_sprites(const u8 *cur, const Motion *motion, double back) {
  memcpy(g.oam, cur, sizeof g.oam);
  for (int i = 0; i < 128; i++) {
    if (!motion[i].known) continue;
    Obj o = get_obj(cur, i);
    int x = (o.x - round_div(motion[i].dx * back)) & 0x1ff;
    g.oam[i * 4] = (u8)x;
    g.oam[i * 4 + 1] = (u8)(o.y - round_div(motion[i].dy * back));
    u8 *hi = &g.oam[512 + (i >> 2)];
    int bit = (i & 3) * 2;
    *hi = (*hi & ~(1 << bit)) | (x >> 8) << bit;
  }
}

void ppu_interpolate(double t) {
  static PER_VIEW u8 regs[REGS_SIZE], oam[544];
  static PER_VIEW u16 cgram[256];
  bool range = g.obj_range_over, time = g.obj_time_over;
  double back = 1 - (t < 0 ? 0 : t > 1 ? 1 : t);
  g_light_back = (float)back;
  memcpy(regs, (u8 *)&g + REGS_OFS, REGS_SIZE);
  memcpy(oam, g.oam, sizeof oam);
  memcpy(cgram, g.cgram, sizeof cgram);
  const Recording *is = &s_rec[s_cur];
  int h = ppu_height(), list = 0;
  for (int line = 1; line <= h; line++) {
    if (list < is->num_lists && is->lists[list].line <= line) {
      interpolate_sprites(is->lists[list].oam, is->lists[list].motion, back);
      list++;
    }
    const u8 *prev = s_rec[s_cur ^ 1].regs[line], *cur = s_rec[s_cur].regs[line];
    memcpy((u8 *)&g + REGS_OFS, cur, REGS_SIZE);
    memcpy(g.cgram, is->cgram[line], sizeof g.cgram);
    #define PREV(field) (prev + offsetof(Snes, field) - REGS_OFS)
    if (*PREV(bgmode) == g.bgmode && !memcmp(PREV(bgsc), g.bgsc, sizeof g.bgsc)) {
      u16 ph[4], pv[4];
      memcpy(ph, PREV(bghofs), sizeof ph);
      memcpy(pv, PREV(bgvofs), sizeof pv);
      for (int bg = 0; bg < 4; bg++) {
        int dx = wrap(g.bghofs[bg] - ph[bg], 1024), dy = wrap(g.bgvofs[bg] - pv[bg], 1024);
        if (dx > MAX_MOTION || dx < -MAX_MOTION || dy > MAX_MOTION || dy < -MAX_MOTION) continue;
        g.bghofs[bg] = (g.bghofs[bg] - round_div(dx * back)) & 0x3ff;
        g.bgvofs[bg] = (g.bgvofs[bg] - round_div(dy * back)) & 0x3ff;
      }
    }
    render_line(line);
  }
  memcpy((u8 *)&g + REGS_OFS, regs, REGS_SIZE);
  memcpy(g.oam, oam, sizeof oam);
  memcpy(g.cgram, cgram, sizeof cgram);
  g.obj_range_over = range;
  g.obj_time_over = time;
}

void ppu_make_room(void) { MAKE_ROOM(g_fb_room); MAKE_ROOM(p_rec); }

// ---- registers -----------------------------------------------------------------------------------
static bool vram_locked(void) { return !(g.inidisp & 0x80) && g.vpos < (g.setini & 4 ? 240 : 225); }
static u16 vram_addr(void) {
  u16 a = g.vmadd;
  switch (g.vmain >> 2 & 3) {
    case 1: a = (a & 0xff00) | (a & 0x1f) << 3 | (a >> 5 & 7); break;
    case 2: a = (a & 0xfe00) | (a & 0x3f) << 3 | (a >> 6 & 7); break;
    case 3: a = (a & 0xfc00) | (a & 0x7f) << 3 | (a >> 7 & 7); break;
  }
  return a & 0x7fff;
}
static void vram_step(bool high) {
  static const u8 inc[4] = {1, 32, 128, 128};
  if ((g.vmain >> 7) == high) g.vmadd += inc[g.vmain & 3];
}
static void oam_reload(void) { g.oam_addr = (g.oamadd & 0x1ff) << 1; }
void ppu_vblank_start(void) { if (!(g.inidisp & 0x80)) oam_reload(); }

static void latch_counters(void) {
  g.hlatch = (u16)((g.clk - g.line_start) >> 2);
  g.vlatch = g.vpos;
  g.counter_latched = 1;
}

u8 ppu_read(u8 r) {
  switch (r) {
    case 0x34: case 0x35: case 0x36: return g.ppu1_mdr = (u32)(g.m7[0] * (s8)(g.m7[1] >> 8)) >> (r - 0x34) * 8;
    case 0x37: latch_counters(); return g.mdr;
    case 0x38: {
      u16 a = g.oam_addr;
      g.oam_addr = (a + 1) & 0x3ff;
      return g.ppu1_mdr = a & 0x200 ? g.oam[0x200 | (a & 0x1f)] : g.oam[a];
    }
    case 0x39: { u8 v = (u8)g.vram_buf; if (!(g.vmain & 0x80)) { g.vram_buf = g.vram[vram_addr()]; } vram_step(false); return g.ppu1_mdr = v; }
    case 0x3a: { u8 v = g.vram_buf >> 8; if (g.vmain & 0x80) { g.vram_buf = g.vram[vram_addr()]; } vram_step(true); return g.ppu1_mdr = v; }
    case 0x3b: {
      u8 v = g.cg_flip ? (g.cgram[g.cgadd] >> 8 | (g.ppu2_mdr & 0x80)) : (u8)g.cgram[g.cgadd];
      if (g.cg_flip) g.cgadd++;
      g.cg_flip ^= 1;
      return g.ppu2_mdr = v;
    }
    case 0x3c: g.hflip ^= 1; return g.ppu2_mdr = g.hflip ? (u8)g.hlatch : (g.hlatch >> 8 & 1) | (g.ppu2_mdr & 0xfe);
    case 0x3d: g.vflip ^= 1; return g.ppu2_mdr = g.vflip ? (u8)g.vlatch : (g.vlatch >> 8 & 1) | (g.ppu2_mdr & 0xfe);
    case 0x3e: return g.ppu1_mdr = g.obj_time_over << 7 | g.obj_range_over << 6 | (g.ppu1_mdr & 0x10) | 1;
    case 0x3f: {
      u8 v = (g.frame & 1) << 7 | g.counter_latched << 6 | (g.ppu2_mdr & 0x20) | g_pal << 4 | 3;
      g.hflip = g.vflip = g.counter_latched = 0;
      return g.ppu2_mdr = v;
    }
  }
  return g.mdr;
}

void ppu_write(u8 r, u8 v) {
  switch (r) {
    case 0x00:
      if ((g.inidisp & 0x80) && g.vpos == (g.setini & 4 ? 240 : 225)) oam_reload();
      g.inidisp = v; break;
    case 0x01: g.obsel = v; break;
    case 0x02: g.oamadd = (g.oamadd & 0xff00) | v; oam_reload(); break;
    case 0x03: g.oamadd = (g.oamadd & 0xff) | v << 8; oam_reload(); break;
    case 0x04: {
      u16 a = g.oam_addr;
      g.oam_addr = (a + 1) & 0x3ff;
      if (a & 0x200) g.oam[0x200 | (a & 0x1f)] = v;
      else if (a & 1) { g.oam[a & ~1] = g.oam_latch; g.oam[a] = v; }
      else g.oam_latch = v;
      break;
    }
    case 0x05: g.bgmode = v; break;
    case 0x06: g.mosaic = v; break;
    case 0x07: case 0x08: case 0x09: case 0x0a: g.bgsc[r - 7] = v; break;
    case 0x0b: g.bgnba[0] = v & 15; g.bgnba[1] = v >> 4; break;
    case 0x0c: g.bgnba[2] = v & 15; g.bgnba[3] = v >> 4; break;
    case 0x0d: case 0x0f: case 0x11: case 0x13:
      g.bghofs[(r - 0x0d) >> 1] = (v << 8 | (g.bgofs_latch & ~7) | (g.bgofs_latch2 & 7)) & 0x3ff;
      g.bgofs_latch = g.bgofs_latch2 = v;
      if (r == 0x0d) { g.m7h = v << 8 | g.m7_latch; g.m7_latch = v; }
      break;
    case 0x0e: case 0x10: case 0x12: case 0x14:
      g.bgvofs[(r - 0x0e) >> 1] = (v << 8 | g.bgofs_latch) & 0x3ff;
      g.bgofs_latch = v;
      if (r == 0x0e) { g.m7v = v << 8 | g.m7_latch; g.m7_latch = v; }
      break;
    case 0x15: g.vmain = v; break;
    case 0x16: g.vmadd = (g.vmadd & 0xff00) | v; g.vram_buf = g.vram[vram_addr()]; break;
    case 0x17: g.vmadd = (g.vmadd & 0xff) | v << 8; g.vram_buf = g.vram[vram_addr()]; break;
    case 0x18:
      if (!vram_locked()) { u16 *p = &g.vram[vram_addr()]; *p = (*p & 0xff00) | v; }
      vram_step(false); break;
    case 0x19:
      if (!vram_locked()) { u16 *p = &g.vram[vram_addr()]; *p = (*p & 0xff) | v << 8; }
      vram_step(true); break;
    case 0x1a: g.m7sel = v; break;
    case 0x1b: case 0x1c: case 0x1d: case 0x1e: g.m7[r - 0x1b] = v << 8 | g.m7_latch; g.m7_latch = v; break;
    case 0x1f: g.m7x = v << 8 | g.m7_latch; g.m7_latch = v; break;
    case 0x20: g.m7y = v << 8 | g.m7_latch; g.m7_latch = v; break;
    case 0x21: g.cgadd = v; g.cg_flip = 0; break;
    case 0x22:
      if (g.cg_flip) g.cgram[g.cgadd++] = (v & 0x7f) << 8 | g.cg_latch; else g.cg_latch = v;
      g.cg_flip ^= 1; break;
    case 0x23: g.w12sel = v; break;
    case 0x24: g.w34sel = v; break;
    case 0x25: g.wobjsel = v; break;
    case 0x26: case 0x27: case 0x28: case 0x29: g.wh[r - 0x26] = v; break;
    case 0x2a: g.wbglog = v; break;
    case 0x2b: g.wobjlog = v; break;
    case 0x2c: g.tm = v; break;
    case 0x2d: g.ts = v; break;
    case 0x2e: g.tmw = v; break;
    case 0x2f: g.tsw = v; break;
    case 0x30: g.cgwsel = v; break;
    case 0x31: g.cgadsub = v; break;
    case 0x32:
      if (v & 0x20) g.fixed_color = (g.fixed_color & ~0x001f) | (v & 31);
      if (v & 0x40) g.fixed_color = (g.fixed_color & ~0x03e0) | (v & 31) << 5;
      if (v & 0x80) g.fixed_color = (g.fixed_color & ~0x7c00) | (v & 31) << 10;
      break;
    case 0x33: g.setini = v; break;
  }
}
