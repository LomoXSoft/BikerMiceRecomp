// Widescreen support.
//
// Races: the game keeps a 512x512 window of the track in VRAM and only streams what
// the original 256-pixel picture needs. The extra columns are therefore looked up in
// the decompressed level data in work RAM, without touching the game's state.
//
// Menus: their art ends at the edges of the original picture. wide_source() continues
// it: every pixel of the margins is taken from a fitting place inside the picture.
//
// Sprites are clipped piece by piece when the game assembles its object list, so
// the limits of those comparisons are widened in the loaded ROM image (the
// recompiled code reads these operands from there, see config/*.live).
//
//   screen, step within it    $3a, $80
//   camera (one per player)   $1c18/$1c1a, $1c48/$1c4a
//   BG1 block map             7f:4000, 128x64 words, block number << 5
//   BG2 block map             7f:cc00, 128x64 bytes, block number
//   block definitions         7f:8000, 4x4 tilemap entries each (32x32 pixels)
//   letters of the demo       7e:c000 tilemap entries, 7e:c140 columns: runs of
//                             (count, entry) or $80 | entry, $7f at the end
//     next column             $70 offset, $7e number, bit 0 of $72: not written yet
#include <stdlib.h>
#include <string.h>
#include "snes.h"
#include "widescreen.h"
#include "scenery.h"
#include "art.h"

enum { CAMERA = 0x1c18, CAMERA_STRIDE = 0x30, WORLD_W = 4096, WORLD_H = 2048 };

typedef enum {
  S_CLOSED, // margins stay black
  S_PLAIN,  // nothing to continue but the backdrop and mode 7
  S_LOGO, S_IRIS, S_TITLE, S_SELECT, S_COURSES, S_WALL, S_GARAGE, S_CARD, S_CONGRATULATIONS, S_CREDITS,
  S_RACE, S_LAP_TIMES, S_ROUND_RESULT, S_DEMO, // with a track
} Screen;
static PER_VIEW Screen s_screen;
static PER_VIEW int s_camera[2][2];
static PER_VIEW bool s_unfolding, s_whole_wall, s_two_shops;

static const u16 k_clip_tests[2][4] = {{0x9e87, 0x9eff, 0x9f5b, 0x9fd3}, {0x9fa9, 0xa021, 0xa07d, 0xa0f5}}; // bank $80
// Player select: a rider who leaves gets this many frames to drive, up to $c000, which ends
// just outside the original picture. The screen itself goes by a counter of its own.
static const u16 k_leave[2][2] = {{0xd1f5, 0xd2f3}, {0xd31b, 0xd429}}; // bank $80
int wide_leave(void) { return 0xbfd7 - (g_opt.extra + 7) / 8; } // they move about 8 columns a frame

static int s_version = 1;
int wide_version(void) { return s_version; }

void wide_configure(u8 *rom, int extra) {
  s_version++;
  static const u16 k_left[4] = {0xfff0, 0xffe0, 0xfff0, 0xffe0};
  g_opt.extra = extra < 0 ? 0 : extra > MAX_EXTRA ? MAX_EXTRA : extra;
  for (int i = 0; i < 4; i++) {
    u8 *p = rom + (k_clip_tests[g_pal][i] & 0x7fff); // CMP #right / BCC / CMP #left
    if (p[0] != 0xc9 || p[5] != 0xc9) continue;
    u16 right = 0x100 + g_opt.extra, left = k_left[i] - g_opt.extra;
    p[1] = (u8)right; p[2] = right >> 8;
    p[6] = (u8)left; p[7] = left >> 8;
  }
  for (int i = 0; i < 2; i++) {
    u8 *p = rom + (k_leave[g_pal][i] & 0x7fff); // LDA #start
    if (p[0] != 0xa9) continue;
    u16 start = (u16)wide_leave();
    p[1] = (u8)start; p[2] = start >> 8;
  }
}

static int ram16(u32 a) { return g.wram[a] | g.wram[a + 1] << 8; }
static bool two_players(void) { return ram16(0x90) != 0; }

// ---- track ----------------------------------------------------------------------------
static u16 tile_of_block(int block, int wx, int wy) {
  return ram16(0x18000 + ((block + (wy >> 3 & 3) * 8 + (wx >> 3 & 3) * 2) & 0x7fff));
}
static int cell_at(int wx, int wy) { return (wy >> 5 & 63) * 128 + (wx >> 5 & 127); }

