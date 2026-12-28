// The city, cave and pipe tracks end in one flat colour. The original picture showed
// little of it, a wide one shows a lot. This puts scenery there, made at run time from
// what the loaded track consists of itself:
//
//   city   the pavement goes on, with copies of the track's own buildings
//   pipes  more of the towers that stand in the depth
//   caves  a floor far below, seen faintly
//
// Only empty blocks are filled, so nothing that belongs to the track is ever covered,
// and the game does not know about it. See widescreen.c for the layout of the level data.
#include <string.h>
#include "scenery.h"

enum { MAP_W = 128, MAP_H = 64, CELLS = MAP_W * MAP_H, BG1_MAP = 0x14000, BG2_MAP = 0x1cc00, NONE = 0xffff };
enum { CITY_VOID = 191, DEPTH = 5, TOWER = 228 }; // block numbers

PER_VIEW int g_depth_color = -1;
static PER_VIEW u16 s_block[2][CELLS]; // numbers of the added blocks, or NONE
static PER_VIEW bool s_free[CELLS];    // nothing stands here yet, nor right beside it

static int block_at(int bg, int cell) {
  const u8 *p = g.wram + BG1_MAP + cell * 2;
  return bg == 0 ? (p[0] | p[1] << 8) >> 5 : g.wram[BG2_MAP + cell];
}
static u32 noise(int x, int y) {
  u32 h = (u32)x * 0x9e3779b1u ^ (u32)y * 0x85ebca6bu;
  h = (h ^ h >> 15) * 0x2c1b3c6du;
  return h ^ h >> 13;
}
static bool in_map(int x, int y) { return x >= 0 && x < MAP_W && y >= 0 && y < MAP_H; }

static void occupy(int x, int y) {
  for (int dy = -1; dy <= 1; dy++)
    for (int dx = -1; dx <= 1; dx++)
      if (in_map(x + dx, y + dy)) s_free[(y + dy) * MAP_W + x + dx] = false;
}

// ---- city -----------------------------------------------------------------------------
static bool ragged_edge(int b) { // of the pavement
  return (b >= 48 && b <= 55) || b == 109 || b == 122 || b == 123 || b == 158;
}
// Blocks of buildings, with the fence that may stand before a corner replaced by none
// and the railing behind a roof as well.
static int building_block(int b) {
  switch (b) {
    case 402: case 406: return 206;
    case 403: case 407: return 205;
    case 412: return 178;
    case 413: case 428: return 179;
    case 414: case 429: return 176;
    case 415: return 177;
    case 191: case 287: case 348: return 0;
  }
  bool part = b == 3 || (b >= 172 && b <= 183) || (b >= 188 && b <= 207) || (b >= 240 && b <= 383) || (b >= 464 && b <= 511);
  return part ? b : 0;
}
static bool in_front(int b) { // ramps, bridges and crossings: they cover parts of a building
  return (b >= 64 && b <= 171) || (b >= 184 && b <= 187) || (b >= 448 && b <= 463) || (b >= 512 && b <= 587);
}

enum { MAX_PARTS = 110, MIN_PARTS = 20, MAX_SIDE = 14, MAX_BUILDINGS = 32 };
typedef struct {
  int n, left, right, bottom; // extent from the first part, which is in the top row
  struct { s16 x, y, block; } part[MAX_PARTS];
} Building;
static PER_VIEW Building s_building[MAX_BUILDINGS];
static PER_VIEW int s_num_buildings;

