// Widescreen support for the race view.
//
// The game keeps a 512x512 window of the track in VRAM and only streams what the
// original 256-pixel picture needs. The extra columns are therefore looked up in
// the decompressed level data in work RAM, without touching the game's state.
//
// Sprites are clipped piece by piece when the game assembles its object list, so
// the limits of those comparisons are widened in the loaded ROM image (the
// recompiled code reads these operands from there, see config/*.live).
//
//   camera (one per player)   $1c18/$1c1a, $1c48/$1c4a
//   BG1 block map             7f:4000, 128x64 words, block number << 5
//   BG2 block map             7f:cc00, 128x64 bytes, block number
//   block definitions         7f:8000, 4x4 tilemap entries each (32x32 pixels)
#include "snes.h"
#include "widescreen.h"

enum { CAMERA = 0x1c18, CAMERA_STRIDE = 0x30, WORLD_W = 4096, WORLD_H = 2048 };

static bool s_active;

static const u16 k_clip_tests[2][4] = {{0x9e87, 0x9eff, 0x9f5b, 0x9fd3}, {0x9fa9, 0xa021, 0xa07d, 0xa0f5}}; // bank $80

void wide_configure(u8 *rom, int extra) {
  static const u16 k_left[4] = {0xfff0, 0xffe0, 0xfff0, 0xffe0};
  g_opt.extra = extra < 0 ? 0 : extra > MAX_EXTRA ? MAX_EXTRA : extra;
  for (int i = 0; i < 4; i++) {
    u8 *p = rom + (k_clip_tests[g_pal][i] & 0x7fff); // CMP #right / BCC / CMP #left
    if (p[0] != 0xc9 || p[5] != 0xc9) continue;
    u16 right = 0x100 + g_opt.extra, left = k_left[i] - g_opt.extra;
    p[1] = (u8)right; p[2] = right >> 8;
    p[6] = (u8)left; p[7] = left >> 8;
  }
}

static int ram16(u32 a) { return g.wram[a] | g.wram[a + 1] << 8; }

u16 wide_tile(int bg, int wx, int wy) {
  wx &= WORLD_W - 1;
  wy &= WORLD_H - 1;
  int cell = (wy >> 5) * 128 + (wx >> 5);
  int block = bg == 0 ? ram16(0x14000 + cell * 2) : g.wram[0x1cc00 + cell] << 5;
  return ram16(0x18000 + ((block + (wy >> 3 & 3) * 8 + (wx >> 3 & 3) * 2) & 0x7fff));
}

static int nearest(int ref, int v, int period) { // value congruent to v that is closest to ref
  int d = (v - ref) & (period - 1);
  return ref + (d >= period / 2 ? d - period : d);
}

// In split screen each player has a 512x256 tilemap (the second one at VRAM $0800)
// and the lower view starts at line 112. A single view uses one 512x512 tilemap.
static bool split_view(int bg) { return (g.bgsc[bg] & 3) == 1; }

void wide_origin(int bg, int *wx, int *wy) {
  bool split = split_view(bg);
  int p = split && (g.bgsc[bg] & 8) ? 1 : 0;
  int cx = ram16(CAMERA + p * CAMERA_STRIDE), cy = ram16(CAMERA + 2 + p * CAMERA_STRIDE) - (p ? 112 : 0);
  *wx = nearest(cx, g.bghofs[bg], 512);
  *wy = nearest(cy, g.bgvofs[bg], split ? 256 : 512);
}

static bool lookup_matches_screen(void) {
  int size = g.bgsc[0] & 3;
  if ((g.bgmode & 7) != 1 || (size != 3 && size != 1) || (g.bgsc[1] & 3) != size) return false;
  int good = 0, used = 0, bottom = size == 1 ? 104 : 208;
  for (int bg = 0; bg < 2; bg++) {
    int ox, oy;
    wide_origin(bg, &ox, &oy);
    for (int y = 8; y < bottom; y += 24)
      for (int x = 4; x < 252; x += 24) {
        int tx = (ox + x) >> 3 & 63, ty = (oy + y) >> 3 & (size == 3 ? 63 : 31);
        u32 a = ((g.bgsc[bg] & 0xfc) << 8) + ((ty & 31) << 5 | (tx & 31)) + (tx & 32 ? 0x400 : 0) + (ty & 32 ? 0x800 : 0);
        u16 shown = g.vram[a & 0x7fff], expect = wide_tile(bg, ox + x, oy + y);
        used += (shown | expect) != 0;
        good += shown == expect && shown;
      }
  }
  return used >= bottom / 9 && good * 10 >= used * 9;
}

// The attract mode shows the track through a BG3 stencil that is only as wide as
// the original picture. The HUD, which also lives on BG3, leaves the corners free.
static bool bg3_opaque(int x, int y) {
  int px = x + g.bghofs[2], py = y + g.bgvofs[2];
  u32 a = ((g.bgsc[2] & 0xfc) << 8) + ((py >> 3 & 31) << 5 | (px >> 3 & 31));
  u16 t = g.vram[a & 0x7fff];
  int fy = t & 0x8000 ? 7 - (py & 7) : py & 7, fx = t & 0x4000 ? px & 7 : 7 - (px & 7);
  u16 row = g.vram[(((g.bgnba[2] & 7) << 12) + (t & 0x3ff) * 8 + fy) & 0x7fff];
  return (row >> fx | row >> (fx + 8)) & 1;
}
static bool stencil_active(void) {
  return (g.tm & 4) && bg3_opaque(4, 4) && bg3_opaque(251, 4) && bg3_opaque(4, 220) && bg3_opaque(251, 220);
}

void wide_begin_frame(void) { s_active = g_opt.extra && lookup_matches_screen() && !stencil_active(); }
bool wide_active(void) { return s_active; }