u16 wide_tile(int bg, int wx, int wy) {
  // the runway behind the results of a round is a loop between these columns
  if (s_screen == S_ROUND_RESULT && wx < 768) { wx += 1024; wy -= 512; }
  if (s_screen == S_ROUND_RESULT && wx >= 2048) { wx -= 1024; wy += 512; }
  int cell = cell_at(wx, wy);
  return tile_of_block(bg == 0 ? ram16(0x14000 + cell * 2) : g.wram[0x1cc00 + cell] << 5, wx, wy);
}

int wide_piece(int wx, int wy) { return ram16(0x14000 + cell_at(wx, wy) * 2); }

bool wide_scenery(int bg, int wx, int wy, u16 *entry) {
  int block;
  if (s_screen == S_ROUND_RESULT || !scenery_block(bg, cell_at(wx, wy), &block)) return false;
  *entry = tile_of_block(block, wx, wy) & ~0x2000; // behind everything that moves
  return true;
}
int wide_depth_color(void) { return wide_track() ? g_depth_color : -1; }
u16 wide_depth_tile(int wx, int wy) { return tile_of_block(scenery_depth_block(cell_at(wx, wy)), wx, wy); }

static int nearest(int ref, int v, int period) { // value congruent to v that is closest to ref
  int d = (v - ref) & (period - 1);
  return ref + (d >= period / 2 ? d - period : d);
}

// In split screen each player has a 512x256 tilemap (the second one at VRAM $0800)
// and the lower view starts at line 112. A single view uses one 512x512 tilemap.
static bool split_view(int bg) { return (g.bgsc[bg] & 3) == 1; }

bool wide_origin(int bg, int line, int *wx, int *wy) {
  bool split = split_view(bg);
  int p = split && (g.bgsc[bg] & 8) ? 1 : 0, period = split ? 256 : 512;
  int top = s_camera[p][1] - (p ? 112 : 0);
  *wx = nearest(s_camera[p][0], g.bghofs[bg], 512);
  *wy = nearest(top + line, g.bgvofs[bg] + line, period);
  // lines that have not unfolded yet are scrolled to an empty part of the tilemap
  int y = *wy - s_camera[p][1];
  return !s_unfolding || (y >= -72 && y < (split ? 112 : 224));
}

static u32 map_address(int bg, int tx, int ty) {
  u8 sc = g.bgsc[bg];
  u32 a = ((sc & 0xfc) << 8) + ((ty & 31) << 5 | (tx & 31));
  if ((sc & 1) && (tx & 32)) a += 0x400;
  if ((sc & 2) && (ty & 32)) a += sc & 1 ? 0x800 : 0x400;
  return a & 0x7fff;
}

static bool lookup_matches_screen(int cx, int cy) {
  int size = g.bgsc[0] & 3;
  if ((g.bgmode & 7) != 1 || (size != 3 && size != 1) || (g.bgsc[1] & 3) != size) return false;
  int good = 0, used = 0, bottom = size == 1 ? 104 : 208;
  for (int bg = 0; bg < 2; bg++)
    for (int y = 8; y < bottom; y += 24)
      for (int x = 4; x < 252; x += 24) {
        u16 shown = g.vram[map_address(bg, (cx + x) >> 3, (cy + y) >> 3)], expect = wide_tile(bg, cx + x, cy + y);
        used += (shown | expect) != 0;
        good += shown == expect && shown;
      }
  return used >= bottom / 9 && good * 10 >= used * 9;
}

static bool track_visible(void) {
  int cx = ram16(CAMERA), cy = ram16(CAMERA + 2);
  s_unfolding = false;
  // At the start of a race the picture unfolds line by line. The camera already stands
  // one screen below it then.
  if (!lookup_matches_screen(cx, cy)) {
    int screen = split_view(0) ? 112 : 224;
    // The lap times are shown over the last view of the race, but the camera is gone by then.
    if (!lookup_matches_screen(cx, cy - screen)) return lookup_matches_screen(s_camera[0][0], s_camera[0][1]);
    s_unfolding = true;
  }
  for (int p = 0; p < 2; p++) {
    s_camera[p][0] = ram16(CAMERA + p * CAMERA_STRIDE);
    s_camera[p][1] = ram16(CAMERA + p * CAMERA_STRIDE + 2) - (s_unfolding ? split_view(0) ? 112 : 224 : 0);
  }
  return true;
}

// Player select: what the map has to the right of the picture, see below.
enum { STAGE_X = 256, STAGE_Y = 896 }; // where the picture is in the map
static bool stage_entry(int bg, int tx, int ty, u16 *entry) {
  *entry = wide_tile(bg, STAGE_X + (tx - (g.bghofs[bg] >> 3)) * 8, STAGE_Y + ty * 8); // two players see a copy, 512 further
  return true;
}