static bool read_building(int cell, bool *seen, const bool *present, Building *b) {
  static PER_VIEW s16 list[CELLS];
  int n = 0, top = cell / MAP_W, x0 = cell % MAP_W, left = 0, right = 0, bottom = 0;
  bool good = top > 0, roof = false; // the edge of the map cuts some off; ruins have no roof
  list[n++] = cell;
  seen[cell] = true;
  for (int i = 0; i < n; i++) {
    int x = list[i] % MAP_W, y = list[i] / MAP_W, own = block_at(0, list[i]), clean = building_block(own);
    roof |= clean == 182; // its far corner
    if (building_block(block_at(1, list[i]))) good = false; // another one behind it
    if (x - x0 < left) left = x - x0;
    if (x - x0 > right) right = x - x0;
    if (y - top > bottom) bottom = y - top;
    if (i < MAX_PARTS) {
      b->part[i].x = x - x0;
      b->part[i].y = y - top;
      b->part[i].block = present[clean] ? clean : own;
    }
    static const s8 k_side[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (int k = 0; k < 4; k++) {
      int nx = x + k_side[k][0], ny = y + k_side[k][1], next = ny * MAP_W + nx;
      if (!in_map(nx, ny) || seen[next]) continue;
      if (in_front(block_at(0, next))) good = false;
      if (!building_block(block_at(0, next))) continue;
      seen[next] = true;
      list[n++] = next;
    }
  }
  b->n = n; b->left = left; b->right = right; b->bottom = bottom;
  return good && roof && n >= MIN_PARTS && n <= MAX_PARTS && right - left < MAX_SIDE && bottom < MAX_SIDE;
}

static void find_buildings(void) {
  static PER_VIEW bool seen[CELLS];
  bool present[2048] = {false};
  memset(seen, 0, sizeof seen);
  for (int c = 0; c < CELLS; c++) present[block_at(0, c)] = present[block_at(1, c)] = true;
  s_num_buildings = 0;
  for (int c = 0; c < CELLS && s_num_buildings < MAX_BUILDINGS; c++) {
    Building *b = &s_building[s_num_buildings];
    if (seen[c] || !building_block(block_at(0, c)) || !read_building(c, seen, present, b)) continue;
    bool known = false;
    for (int i = 0; i < s_num_buildings && !known; i++)
      known = s_building[i].n == b->n && !memcmp(s_building[i].part, b->part, b->n * sizeof *b->part);
    s_num_buildings += !known;
  }
}

static bool place_building(const Building *b, int x, int y) {
  if (x + b->left < 0 || x + b->right >= MAP_W || y + b->bottom >= MAP_H) return false;
  for (int i = 0; i < b->n; i++)
    if (!s_free[(y + b->part[i].y) * MAP_W + x + b->part[i].x]) return false;
  for (int i = 0; i < b->n; i++) s_block[0][(y + b->part[i].y) * MAP_W + x + b->part[i].x] = b->part[i].block;
  for (int i = 0; i < b->n; i++) occupy(x + b->part[i].x, y + b->part[i].y);
  return true;
}

static void fill_city(void) {
  for (int c = 0; c < CELLS; c++) {
    int b = block_at(1, c), x = c % MAP_W, y = c / MAP_W;
    if (b != CITY_VOID && !ragged_edge(b)) { occupy(x, y); continue; }
    if (block_at(0, c)) occupy(x, y);
    s_block[1][c] = 1;
  }
  for (int c = 0; c < CELLS; c += 2) { // cracks are two blocks wide
    u32 r = noise(c, 1) % 8;
    if (r > 1 || s_block[1][c] == NONE || s_block[1][c + 1] == NONE) continue;
    s_block[1][c] = 60 + r * 2;
    s_block[1][c + 1] = 61 + r * 2;
  }
  find_buildings();
  int last = -1;
  for (int c = 0; c < CELLS; c++)
    for (int k = 0, first = noise(c, 3) & 0xff; k < s_num_buildings; k++) {
      int i = (first + k) % s_num_buildings;
      if (i == last && s_num_buildings > 1) continue;
      if (place_building(&s_building[i], c % MAP_W, c / MAP_W)) { last = i; break; }
    }
}

// ---- pipes ----------------------------------------------------------------------------
static void fill_pipes(void) {
  enum { W = 2, H = 3, STEP_X = 6, STEP_Y = 4 };
  int from = -1;
  for (int c = 0; c < CELLS - H * MAP_W && from < 0; c++)
    if (block_at(0, c) == TOWER && block_at(1, c) == DEPTH && block_at(0, c + 2 * MAP_W) == TOWER + 8) from = c;
  if (from < 0) return;
  for (int c = 0; c < CELLS; c++)
    if (block_at(1, c) != DEPTH || block_at(0, c)) occupy(c % MAP_W, c / MAP_W);
  for (int row = 0; row < MAP_H / STEP_Y; row++)
    for (int col = 0; col < MAP_W / STEP_X; col++) {
      u32 r = noise(col, row);
      int x = col * STEP_X + row % 2 * STEP_X / 2 + r % 3, y = row * STEP_Y + (r >> 8) % 2;
      bool room = x <= MAP_W - W;
      for (int i = 0; i < W * H && room; i++) room = s_free[(y + i / W) * MAP_W + x + i % W];
      for (int i = 0; i < W * H && room; i++) {
        int d = i / W * MAP_W + i % W;
        for (int bg = 0; bg < 2; bg++) s_block[bg][y * MAP_W + x + d] = block_at(bg, from + d);
      }
    }
}

// ---- caves ----------------------------------------------------------------------------
int scenery_depth_block(int cell) {
  u32 r = noise(cell >> 1, 2) % 6; // stones are two blocks wide
  return (r < 4 ? 8 + r * 2 + (cell & 1) : 2) << 5;
}
static int color_of_block(int b) {
  u32 a = 0x18000 + (b << 5);
  u16 t = g.wram[a] | g.wram[a + 1] << 8;
  const u16 *p = &g.vram[(((g.bgnba[1] & 7) << 12) + (t & 0x3ff) * 16) & 0x7fff];
  return (t >> 10 & 7) << 4 | (p[8] >> 8 & 1) << 3 | (p[8] & 1) << 2 | (p[0] >> 8 & 1) << 1 | (p[0] & 1);
}

// ---- all ------------------------------------------------------------------------------
void scenery_update(void) {
  static PER_VIEW u32 last;
  u32 h = 2166136261u;
  for (u32 a = BG1_MAP; a < BG2_MAP + CELLS; a += 4) { // both maps and the blocks between them
    u32 v;
    memcpy(&v, g.wram + a, 4);
    h = (h ^ v) * 16777619u;
  }
  if (h == last) return;
  last = h;
  memset(s_block, 0xff, sizeof s_block);
  memset(s_free, 1, sizeof s_free);
  g_depth_color = -1;
  int city = 0, depth = 0, tower = 0;
  for (int c = 0; c < CELLS; c++) {
    city += block_at(1, c) == CITY_VOID;
    depth += block_at(1, c) == DEPTH;
    tower += block_at(0, c) == TOWER;
  }
  if (city > CELLS / 3) fill_city();
  else if (depth > CELLS / 3 && tower) fill_pipes();
  else if (depth > CELLS / 3) g_depth_color = color_of_block(DEPTH);
}

bool scenery_block(int bg, int cell, int *block) {
  int b = s_block[bg][cell];
  *block = b << 5;
  return b != NONE;
}