// ---- letters of the demo --------------------------------------------------------------
// The track is seen through big letters that scroll by on BG3. What has left the picture
// is still in the tilemap; what comes next is read from the game's list of columns.
static PER_VIEW u16 s_letters[64][32]; // by column number, like the tilemap

static void read_letters(void) {
  int at = ram16(0x70), col = ram16(0x7e) + !(g.wram[0x72] & 1);
  for (int n = 0; n < MAX_EXTRA / 8 + 3; n++, col++) {
    u16 *out = s_letters[col & 63];
    for (int y = 0; y < 32;) {
      int count = 1, v = g.wram[(0xc140 + at) & 0xffff];
      if (v == 0x7f) { at = 0; while (y < 32) out[y++] = ram16(0xc000); break; }
      if (v & 0x80) { at++; v &= 0x7f; }
      else { count = v; v = g.wram[(0xc141 + at) & 0xffff]; at += 2; }
      while (count-- > 0 && y < 32) out[y++] = ram16(0xc000 + v * 2);
    }
  }
}

bool wide_entry(int bg, int tx, int ty, u16 *entry) {
  if (s_screen == S_SELECT) return stage_entry(bg, tx, ty, entry);
  if (s_screen != S_DEMO) return false;
  *entry = s_letters[tx & 63][ty & 31];
  return true;
}

// ---- menus ----------------------------------------------------------------------------
static int mirror(int x) { return x < 0 ? -1 - x : x > 255 ? 511 - x : x; }
// The wall of broken plaster behind the status panel, the password and the like. It goes on with
// pieces of itself, 2x2 tiles each: the rows of bricks run on, half a brick apart from one to the
// next, and every edge meets one that it also meets in the original picture.
enum { WALL_COLUMNS = MAX_EXTRA / 16, WALL_ROWS = 14, M = 32 }; // + M: mirrored
static const u8 k_wall[2][WALL_ROWS][WALL_COLUMNS][2] = { // column and row of the tile a piece is taken from
  { // left of the picture
    {{12, 22}, {20, 4}, {10, 8}, {M + 10, 8}, {25, 2}, {19, 14}},
    {{22, 0}, {9, 14}, {15, 14}, {18, 8}, {6, 10}, {10, 26}},
    {{M + 21, 2}, {M + 18, 16}, {M + 13, 12}, {M + 12, 6}, {M + 20, 2}, {M + 3, 6}},
    {{M + 13, 20}, {M + 15, 16}, {M + 20, 2}, {8, 10}, {M + 6, 18}, {20, 10}},
    {{M + 8, 16}, {17, 0}, {13, 10}, {13, 4}, {M + 4, 16}, {17, 8}},
    {{4, 8}, {M + 15, 18}, {2, 14}, {21, 4}, {M + 13, 22}, {17, 8}},
    {{9, 14}, {M + 6, 10}, {6, 6}, {21, 0}, {8, 10}, {M + 11, 14}},
    {{9, 14}, {13, 18}, {19, 18}, {17, 18}, {M + 9, 0}, {0, 14}},
    {{9, 14}, {9, 14}, {M + 10, 0}, {17, 2}, {M + 11, 14}, {M + 7, 18}},
    {{9, 14}, {9, 14}, {9, 14}, {9, 14}, {16, 18}, {M + 20, 22}},
    {{4, 20}, {6, 20}, {9, 14}, {9, 14}, {20, 8}, {22, 8}},
    {{4, 22}, {6, 22}, {20, 22}, {9, 14}, {12, 26}, {14, 26}},
    {{24, 8}, {26, 8}, {20, 24}, {22, 24}, {28, 16}, {30, 16}},
    {{24, 14}, {26, 10}, {28, 10}, {22, 26}, {24, 26}, {22, 26}},
  }, { // right of it
    {{M + 11, 6}, {M + 22, 0}, {10, 26}, {20, 10}, {26, 10}, {28, 10}},
    {{10, 26}, {M + 5, 8}, {16, 2}, {20, 12}, {22, 12}, {24, 12}},
    {{M + 6, 18}, {7, 8}, {5, 16}, {20, 14}, {28, 8}, {30, 8}},
    {{4, 18}, {9, 2}, {M + 24, 0}, {M + 6, 2}, {M + 4, 2}, {28, 16}},
    {{2, 10}, {M + 13, 12}, {M + 15, 10}, {M + 13, 22}, {M + 6, 2}, {M + 4, 2}},
    {{2, 12}, {M + 8, 12}, {M + 10, 24}, {M + 20, 4}, {22, 4}, {M + 6, 2}},
    {{M + 18, 12}, {M + 4, 4}, {0, 14}, {19, 2}, {20, 2}, {15, 16}},
    {{6, 20}, {M + 13, 22}, {M + 9, 18}, {M + 8, 16}, {8, 16}, {M + 8, 22}},
    {{14, 0}, {M + 22, 2}, {14, 20}, {22, 4}, {8, 22}, {M + 12, 0}},
    {{4, 4}, {8, 24}, {15, 16}, {M + 10, 14}, {M + 4, 18}, {17, 0}},
    {{4, 6}, {25, 0}, {M + 15, 14}, {7, 4}, {18, 18}, {M + 21, 6}},
    {{6, 2}, {M + 19, 6}, {16, 10}, {2, 14}, {11, 4}, {9, 18}},
    {{17, 8}, {M + 17, 2}, {2, 14}, {20, 6}, {7, 14}, {14, 18}},
    {{M + 16, 2}, {M + 15, 10}, {M + 20, 2}, {M + 10, 8}, {12, 6}, {M + 18, 6}},
  },
};
static void wall_source(int *x, int *y) { // x in the tilemap, y on the screen
  if (*x >= 0 && *x < 256) return;
  int at = *x < 0 ? *x + MAX_EXTRA : *x - 256;
  int line = (*y + g.bgvofs[1]) & 255; // two players have a wall each, 256 lines apart
  if (at < 0 || at >= MAX_EXTRA || line >= WALL_ROWS * 16) { *x = mirror(*x); return; }
  const u8 *piece = k_wall[*x > 0][line / 16][at / 16];
  *x = (piece[0] % M) * 8 + (piece[0] >= M ? 15 - at % 16 : at % 16);
  *y += piece[1] * 8 + line % 16 - line;
}

// Player select: a stage with a crowd behind it, a runway to the upper right and more crowd in
// front, partly as shadows. The game keeps the scene in a map like a track's, and the picture is
// a square of it. To the right the map goes on: the runway with its arrows, fireworks in the
// sky, the end of the crowd. To the left it has nothing, and the crowd goes on with pieces of
// itself, in the steps that it repeats in itself. So does the crowd that two players have at
// the lower right, where the map of one player has a starry sky.
// In tiles of the tilemap; later pieces cover earlier ones. FLIP is a mirror image, FILL one tile all over.
typedef struct { enum { COPY, FLIP, FILL } how; struct { s8 x, y, w, h; } to; u8 x, y; } Patch;
static const Patch k_stage[] = {
    // left: people behind the stage
    {FILL, {-12, 0, 12, 32}, 0, 26}, {COPY, {-12, 0, 6, 2}, 0, 1}, {COPY, {-5, 0, 2, 2}, 8, 3},
    {COPY, {-6, 2, 6, 5}, 0, 0}, {COPY, {-12, 2, 6, 5}, 6, 2}, {COPY, {-9, 7, 3, 3}, 1, 7},
    {COPY, {-12, 11, 4, 3}, 0, 8}, {COPY, {-8, 11, 3, 2}, 9, 3}, {COPY, {-6, 8, 2, 2}, 8, 3},
    {COPY, {-4, 11, 4, 7}, 4, 7}, {COPY, {-4, 18, 4, 1}, 12, 10}, {COPY, {-8, 15, 4, 5}, 8, 7},
    {COPY, {-12, 19, 4, 7}, 4, 7},
    // right, two players: the crowd under the second portrait
    {COPY, {32, 25, 1, 1}, 15, 3}, {FILL, {32, 26, 12, 6}, 0, 26}, {COPY, {33, 26, 4, 1}, 0, 21},
    {FLIP, {36, 25, 1, 1}, 15, 3}, {FLIP, {37, 25, 1, 1}, 14, 3}, {FILL, {38, 25, 6, 1}, 0, 26},
    {COPY, {36, 26, 1, 1}, 0, 26}, {COPY, {38, 24, 4, 1}, 0, 21}, {COPY, {42, 24, 2, 1}, 0, 21},
    {COPY, {33, 28, 2, 2}, 24, 29}, {COPY, {40, 27, 3, 2}, 3, 3}, {COPY, {37, 29, 3, 1}, 9, 6},
};
// The crowd in front, as shadows. It rises a little, to stand before the legs of the people behind it.
static const Patch k_shadows[] = {
    {FLIP, {-12, 16, 6, 12}, 5, 20}, {FILL, {-12, 28, 6, 4}, 0, 31}, {COPY, {-6, 16, 2, 12}, 5, 20},
    {FILL, {-6, 28, 2, 4}, 0, 31}, {COPY, {-4, 15, 4, 12}, 4, 20}, {FILL, {-4, 27, 4, 5}, 0, 31},
};
enum { SIDE = MAX_EXTRA / 8, SHADOWS_Y = 160 }; // the shadows of the map begin at this line of the picture
static PER_VIEW u16 s_patched[2][32][2 * SIDE]; // the tile to take, + 1; 0: nothing there

static void lay_patches(u16 (*out)[2 * SIDE], const Patch *p, int n) {
  for (; n--; p++)
    for (int j = 0; j < p->to.h; j++)
      for (int i = 0; i < p->to.w; i++) {
        int tx = p->to.x + i, x = p->how == FILL ? p->x : p->how == FLIP ? p->x + p->to.w - 1 - i : p->x + i;
        out[p->to.y + j][tx < 0 ? tx + SIDE : tx - 32 + SIDE] = ((p->how == FILL ? p->y : p->y + j) << 5 | x) + 1 + (p->how == FLIP ? 0x8000 : 0);
      }
}
static bool stage_source(int bg, int *x, int *y) {
  if (!s_patched[1][31][0]) {
    lay_patches(s_patched[1], k_stage, sizeof k_stage / sizeof *k_stage);
    lay_patches(s_patched[0], k_shadows, sizeof k_shadows / sizeof *k_shadows);
  }
  int line = (*y + g.bgvofs[bg]) & 511, column = *x < 0 ? *x + MAX_EXTRA : *x - 256 + MAX_EXTRA;
  if (line > 255 || column < 0 || column >= 2 * MAX_EXTRA) return false;
  bool right = *x > 255;
  if (right && !two_players()) return true; // all from the map
  if (right && !bg) return line < SHADOWS_Y; // the runway, but not the end of the shadows
  u16 from = s_patched[bg][line >> 3][column >> 3];
  if (!from) return right;
  int tile = (from & 0x7fff) - 1;
  *x = (tile & 31) * 8 + (from & 0x8000 ? 7 - (column & 7) : column & 7);
  *y += (tile >> 5) * 8 + (line & 7) - line;
  return true;
}

// The status panel and the shop are neighbours in the tilemap, each as wide as the original
// picture, and the view moves from one to the other. Here both are pages as wide as the
// screen, so the panel goes to the left and the shop to the right by the added width.
static bool garage_at_rest(void) { return !(g.bghofs[0] & 255); }
static int garage_shift(bool shop) {
  int h = g.bghofs[0] & 511, left = (h < 256 ? h : 256) * 2 * g_opt.extra / 256;
  return shop ? 2 * g_opt.extra - left : -left;
}
static bool garage_source(int bg, int *x, int *y) {
  enum { BARE = 416, PLATE = 96 }; // the wall of the shop is made of plates; this one is empty
  int h = g.bghofs[0] & 511;
  bool shop = *x - garage_shift(false) + h >= 256 + g_opt.extra;
  *x -= garage_shift(shop);
  int at = *x + h;
  if (!shop) {
    if (bg != 1) return at >= 0 && at < 256;
    if (s_whole_wall) *y = *y - 1 - g.bgvofs[1];
    wall_source(&at, y);
    *x = at - h;
    return true;
  }
  if (!(g.tm & 2)) return false; // above and below the shop
  if (at >= 256 && at < 512) return true;
  int p = (at - BARE + 8 * PLATE) % PLATE;
  *x = (p < 8 ? BARE + PLATE - 1 - p : BARE + p) - h; // half a stain at the end of the plate
  return bg == 1;
}
// New artwork: with one player the shop is a strip with nothing above and below. A picture as
// high as the screen takes the place of its wall, behind the mechanic and the two screens.
// With two players each has such a strip, and a picture that is as high.
bool wide_picture(void) { return g_opt.new_art && (s_whole_wall || s_two_shops); }
bool wide_wall(int bg, int px, u16 entry, u16 color) {
  enum { PLATES = 5, FRAMES = 2, EDGE = 0x71, BARE = 0x79, FLOOR_END = 0xd0 }; // palettes; tiles
  int tile = entry & 0x3ff, pal = entry >> 10 & 7;
  if (!(px & 256) || bg > 1) return false; // the status panel
  if (pal == PLATES) return tile == EDGE || tile == BARE || tile > FLOOR_END; // not the floor on the first screen
  if (tile >= 0xf1 && tile <= 0xf3) return false; // "1P $" has a few pixels of the same colour
  return bg == 0 && pal == FRAMES && color == g.cgram[PLATES * 16 + 5]; // a rim around the screens
}
int wide_picture_color(int x, int line) {
  enum { LOWER = 115 }; // first line of the second player; the ones before it are black
  int h = g.bghofs[0] & 511;
  if (x - garage_shift(false) + h < 256 + g_opt.extra) return -1; // still the status panel
  bool narrow = g_opt.extra <= (g_art_shop_narrow.w - 256) / 2;
  const Art *art = s_two_shops ? narrow ? &g_art_shop_two_narrow : &g_art_shop_two : narrow ? &g_art_shop_narrow : &g_art_shop;
  int y = line - (s_two_shops && line >= LOWER ? LOWER : 1);
  x += h - 256 - garage_shift(true) + (art->w - 256) / 2;
  if (x < 0 || x >= art->w || y < 0 || y >= art->h) return -1;
  return art->colors[art->pixels[y * art->w + x]];
}
// The picture of the wall is as high as the screen, but the game shows a strip of it.
bool wide_whole_wall(void) { return s_whole_wall; }

// Names that slide in from both sides; those that still wait there are not shown.
static bool sliding_text(int x) {
  int h = g.bghofs[2] & 511;
  return h > 8 && h < 504 && (x > 255 ? h < 256 : h > 256);
}
// The ride into the sunset behind the credits. The grass goes on in its tilemap. The sky is as
// wide as the original picture and would bring a second sun, so it turns back before that.
static bool credits_source(int bg, int *x) {
  enum { SUN = 48, SUN_END = 112, NEXT_SUN = SUN + 256 };
  if (bg == 2) return sliding_text(*x);
  if (bg == 1) {
    int h = ((g.bghofs[1] & 1023) ^ 512) - 512, at = *x + h;
    if (at >= NEXT_SUN) at = 2 * NEXT_SUN - 1 - at;
    else if (at < SUN_END - 256) at = 2 * (SUN_END - 256) - 1 - at;
    *x = at - h;
  }
  return true;
}

bool wide_source(int bg, int *x, int *y) {
  switch (s_screen) {
    case S_LOGO: // the line that draws the logo reaches from edge to edge
      *x = *x < 0 ? 0 : 255;
      return bg < 2;
    case S_CARD: { // the plain ground of the map, from its corner
      int top = g.bgvofs[1] & 511;
      if (bg != 1 || ((*y + top) & 511) >= 128) return false;
      *x = 0;
      *y = 4 - top;
      return true;
    }
    case S_WALL:
      wall_source(x, y); // these screens do not scroll sideways
      return bg == 1;
    case S_GARAGE: return garage_source(bg, x, y);
    case S_COURSES: // a grid of photos
      while (*x < 0) *x += 88;
      while (*x > 255) *x -= 88;
      return bg < 2;
    case S_SELECT: return bg < 2 && stage_source(bg, x, y);
    case S_DEMO: return bg == 2;
    case S_ROUND_RESULT: return bg == 2 && sliding_text(*x);
    case S_CREDITS: return credits_source(bg, x);
    case S_CONGRATULATIONS: return bg == 2 && *y < 116; // the letters run round the tilemap
    default: return false;
  }
}

// ---- race panel -----------------------------------------------------------------------
// Rank and map move to the left edge, shields and shots to the right one, and the
// weapon to the middle.
int wide_panel_shift(int x, int line) {
  bool split = split_view(0);
  int y = split && line > 112 ? line - 112 : line, h = split ? 112 : 224;
  int left = -g_opt.extra - 26, middle = 18, right = g_opt.extra + 70; // 16 pixels from the edges
  // the lap times of two players are written over the panel
  if (s_screen != S_RACE && (s_screen != S_LAP_TIMES || split)) return 0;
  if (x >= 220 && s_screen == S_RACE) return g_opt.extra - 60; // the first three at the finish, beside the shields
  if (y <= 24) return x < 92 ? left : x < 126 ? middle : x < 176 ? right : 0;
  if (y <= 52) return s_screen == S_RACE && x < 92 ? left : 0; // a new rank is shown in big for a moment
  if (y > h - 48) return x < 128 ? -g_opt.extra : 0;
  return 0;
}

// ---- the option screen ------------------------------------------------------------------
// New artwork: the game leaves this screen black. It gets the blue band that the game has
// behind its riders, and on it the logo in the colors of the band, where the frontend took
// one from the player's ROM. The game fades this screen in and out by taking the same amount
// from every color of its text, down to black; the picture behind loses as much.
static const u32 *s_logo;
static int s_logo_w, s_logo_h;
static PER_VIEW int s_options_fade;
static PER_VIEW bool s_options;
static void fade_options(void) {
  int brightest = 0;
  for (int i = 1; i < 32; i++)
    for (int s = 0; s < 15; s += 5) if ((g.cgram[i] >> s & 31) > brightest) brightest = g.cgram[i] >> s & 31;
  s_options_fade = 31 - brightest;
}
void wide_set_logo(const u32 *argb, int w, int h) { s_logo = argb; s_logo_w = w; s_logo_h = h; }
bool wide_backdrop(void) { return s_options; }
u16 wide_backdrop_color(int x, int line) {
  enum { LEAD = 5, STEP = 11, TURN = 115 }; // the band: a shade of blue more every 11 lines, up to the middle, and back to black
  int y = line - 1, r = 0, green = 0;
  int b = y < TURN ? 1 + (y < LEAD ? 0 : (y - LEAD) / STEP) : 9 - (y - TURN) / STEP;
  if (b < 0) b = 0;
  int lx = x - (SCREEN_W - s_logo_w) / 2, ly = y - (224 - s_logo_h) / 2;
  if (s_logo && lx >= 0 && lx < s_logo_w && ly >= 0 && ly < s_logo_h) {
    u32 c = s_logo[ly * s_logo_w + lx];
    bool mark = s_logo_w == 195 && lx >= 144 && lx < 159 && ly >= 84 && ly < 91; // the small "TM" beside it, lost without the name
    if (c >> 24 && !mark) { // its light and dark, faint, in blue
      int grey = ((c >> 16 & 255) + (c >> 8 & 255) + (c & 255)) / 3 >> 3;
      r = grey * 18 / 100;
      green = grey * 24 / 100;
      b = b * 60 / 100 + grey * 52 / 100;
      if (b > 31) b = 31;
    }
  }
  r = r > s_options_fade ? r - s_options_fade : 0;
  green = green > s_options_fade ? green - s_options_fade : 0;
  b = b > s_options_fade ? b - s_options_fade : 0;
  return (u16)(r | green << 5 | b << 10);
}

// ---- frame ----------------------------------------------------------------------------
static Screen find_screen(void) {
  int screen = ram16(0x3a), step = ram16(0x80);
  switch (screen) {
    case 0: return S_LOGO;
    case 1: return S_IRIS;
    case 2: return S_TITLE;
    case 3: return !step ? S_PLAIN : track_visible() ? S_DEMO : S_CLOSED;
    case 5: return S_SELECT;
    case 6: break;
    case 7: return track_visible() ? S_DEMO : S_PLAIN; // a rider; the demo is still there for a frame
    case 8: return S_PLAIN;
    case 9: case 10: return S_WALL;
    case 12: return g.bgsc[2] & 3 ? S_CREDITS : S_CONGRATULATIONS; // names need room to wait
    case 13: return S_PLAIN;
    default: return S_CLOSED;
  }
  switch (step) {
    case 1: return (g.bgsc[0] & 3) == 2 ? S_COURSES : S_CARD; // the list, then the map
    case 2: return S_PLAIN;
    case 3: case 4: return S_GARAGE;
    case 12: return S_WALL;
    case 5: return S_CARD;
    case 6: case 7: case 8: case 9: return track_visible() ? S_RACE : S_CLOSED;
    case 10: return track_visible() ? S_LAP_TIMES : S_WALL;
    case 11: return track_visible() ? S_ROUND_RESULT : S_CLOSED;
    case 13: return S_CONGRATULATIONS;
    case 15: return S_PLAIN;
    default: return S_CLOSED;
  }
}

// ---- what drifts over a race ----------------------------------------------------------
// Something passes over every race, in sprites 4 and 5: a puff of smoke, a bat in the
// sewers, flames that fall in the factory. The game keeps no place for it. It works one
// out every frame from the scroll position and its count of frames, and keeps eight bits
// of the column: the thing comes round every 256 columns, the width of the picture.
//   smoke, bat   column = ~(1.5 * scroll x + frames), line = ~(1.5 * scroll y + frames / 4)
//   flames       line = scroll y / 2 + 16 * frames; column = ~(scroll x / 2 + one of 16
//                columns), another one with every fall
// A wide picture keeps nine bits of the same sums. So there is still one thing at a time,
// and it comes round every 512 columns: in at one edge of the screen and out at the other.
enum { DRIFTER = 4, SCROLL_X = 0x1c00, FRAMES = 0x88, COURSE = 0xa0, FLAMES = 0x18, FLAMES_END = 0x1e };
enum { ROUND = 512, BEHIND = 384 }; // from this column on it is on its way round, behind the left edge
static PER_VIEW struct { bool seen; u8 x, y; int column; } s_drifter[2];

bool wide_sprite_drifts(int slot, int tile) {
  return wide_track() && (slot == DRIFTER || slot == DRIFTER + 1) && (tile == 0x1ec || tile == 0x1ee);
}
static int column_near(int x, int to) { return to + ((x - to + 128) & 255) - 128; } // of the columns that x has every 256

// The sprite list of the frame has the eight bits. They say whether the sums are those of
// this frame or the one before, and whether the game is moving the thing at all.
static void follow_drifters(void) {
  enum { REACH = 48 }; // between the sum and a sprite: 16 for the second half, and a frame's motion
  int scroll = ram16(SCROLL_X), course = ram16(COURSE);
  for (int i = 0; i < 2; i++) {
    const u8 *o = &g.oam[(DRIFTER + i) * 4];
    bool seen = wide_sprite_drifts(DRIFTER + i, o[2] | (o[3] & 1) << 8), before = s_drifter[i].seen;
    bool still = before && o[0] == s_drifter[i].x && o[1] == s_drifter[i].y;
    s_drifter[i].seen = seen; s_drifter[i].x = o[0]; s_drifter[i].y = o[1];
    if (!seen || still) continue; // the lap times freeze it
    int sum;
    if (course >= FLAMES && course < FLAMES_END) {
      int fall = (-o[0] - (scroll >> 1)) & 0xf0; // the 16 columns are 16 apart; every other one goes to the second 256
      sum = -8 - (scroll >> 1) - fall - (fall & 16 ? 256 : 0);
    } else sum = ~(scroll + (scroll >> 1) + ram16(FRAMES));
    int column = column_near(o[0], sum) & (ROUND - 1);
    if (abs(column_near(o[0], sum) - sum) <= REACH) s_drifter[i].column = column < BEHIND ? column : column - ROUND;
    else s_drifter[i].column = before ? column_near(o[0], s_drifter[i].column) : o[0]; // the game is not moving it: it stays about where it is
  }
}
// x: where the sprite list has it, which may be between two frames
int wide_drifter_x(int slot, int x) { return column_near(x, s_drifter[slot - DRIFTER].column); }

static PER_VIEW bool s_scene; // a track is on the screen, in the original format too
void wide_begin_frame(void) {
  bool garage = ram16(0x3a) == 6 && (ram16(0x80) == 3 || ram16(0x80) == 4);
  // the original picture is left alone, except that the garage has new artwork
  Screen now = find_screen();
  s_scene = now >= S_RACE;
  s_screen = g_opt.extra || (garage && g_opt.new_art) ? now : S_CLOSED;
  if (s_screen == S_DEMO) read_letters();
  if (wide_track()) follow_drifters();
  if (wide_track() || (s_scene && g_opt.chase)) scenery_update(); // from behind the bike the empty ground shows in every format
  // one player: a single tilemap, and HDMA switches the layers off around the strip
  s_whole_wall = s_screen == S_GARAGE && (g.bgsc[1] & 3) == 3 && g.hdmaen & 0x80;
  s_two_shops = s_screen == S_GARAGE && two_players();
  s_options = g_opt.new_art && ram16(0x3a) == 8;
  if (s_options) fade_options();
}
bool wide_active(void) { return s_screen != S_CLOSED; }
bool wide_track(void) { return s_screen >= S_RACE; }
bool wide_scene(void) { return s_scene; }
bool wide_split(void) { return s_scene && split_view(0); }
// The menus park sprites beside the picture until they are needed.
bool wide_whole_line(void) { return s_screen == S_GARAGE; }
bool wide_sprites(void) {
  return s_screen == S_GARAGE ? !garage_at_rest() : s_screen != S_WALL && s_screen != S_CARD;
}

int wide_sprite_shift(int x) {
  return s_screen == S_GARAGE ? garage_shift(x + (g.bghofs[0] & 511) >= 240) : 0;
}

int wide_window(int x) {
  if (s_screen == S_TITLE) return x & 255; // stars: one narrow window per line, which wraps around
  if (s_screen == S_IRIS) return 128 + (x - 128) * 128 / (128 + g_opt.extra); // a circle that closes
  return x;
}
