// The race seen from behind the bike: an experiment.
//
// The game draws a track from one fixed side, and to do that it keeps all of it in memory:
// the picture of the whole track in two layers, and for the riders a map of how high the
// ground is (widescreen.c and lights.c say where). That is enough to look at the track from
// another place.
//
//   the ground    is the map of heights. The point of it at x, y that is as high as h is in
//                 the picture at x + y, (y - x) / 2 + 1024 - h: that is its colour.
//   what stands   is what the upper layer of the picture shows where the ground is not
//                 raised: houses, fences, palms. The picture does not say how far away a
//                 pixel of them is. Every run of them in a column is taken to stand on the
//                 ground at its lowest pixel, as high above it as it is in the picture, like
//                 a curtain. Seen from the game's side that is exact. From elsewhere a wall
//                 is where it belongs, and a flat roof stands up behind it like a gable.
//   the riders    The game has sixteen drawings of each machine, one for each sixteenth of
//                 the round, and shows the one that fits its own side. From behind another
//                 one fits. Which pieces a drawing is made of the game has in memory; their
//                 pixels are read from the ROM, where the game takes them from.
//   the rest      of the sprites stands where it touches the ground in the game's picture.
//
// The game knows nothing of this: its memory is read, and its picture replaced below the
// panel. It runs as it always does.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "chase.h"
#include "crew.h"
#include "lights.h"
#include "party.h"
#include "widescreen.h"

enum { PIC_W = 4096, PIC_H = 2048, WORLD = 2048, GRID = 128, PATCH = 16, MAP = 0x10000, LEVEL = 1024, NO_LEVEL = 15 };
// The map of the track as it is taken here: the game's, but for the pits of a factory, the
// places beside a gap in its rail that the map calls ground and the picture leaves empty,
// where a rider that leaves the road falls. They are no ground here, only remembered.
static u8 s_map[GRID * GRID], s_pit[GRID * GRID];
enum { SPIKES = 3, PIT = 3, COVERED = 7, SLOPE = 8 }; // kinds of ground: in a fortress, the spikes of a wall; what lies behind something the picture draws in front of it; and the first of those that climb
enum { GAME = 0x3a, STEP = 0x80, RACING = 6, FIRST_STEP = 6, LAST_STEP = 9, COURSE = 0xa0, PER_STYLE = 6, STYLES = 5 };
// Course select lists the first of each group down the first column.
enum { BROKEN_OVERPASS = 1, CORNER_CORNER = 2, TWIN_ROAD = 3, SNAKE_CITY = 4, SUNSET_CITY = 5,
       FIRST_ISLAND = PER_STYLE, CRAB_HILL = FIRST_ISLAND + 1,
       INOS_ISLAND = FIRST_ISLAND + 2, CREEK_ISLAND = FIRST_ISLAND + 3, BIG_ROCK = FIRST_ISLAND + 4,
       WHIRLPOOLS = FIRST_ISLAND + 5,
       THE_MAZE = 2 * PER_STYLE, FLAME_HALL = THE_MAZE + 1, SEWER_TRAP = THE_MAZE + 2, BLACK_WALLS = THE_MAZE + 3,
       ACROSS_THE_DRAIN = THE_MAZE + 4, KINGS_LABYRINTH = THE_MAZE + 5,
       JUMPING_SQUARE = 3 * PER_STYLE,
       DESERT_STORM = JUMPING_SQUARE + 1, SILENT_CIRCUIT = JUMPING_SQUARE + 2, TWO_AND_FIVE = JUMPING_SQUARE + 3,
       CROWN_CIRCUIT = JUMPING_SQUARE + 4, DRAGONS_VALLEY = JUMPING_SQUARE + 5,
       MOON_BASE = 4 * PER_STYLE, MERCURY_BASE = MOON_BASE + 1, VENUS_BASE = MOON_BASE + 2,
       JUPITER_BASE = MOON_BASE + 3, SATURN_BASE = MOON_BASE + 4, MARS_BASE = MOON_BASE + 5 };
static bool s_island, s_crab, s_ino, s_spike_walls, s_black, s_across, s_king, s_overpass, s_corner;
static bool s_storm, s_silent, s_two_five, s_crown, s_valley;
static bool s_base, s_wide_base, s_mercury, s_venus, s_jupiter, s_saturn, s_mars;
static int s_sewer_rise;
static bool s_twin, s_snake, s_sunset, s_city_bridge, s_flat_city, s_streets;
static bool s_creek, s_big_rock, s_whirl, s_chain;
static const struct Circuit *s_circuit;
static const struct Sewer *s_sewer;
enum { BASE_FLOOR = -64, VENUS_LOW = 64, VENUS_LEFT = 192, VENUS_RIGHT = 320 };
enum { RIDERS = 6, BODY = 0x700, RECORD = 0x50, POSE = 0x00, AT = 0x08, HEIGHT = 0x14, ACT = 0x24, FACING = 0x26, LIFT = 0x4e };
enum { BIKE = 0x1780, SPEED = 0x10, GROUND = 1, AIR = 2, SUNK = 3 };
enum { AHEAD = 8, MIRRORED = 0x40, JUMP = 48, FLOATS = 3 };
#define TURN 6.2831853f

static int ram16(u32 a) { return g.wram[a] | g.wram[a + 1] << 8; }
static int word(const u8 *p) { return (s16)(p[0] | p[1] << 8); }
static float place(const u8 *p) { return (float)(s32)(p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24) / 65536.0f; }

// ---- the track ----------------------------------------------------------------------------------
// Both layers of the whole picture, as places in the palette: what stands (0: nothing does),
// and the ground. And how high the ground is at every point of the track, in halves.
static u8 *s_up, *s_ground, *s_column; // the last: what stands once more, column by column
static PER_VIEW s16 *s_high;
// Where one road crosses over another the map has one patch for both, without a level: a
// rider there stays as high as it came. Such ground is kept twice, as the road below and as
// the one above, and each picture uses the one its rider is on. s_high is one of the two.
static s16 *s_low, *s_upper;
static float s_between; // a rider above this is on the upper road
static PER_VIEW bool s_above[2];
static bool s_two;
enum { SPAN = 12, CLEAR = 16 };
// The fortress and the factory are a road with nothing around it. There the picture is read
// with a third thing at hand: for every place of the picture the ground that it shows, 0 for
// none, else 1 and its height in twos. And the place in the palette that nothing has.
static u8 *s_seen;
// In the open the same is kept, with the sides of the steps as the ground above them: there
// it says which ground the picture does not show, because something higher stands before it.
static u8 s_plain[16]; // and the colour that most of the ground of each kind has
static bool s_hollow, s_hangs, s_walled, s_edged; // edged: what stands on the near edge of the road is built, not taken from the picture
static int s_void, s_side; // the colour of nothing; and the colour most sides of a step have
enum { FORTRESS = 2, FACTORY = 4, WALL = 200, GAP = 12, REACH = 16, EVEN = 16, OTHER = 6 };
enum { BLOCK = 48, DROP = 6, FACE_RIM = 2, PAD = 4, MIRE = 5, PAD_RIM = 3, PAINTED = 4, BEACH = 1, SHALLOWS = 2, SEA = 3 }; // a step of the ground: so far across at most, so high at least
// On the beach a pier stands on posts, and the picture has the sea between them. The ground
// is a block there, and its side shows what the picture has: the posts, and for the sea
// between them a gap to look through. The places of the palette that are the sea's.
static bool s_water[256], s_sea; // sea: it is the beach
static int s_deep; // the colour most of the open sea has
enum { OPEN_SEA = 128, DECK = 6, SHADE = 80 }; // a colour is the sea's if one pixel in so many of the open sea has it; how thick a deck is; and of 256, how dark it is under one
// A run of pixels that stand, in one column of the picture: where its foot is on the track
// and how high the ground is there, where the foot of the next column is from there, which
// column, the plot it is kept by, the row below its lowest pixel, how many rows, and the row
// of the picture where it meets the ground: its foot, or where it hangs from, or what it is on.
// One that turns belongs to something small that always faces the camera: x, y is the foot
// of that, h how high above the track the run begins, and dx how far to the side it is.
// way: it has an arm to one side, a lamp over the street, which runs along x, 1, or along
// y, 2; stem: how far to either side its foot goes, the post that the arm is on.
// Its pixels are kept from the lowest up, at a place of their own. One that is built, a wall
// of a house, comes with its place and its step, and with how much darker its side is; a
// piece of the rail, with the way the rail runs, as above. low:
// a wall of the fortress, which from behind is cut down to so many rows, its coping.
// stands: in the factory, what it was put by: its own foot, ground the picture shows at it,
// or the far rail that it is seen over, at the edge of the deck.
// last, next: the runs beside it in what they are a part of, counted from 1, or 0.
typedef struct { float x, y, h, dx, dy; u32 at; u16 column, plot, of; s16 foot, rows, base; u8 shade, low, way, stem; bool turns, built, deck; u8 stands; s32 last, next; u8 side; } Run; // deck: drawn on the side of the upper road, which has that side when the camera is up there
enum { OWN_FOOT, ON_GROUND, OVER_THE_RAIL };
enum { BOTH_SIDES, FRONT, BACK }; // side: a board with writing on it has one run for each side it is seen from
static Run *s_run;
static int s_runs, s_room;
static u8 *s_pixels_up; // the pixels of all runs
static u32 s_kept, s_keeps;
static u8 *keep(u32 n) { // room for so many more pixels
  if (s_kept + n > s_keeps) {
    u32 room = s_keeps ? s_keeps * 2 : 1 << 22;
    while (room < s_kept + n) room *= 2;
    u8 *more = realloc(s_pixels_up, room);
    if (!more) return NULL;
    s_pixels_up = more, s_keeps = room;
  }
  s_kept += n;
  return s_pixels_up + s_kept - n;
}
enum { PLOT = 64, PLOTS = WORLD / PLOT, FAR_APART = 6 }; // the runs are kept by the plot of the track they stand on
static int s_plot[PLOTS * PLOTS + 1];
static u64 s_made_from;
static bool s_made;
static int s_makes;

static inline float height_at(const s16 *heights, float x, float y) {
  if (x < 0 || y < 0 || x >= WORLD || y >= WORLD) return s_base ? BASE_FLOOR : 0;
  return heights[(int)y * WORLD + (int)x] * 0.5f;
}
static inline float high(float x, float y) {
  return height_at(s_high, x, y);
}
static inline int ground(float u, float v) { // the colour of the ground at a place of the picture
  if (u < 0 || v < 0 || u >= PIC_W || v >= PIC_H) return -1;
  return s_ground[(int)v * PIC_W + (int)u];
}
static inline int standing(float u, float v) { // the colour of what stands at a place of the picture, 0: nothing
  if (u < 0 || v < 0 || u >= PIC_W || v >= PIC_H) return -1;
  return s_up[(int)v * PIC_W + (int)u];
}
// The point of the ground that a place of the picture shows. If the ground there is higher
// than what the picture shows, it is a raised road, and the place is under it.
static void foot(float u, float v, float *x, float *y, float *h) {
  float under = 0;
  *h = 0;
  for (int i = 0; i < 3; i++) {
    float d = v - LEVEL + (under = *h);
    *x = u * 0.5f - d;
    *y = u * 0.5f + d;
    *h = high(*x, *y);
  }
  if (*h - under >= PATCH) *h = under;
}

// The same from what the picture is known to show: the ground at a row of a column, or
// within a row of it. False if that is no ground.
static bool shown(int u, int row, float *x, float *y, float *h) {
  for (int k = 0; k < 4; k++) {
    int v = row + (k < 2 ? k : 1 - k);
    if (v < 0 || v >= PIC_H || !s_seen[v * PIC_W + u]) continue;
    *h = (float)((s_seen[v * PIC_W + u] - 1) * 2);
    for (int i = 0; i < 2; i++) {
      float d = row - LEVEL + *h;
      *x = u * 0.5f - d, *y = u * 0.5f + d;
      if (*x >= 0 && *y >= 0 && *x < WORLD && *y < WORLD && (s_map[((int)*y >> 4) * GRID + ((int)*x >> 4)] & 15)) *h = s_high[(int)*y * WORLD + (int)*x] * 0.5f;
    }
    return true;
  }
  return false;
}
static void stand(float u, float v, float *x, float *y, float *h) {
  if (!s_hollow || !shown((int)u, (int)v, x, y, h)) foot(u, v, x, y, h);
}

static void tile_pixels(u8 out[64], u32 at) {
  for (int r = 0; r < 8; r++) {
    u16 a = g.vram[(at + r) & 0x7fff], b = g.vram[(at + 8 + r) & 0x7fff];
    for (int x = 0; x < 8; x++) {
      int bit = 7 - x;
      out[r * 8 + x] = (u8)((a >> bit & 1) | (a >> (8 + bit) & 1) << 1 | (b >> bit & 1) << 2 | (b >> (8 + bit) & 1) << 3);
    }
  }
}

static void paint(int bg, u8 *to) {
  static u8 tiles[1024][64];
  for (int t = 0; t < 1024; t++) tile_pixels(tiles[t], ((g.bgnba[bg] & 7) << 12) + t * 16);
  for (int ty = 0; ty < PIC_H / 8; ty++)
    for (int tx = 0; tx < PIC_W / 8; tx++) {
      u16 e;
      if (!wide_scenery(bg, tx * 8, ty * 8, &e)) e = wide_tile(bg, tx * 8, ty * 8);
      const u8 *p = tiles[e & 0x3ff];
      int pal = (e >> 10 & 7) * 16;
      for (int y = 0; y < 8; y++) {
        u8 *row = to + (ty * 8 + y) * PIC_W + tx * 8;
        const u8 *from = p + (e & 0x8000 ? 7 - y : y) * 8;
        for (int x = 0; x < 8; x++) {
          u8 c = from[e & 0x4000 ? 7 - x : x];
          row[x] = c ? (u8)(c + pal) : 0;
        }
      }
    }
}

// The level that real ground has, going from a patch one way over ground without a level; -1: none.
static int along(const u8 *map, int i, int dx, int dy) {
  int x = i % GRID, y = i / GRID;
  for (int k = 0; k < SPAN; k++) {
    x += dx, y += dy;
    if (x < 0 || y < 0 || x >= GRID || y >= GRID || !(map[y * GRID + x] & 15)) return -1;
    if (map[y * GRID + x] >> 4 != NO_LEVEL) return (map[y * GRID + x] >> 4) * PATCH;
  }
  return -1;
}
// The map of the ground: a byte for each patch of 16 by 16, the high half its level in steps
// of 16, the low half what it is. 0 is no ground, 8 to 15 are slopes, the rest is flat. Level
// 15 is no level: rough ground that lies as high as the road beside it. Where the map has no
// ground the track goes on at level 0. Gives 1 where the ground is raised, and 2 where the
// upper of two roads is.
static u8 *survey(void) {
  static s16 level[GRID * GRID], was[GRID * GRID], deck[GRID * GRID], top[GRID * GRID];
  const u8 *map = s_map;
  for (int i = 0; i < GRID * GRID; i++) level[i] = !(map[i] & 15) ? -1 : map[i] >> 4 == NO_LEVEL ? -2 : (map[i] >> 4) * PATCH;
  // Both jumps in the first city end over dirt at street level. Letting
  // the dirt inherit the level of the lip builds a wall across the landing.
  if (ram16(COURSE) == 0)
    for (int i = 0; i < GRID * GRID; i++)
      if (map[i] == (NO_LEVEL << 4 | 2)) level[i] = 0;
  // On these courses the unspecified level at a landing lets the bike
  // fly over dirt or water. There is no second deck below the jump.
  if (s_circuit || s_creek || s_big_rock || s_whirl || s_across || s_king)
    for (int i = 0; i < GRID * GRID; i++)
      if (level[i] == -2) level[i] = 0;
  // One patch far above all that is around it is no ground, it is in the way: the trunk of a
  // palm. What it is stands in the picture, on ground as high as its neighbours.
  memcpy(was, level, sizeof was);
  const bool beach = ram16(COURSE) / PER_STYLE == BEACH;
  // The impassable patches around the island mark rocks and stakes.
  // Their tops are already in the scenery. The water beneath stays flat.
  if (s_island)
    for (int i = 0; i < GRID * GRID; i++)
      if (!(map[i] & 15)) level[i] = -1;
#define WATER(i) ((map[i] & 15) == SHALLOWS || (map[i] & 15) == SEA)
  for (int y = 0; y < GRID; y++)
    for (int x = 0; x < GRID; x++) {
      int around = -1, i = y * GRID + x;
      for (int d = 0; d < 9; d++) {
        int j = ((y + d / 3 - 1) & (GRID - 1)) * GRID + ((x + d % 3 - 1) & (GRID - 1)), l = was[j] == -1 ? 0 : was[j];
        if (j != i && l > around) around = l;
      }
      if (around >= 0 && was[i] > around + 2 * PATCH && (map[i] & 15) < 8) level[i] = (s16)around;
      // Nor is water a step above the sea in a strip one patch thin: stakes stand there in a
      // row, or a sign, and the map has them as a step so that no rider gets through.
      if (!beach || was[i] <= 0 || !WATER(i)) continue;
      for (int d = 0; d < 2; d++) {
        const int j = ((y - d) & (GRID - 1)) * GRID + ((x - !d) & (GRID - 1)), k = ((y + d) & (GRID - 1)) * GRID + ((x + !d) & (GRID - 1));
        const int a = was[j] < 0 ? 0 : was[j], b = was[k] < 0 ? 0 : was[k];
        if (a < was[i] && b < was[i] && level[i] == was[i]) level[i] = (s16)(a > b ? a : b);
      }
    }
  // And water without a level lies as low as the lowest ground it reaches, not as high as a
  // pier that stands in it.
  for (bool again = beach; again;) {
    again = false;
    for (int i = 0; i < GRID * GRID; i++) {
      if (map[i] >> 4 != NO_LEVEL || !WATER(i)) continue;
      for (int d = 0; d < 4; d++) {
        static const s8 to[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
        const int x = i % GRID + to[d][0], y = i / GRID + to[d][1];
        const int l = x < 0 || y < 0 || x >= GRID || y >= GRID || level[y * GRID + x] == -1 ? 0 : level[y * GRID + x];
        if (l >= 0 && (level[i] == -2 || l < level[i])) level[i] = (s16)l, again = true;
      }
    }
  }
#undef WATER
  // Ground without a level between two pieces of a road of one level, in a straight line, may
  // be that road going over another. It takes its level from the other ground beside it,
  // and if there is none, it is just the road itself.
  for (int i = 0; i < GRID * GRID; i++) {
    deck[i] = -1;
    if (level[i] != -2) continue;
    for (int d = 0; d < 2; d++) {
      const int a = along(map, i, d, 1 - d), b = along(map, i, -d, d - 1);
      if (a >= 0 && a == b && a > deck[i]) deck[i] = (s16)a;
    }
  }
  for (int pass = 0; pass < 8; pass++)
    for (int d = 0; d < 4; d++) {
      static const s8 to[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
      memcpy(was, level, sizeof was);
      for (int y = 0; y < GRID; y++)
        for (int x = 0; x < GRID; x++) {
          int i = y * GRID + x, j = ((y + to[d][1]) & (GRID - 1)) * GRID + ((x + to[d][0]) & (GRID - 1));
          if (was[i] != -2 || was[j] < 0 || (map[j] >> 4 == NO_LEVEL && !pass) || was[j] == deck[i] || (pass >= 4 && deck[i] < 0)) continue;
          level[i] = was[j];
        }
    }
  bool twice = s_city_bridge; // The two surfaces are traced separately below.
  s_between = 1e9f;
  for (int i = 0; i < GRID * GRID; i++) {
    if (level[i] == -2 && deck[i] >= 0) level[i] = deck[i];
    top[i] = level[i];
    if (deck[i] < 0 || abs(deck[i] - level[i]) < 2 * PATCH) continue;
    if (deck[i] < level[i]) top[i] = level[i], level[i] = deck[i];
    else top[i] = deck[i];
    twice = true;
    if ((level[i] + top[i]) * 0.5f < s_between) s_between = (level[i] + top[i]) * 0.5f;
  }
  u8 *raised = malloc(WORLD * WORLD);
  if (twice && !s_upper) s_upper = malloc((size_t)WORLD * WORLD * sizeof *s_upper);
  if (!raised || (twice && !s_upper)) { free(raised); return NULL; }
  for (int y = 0; y < WORLD; y++)
    for (int x = 0; x < WORLD; x++) {
      int i = (y >> 4) * GRID + (x >> 4), kind = map[i] & 15, a = x & 31, b = y & 31, rise = 0; // in halves
      if (map[i] >> 4 != NO_LEVEL) switch (kind) {
        case 8: rise = a; break;
        case 9: rise = b; break;
        case 10: rise = 32 - a; break;
        case 11: rise = 32 - b; break;
        case 12: rise = (a & 15) * 2; break;
        case 13: rise = (b & 15) * 2; break;
        case 14: rise = 32 - (a & 15) * 2; break;
        case 15: rise = 32 - (b & 15) * 2; break;
      }
      int h = level[i] < 0 ? 0 : level[i] * 2 + rise, up = top[i] < 0 ? 0 : top[i] * 2 + rise;
      s_low[y * WORLD + x] = (s16)h;
      if (twice) s_upper[y * WORLD + x] = (s16)up;
      raised[y * WORLD + x] = (u8)((kind && (h > 0 || kind >= 8) ? 1 : 0) | (kind && up != h ? 2 : 0));
    }
  s_two = twice;
  return raised;
}

// The row of the picture whose ground a run of the road with nothing around it is fixed to,
// -1: none. In the fortress it stands on the ground at its foot; or it reaches down past the
// edge of the road and hangs from there; or it is on what stands on the edge just below it.
// In the factory, where one road runs close above the next, what is in front of a road
// hangs from the edge of that road, however far down it reaches: the edge is where the
// ground behind it ends, or goes on at another height. STUMP: it is what the picture has
// left of the near wall of the fortress, which is built whole instead.
enum { STUMP = -2, LIFTED = 3, LOOSE = 4, OVER_RAIL = 48, BEYOND = 40 };
static int meets(int column, int bottom, int rows, bool *loose) {
  *loose = false;
  const u8 *seen = s_seen + column;
  const int top = bottom - rows + 1;
#define SEEN(v) ((v) >= 0 && (v) < PIC_H ? seen[(v) * PIC_W] : 0)
  if (s_hangs) {
    int v = top;
    while (v <= bottom && !SEEN(v)) v++;
    if (v <= bottom) {
      while (v <= bottom && SEEN(v + 1) && abs(SEEN(v + 1) - SEEN(v)) <= 2) v++;
      return s_edged && !SEEN(v + 1) ? STUMP : v; // down to the near edge of that ground: the rail there, and the truss
    }
  } else {
    for (int v = bottom + 1; v <= bottom + 1 + (s_edged ? LIFTED : 0); v++)
      if (SEEN(v)) {
        // What is in front of the far wall and one with it in the picture, an arch or a
        // post, would take the wall behind it out to its own foot: it is on that wall.
        int edge = bottom;
        while (s_edged && edge >= top && SEEN(edge)) edge--;
        return edge < bottom && edge - top >= BEYOND ? edge + 1 : v;
      }
    for (int v = bottom; v >= top; v--)
      if (SEEN(v)) return s_edged ? STUMP : v;
  }
  if (s_hangs && (SEEN(top - 1) || SEEN(top - 2))) return s_edged ? STUMP : SEEN(top - 1) ? top - 1 : top - 2;
  if (s_hangs && s_edged) { // a machine cut loose from the far rail it stands behind: it is seen over that rail, from the edge of its deck
    int v = bottom + 1, gap = 0, rail = 0;
    while (gap <= LOOSE && v < PIC_H && !s_up[v * PIC_W + column] && !SEEN(v)) v++, gap++;
    while (rail <= OVER_RAIL && v < PIC_H && s_up[v * PIC_W + column]) v++, rail++;
    if (gap <= LOOSE && rail && rail <= OVER_RAIL && SEEN(v)) return *loose = true, v;
  }
  for (int v = bottom + 1; v <= bottom + REACH; v++)
    if (SEEN(v)) return v;
  return SEEN(top - 1) ? top - 1 : SEEN(top - 2) ? top - 2 : -1;
#undef SEEN
}

static bool add_run(int column, int bottom, int rows) {
  if (s_runs == s_room) {
    int room = s_room ? s_room * 2 : 1 << 16;
    Run *more = realloc(s_run, room * sizeof *more);
    if (!more) return false;
    s_run = more, s_room = room;
  }
  Run *r = &s_run[s_runs++];
  r->column = (u16)column, r->foot = r->base = (s16)(bottom + 1), r->rows = (s16)rows;
  r->shade = 0, r->low = 0, r->way = r->stem = 0, r->built = r->deck = false, r->at = 0, r->of = 0, r->stands = OWN_FOOT;
  if (s_hollow) {
    bool loose;
    const int at = meets(column, bottom, rows, &loose);
    if (at == STUMP) {
      s_runs--;
      return true;
    }
    if (at >= 0 && shown(column, at, &r->x, &r->y, &r->h)) {
      r->h += (float)(at - (bottom + 1));
      r->base = (s16)at;
      r->dx = r->dy = 0;
      r->turns = false;
      r->stands = loose ? OVER_THE_RAIL : ON_GROUND;
      return true;
    }
  }
  foot((float)column, (float)(bottom + 1), &r->x, &r->y, &r->h);
  r->dx = r->dy = 0;
  r->turns = false;
  return true;
}

// What stands alone and is small is one thing: a palm, a post, a bush. The picture shows it
// from one side, and its leaves hang in the air there: they do not stand on the ground
// behind them. It is kept as a flat drawing on its lowest foot, which turns to the camera.
enum { SMALL = 80, HUT = 176, OVER = 12, ARM = 6 };
static bool s_open; // a track in the open: beach, desert. A hut there is one thing too, as wide as it is high
// A run once more, at another place: from there the other way, and no higher than a limit.
static bool again(int i, float x, float y, float dx, float dy, int limit) {
  if (s_runs == s_room) {
    int room = s_room ? s_room * 2 : 1 << 16;
    Run *more = realloc(s_run, room * sizeof *more);
    if (!more) return false;
    s_run = more, s_room = room;
  }
  Run *r = &s_run[s_runs];
  *r = s_run[i];
  if ((int)r->h + r->rows > limit) r->rows = (s16)(limit - (int)r->h);
  if (r->rows <= 0) return true;
  r->x = x, r->y = y, r->dx = dx, r->dy = dy;
  s_runs++;
  return true;
}
static int root(int *of, int i) {
  while (of[i] != i) i = of[i] = of[of[i]];
  return i;
}
// What is long stands on a line: a fence along the road. The picture draws its boards aslant
// and with gaps, so the lowest pixel of a column is not always on that line; and the line
// runs one of the two ways the track does, half a row up or down for each column. Where most
// columns around agree on such a line, all of them stand on it. Where they do not, the thing
// runs away from the picture's side, one board behind the other, and each stands on its own foot.
//
// A wall that the picture shows with its end, the ruin of a house in the city, is as thick
// as that end is wide: a block, of which the picture has two sides. The other two are those
// again, each across from its own, the short one no higher than the wall is where it ends.
enum { AROUND_HERE = 12, AGREE = 6, NEAR_LINE = 3, RAIL = 28, SLIVER = 6, MAST = 28, THIN = 8, FURTHER = 24, APART = 6, POSTS = 4, OPENING = 40 };
enum { STRETCHES = 64, JOINT = 4, THICK_LEAST = 6, THICK_MOST = 32, WALL_HIGH = 36, ITS_END = 3, SPIKE = 6 };
static bool small_things(const int *first) {
  typedef struct { int left, right, foot, from, to, runs, top, arm; } Thing;
  typedef struct { int from, to, way, top; } Stretch; // columns that stand on one line, the way it runs, and how high they go
  const int all = s_runs;
  int *of = malloc((s_runs + 1) * sizeof *of), *next = malloc((s_runs + 1) * sizeof *next);
  Thing *th = malloc((s_runs + 1) * sizeof *th);
  static int low[PIC_W], fit[PIC_W], twice[PIC_W], went[PIC_W]; // twice: the row of the line at a column, by halves; went: the way of that line
  if (!of || !th || !next) { free(of); free(th); free(next); return false; }
  for (int i = 0; i < all; i++) of[i] = i;
  for (int u = 0; u + 1 < PIC_W; u++)
    for (int i = first[u]; i < first[u + 1]; i++)
      for (int j = first[u + 1]; j < first[u + 2]; j++) {
        const Run *a = &s_run[i], *b = &s_run[j];
        if (a->foot - a->rows <= b->foot && b->foot - b->rows <= a->foot) of[root(of, i)] = root(of, j);
      }
#define ONE(t) ((t)->right - (t)->left < SMALL || (s_open && (t)->right - (t)->left < HUT && ((t)->foot - (t)->top) * 4 >= ((t)->right - (t)->left) * 3))
  for (int i = 0; i < all; i++) th[i] = (Thing){PIC_W, -1, -1, 0, 0, -1, PIC_H, 0};
  for (int i = 0; i < all; i++) {
    Thing *t = &th[root(of, i)];
    const Run *r = &s_run[i];
    next[i] = t->runs, t->runs = i; // the runs of a thing, one after the other
    if (r->column < t->left) t->left = r->column;
    if (r->column > t->right) t->right = r->column;
    if (r->foot - r->rows < t->top) t->top = r->foot - r->rows;
    if (r->base > t->foot) t->foot = r->base, t->from = t->to = r->column;
    else if (r->base >= t->foot - 1) t->to = r->column; // the columns come in order
  }
  // In the factory the tidying of its edges leaves a column or two standing far above those
  // beside it, a hair against the sky: cut down to what stands on both sides of it.
  for (int n = 0; n < all && s_hangs; n++) {
    const Thing *t = &th[n];
    if (t->runs < 0) continue;
    for (int u = t->left; u <= t->right; u++) low[u] = PIC_H; // here: the top of each column
    for (int i = t->runs; i >= 0; i = next[i])
      if (s_run[i].foot - s_run[i].rows < low[s_run[i].column]) low[s_run[i].column] = s_run[i].foot - s_run[i].rows;
    for (int u = t->left; u <= t->right; u++) {
      int level = PIC_H; // the highest that SPIKE columns in a row reach, this one among them
      for (int a = u - SPIKE + 1; a <= u; a++) {
        int lowest = 0;
        for (int k = a; k < a + SPIKE; k++) {
          const int top = k < t->left || k > t->right ? t->foot : low[k];
          if (top > lowest) lowest = top;
        }
        if (lowest < level) level = lowest;
      }
      fit[u] = level - low[u] >= MAST ? level : -1;
    }
    for (int i = t->runs; i >= 0; i = next[i]) {
      Run *r = &s_run[i];
      const int cut = fit[r->column];
      if (cut >= 0 && r->foot - r->rows < cut) r->rows = (s16)(r->foot > cut ? r->foot - cut : 0);
    }
  }
  // An arm: columns to one side of the foot only that end high above the ground, and whose
  // tops go up or down by a row every two columns, as all that runs along the track does
  // in the picture. Up to the right, it runs along x; down to the right, along y.
  for (int n = 0; n < all; n++) {
    Thing *t = &th[n];
    if (t->runs < 0 || !ONE(t)) continue;
    const int middle = (t->from + t->to + 1) / 2;
    int side[2] = {0, 0}, up = 0, down = 0;
    for (int u = t->left; u <= t->right + 2 && u < PIC_W; u++) low[u] = -1, fit[u] = PIC_H;
    for (int i = t->runs; i >= 0; i = next[i]) {
      const Run *r = &s_run[i];
      if (r->foot > low[r->column]) low[r->column] = r->foot;
      if (r->foot - r->rows < fit[r->column]) fit[r->column] = r->foot - r->rows;
    }
#define HANGS(u) (low[u] >= 0 && t->foot - low[u] > abs((u) - middle) / 2 + OVER)
    for (int u = t->left; u <= t->right; u++) {
      if (!HANGS(u)) continue;
      side[u >= middle]++;
      if (u + 2 <= t->right && HANGS(u + 2)) up += fit[u + 2] - fit[u] == -1, down += fit[u + 2] - fit[u] == 1;
    }
#undef HANGS
    if ((side[0] > side[1] ? side[1] * 4 > side[0] : side[0] * 4 > side[1]) || side[0] + side[1] < ARM) continue;
    t->arm = up >= ARM && up >= 2 * down ? 1 : down >= ARM && down >= 2 * up ? 2 : 0;
  }
  for (int i = 0; i < all; i++) {
    const Thing *t = &th[root(of, i)];
    Run *r = &s_run[i];
    if (!ONE(t)) continue;
    if (s_edged && t->foot - t->top >= MAST && (t->right - t->left < SLIVER || t->foot - t->top >= THIN * (t->right - t->left + 1))) { // a sliver that the tidying of the edges left over
      r->rows = 0;
      continue;
    }
    const float middle = (t->from + t->to + 1) * 0.5f;
    float h;
    stand(middle, (float)t->foot, &r->x, &r->y, &h);
    r->h = h + (float)(t->foot - r->foot);
    r->dx = (float)r->column - middle;
    r->turns = true;
    r->way = (u8)t->arm, r->stem = (u8)((t->to - t->from) / 2 + 2);
  }
  for (int n = 0; n < all && !s_hollow; n++) {
    const Thing *t = &th[n];
    if (t->runs < 0 || ONE(t)) continue;
    for (int u = t->left; u <= t->right; u++) low[u] = fit[u] = -1;
    for (int i = t->runs; i >= 0; i = next[i])
      if (s_run[i].base > low[s_run[i].column]) low[s_run[i].column] = s_run[i].base;
    for (int u = t->left; u <= t->right; u++) {
      int best = 0, columns = 0;
      if (low[u] < 0) continue;
      for (int way = -1; way <= 1; way += 2) { // twice the row of the line where it crosses column 0
        int top[3] = {-(1 << 30), -(1 << 30), -(1 << 30)}, agree = 0;
        columns = 0;
        for (int k = u - AROUND_HERE; k <= u + AROUND_HERE; k++) {
          if (k < t->left || k > t->right || low[k] < 0) continue;
          int key = 2 * low[k] - way * k;
          columns++;
          for (int j = 0; j < 3; j++)
            if (key > top[j]) { const int was = top[j]; top[j] = key, key = was; }
        }
        const int line = top[2] > -(1 << 30) ? top[2] : top[0];
        for (int k = u - AROUND_HERE; k <= u + AROUND_HERE; k++)
          if (k >= t->left && k <= t->right && low[k] >= 0 && abs(2 * low[k] - way * k - line) <= NEAR_LINE) agree++;
        if (agree > best) best = agree, fit[u] = (line + way * u + 1) >> 1, twice[u] = line + way * u, went[u] = way;
      }
      if (best >= AGREE && 2 * best >= columns) continue;
      // A fence of posts with a band between them: only the posts reach the ground, a few
      // columns each. Two posts or more on one line, and all the rest hanging above it no
      // higher than a fence is: the band hangs from that line too.
      fit[u] = -1, best = 0;
      for (int way = -1; way <= 1; way += 2) {
        int top[3] = {-(1 << 30), -(1 << 30), -(1 << 30)}, agree = 0, posts = 0, hang = 0, last = -(1 << 30);
        columns = 0;
        for (int k = u - FURTHER; k <= u + FURTHER; k++) {
          if (k < t->left || k > t->right || low[k] < 0) continue;
          int key = 2 * low[k] - way * k;
          columns++;
          for (int j = 0; j < 3; j++)
            if (key > top[j]) { const int was = top[j]; top[j] = key, key = was; }
        }
        const int line = top[2] > -(1 << 30) ? top[2] : top[0];
        for (int k = u - FURTHER; k <= u + FURTHER; k++) {
          if (k < t->left || k > t->right || low[k] < 0) continue;
          const int off = line - (2 * low[k] - way * k);
          if (abs(off) <= NEAR_LINE) agree++, posts += k - last > APART, last = k;
          hang += off >= -NEAR_LINE && off <= 2 * RAIL;
        }
        if (posts >= 2 && agree >= POSTS && hang >= columns - 2 && agree > best) best = agree, fit[u] = (line + way * u + 1) >> 1, twice[u] = line + way * u, went[u] = way;
      }
    }
    // And what a column has above an opening in a wall that stands on the line, the arch of
    // a window in a ruin and the boards nailed across it, is that wall still: it does not
    // stand on the ground it is seen against, in the city. In the open a stack of bales behind a
    // fence is seen like that, and stands where it stands.
    for (int u = t->left; u <= t->right; u++) {
      const int to = fit[u];
      for (int i = first[u], reach = -1; i < first[u + 1]; i++) { // reach: the top row of what the line has in this column so far
        Run *r = &s_run[i];
        if (root(of, i) != n || to < r->base || (r->base < to - RAIL && (s_open || reach < 0 || r->foot < reach - OPENING))) continue;
        float h;
        stand((float)u, twice[u] * 0.5f, &r->x, &r->y, &h); // on the line itself, not on its rows: those are a stair
        r->h = h + (float)(to - r->foot);
        r->base = (s16)to;
        reach = r->foot - r->rows;
      }
    }
    if (s_open) continue;
    Stretch st[STRETCHES];
    int stretches = 0;
    for (int a = t->left; a <= t->right && stretches < STRETCHES; a++) {
      if (fit[a] < 0) continue;
      Stretch *s = &st[stretches++];
      *s = (Stretch){a, a, went[a], 0};
      while (s->to < t->right && fit[s->to + 1] >= 0 && went[s->to + 1] == s->way && abs(twice[s->to + 1] - twice[s->to] - s->way) <= 2) s->to++;
      for (int u = a; u <= s->to; u++)
        for (int i = first[u]; i < first[u + 1]; i++)
          if (root(of, i) == n && s_run[i].base == fit[u] && (int)s_run[i].h + s_run[i].rows > s->top) s->top = (int)s_run[i].h + s_run[i].rows;
      a = s->to;
    }
    // Two sides at a corner: the one that runs down to it in the picture, along y, and the
    // one that goes up from it, along x.
    for (int k = 0; k + 1 < stretches; k++) {
      const Stretch *p = &st[k], *q = &st[k + 1];
      const int deep = p->to - p->from + 1, wide = q->to - q->from + 1, thick = deep < wide ? deep : wide;
      if (p->way != 1 || q->way != -1 || q->from - p->to > JOINT || thick < THICK_LEAST || thick > THICK_MOST || deep + wide < 3 * thick) continue;
      if ((p->top > q->top ? p->top : q->top) < WALL_HIGH || (p->top < q->top ? p->top : q->top) < WALL_HIGH / 2) continue;
      float far_x = 0, far_y = 0; // where the side along x ends, and where the one along y begins
      int limit[2] = {1 << 20, 1 << 20}; // how high the long side is there, for the short one that closes it
      for (int end = 0; end < 2; end++) {
        const Stretch *s = end ? q : p;
        int top = 0;
        for (int d = 0; d < ITS_END && d <= s->to - s->from; d++) {
          const int u = end ? s->to - d : s->from + d;
          for (int i = first[u]; i < first[u + 1]; i++) {
            const Run *r = &s_run[i];
            if (root(of, i) != n || r->base != fit[u]) continue;
            if ((int)r->h + r->rows > top) top = (int)r->h + r->rows;
            if (!d && end) far_x = r->x + 1;
            if (!d && !end) far_y = r->y;
          }
        }
        if ((end ? wide : deep) > thick) limit[end] = top;
      }
      for (int u = p->from; u <= q->to; u++) {
        const bool along_y = u <= p->to;
        if (u > p->to && u < q->from) continue;
        for (int i = first[u]; i < first[u + 1]; i++) {
          if (root(of, i) != n || s_run[i].base != fit[u]) continue;
          if (along_y ? !again(i, far_x, s_run[i].y + 1, 0, -1, limit[1]) : !again(i, s_run[i].x + 1, far_y, -1, 0, limit[0])) { free(of); free(th); free(next); return false; }
        }
      }
    }
  }
  free(of);
  free(th);
  free(next);
  return true;
}

// The road with nothing around it. Which places of the picture show ground: along each
// column from the far end of the track to the near one, so that what is nearer covers.
// Then the lower layer where it shows none: most of it is the one colour of nothing. What
// goes up from the far edge of the road is a wall that stands on that edge, and what goes
// down from the near edge is the side of the road, which hangs from it. Both join what stands.
// The colour of nothing: the tiles of a rail have their own, a shade off the one all around.
static bool blank(int place) {
  const int c = g.cgram[place], v = g.cgram[s_void];
  return c == v || (abs((c & 31) - (v & 31)) <= 1 && abs((c >> 5 & 31) - (v >> 5 & 31)) <= 1 && abs((c >> 10 & 31) - (v >> 10 & 31)) <= 1);
}
static void shows(void) {
  const u8 *map = s_map;
  memset(s_seen, 0, (size_t)PIC_W * PIC_H);
  for (int c = 0; c < GRID * GRID; c++) { // every patch of ground, at each half of a point; the highest is in front
    if (!(map[c] & 15)) continue;
    for (int k = 0; k < 4 * PATCH * PATCH; k++) {
      const int a = k % (2 * PATCH), b = k / (2 * PATCH), x2 = c % GRID * 2 * PATCH + a, y2 = c / GRID * 2 * PATCH + b;
      const int h2 = s_high[(y2 >> 1) * WORLD + (x2 >> 1)], u = (x2 + y2) >> 1, v = (y2 - x2 + 4 * LEVEL - 2 * h2) >> 2;
      u8 *at = s_seen + v * PIC_W + u;
      if (v >= 0 && v < PIC_H && *at < 1 + h2 / 4) *at = (u8)(1 + h2 / 4);
    }
  }
  for (int v = 1; v + 2 < PIC_H; v++) // a slope leaves a row out here and there
    for (int u = 0; u < PIC_W; u++) {
      u8 *at = s_seen + v * PIC_W + u;
      if (!*at && at[-PIC_W] && (at[PIC_W] || at[2 * PIC_W]) && abs(at[-PIC_W] - (at[PIC_W] ? at[PIC_W] : at[2 * PIC_W])) <= 2) *at = at[-PIC_W];
    }
}
static void hollow(void) {
  const size_t size = (size_t)PIC_W * PIC_H;
  shows();
  static u32 count[256];
  memset(count, 0, sizeof count);
  for (size_t i = 0; i < size; i++)
    if (!s_seen[i] && !s_up[i]) count[s_ground[i]]++;
  s_void = 0;
  for (int i = 1; i < 256; i++)
    if (count[i] > count[s_void]) s_void = i;
  for (int v = PIC_H - 2; v >= 0; v--) // walls, from their foot up
    for (int u = 0; u < PIC_W; u++) {
      if (s_seen[v * PIC_W + u] || !s_seen[(v + 1) * PIC_W + u]) continue;
      const u8 *seen = s_seen + u;
      u8 *up = s_up + u, *low = s_ground + u;
      int last = -1;
      for (int r = v, gap = 0; r >= 0 && v - r < WALL && !seen[r * PIC_W]; r--) {
        if (up[r * PIC_W] || !blank(low[r * PIC_W])) last = r, gap = 0;
        else if (++gap > GAP) break;
      }
      for (int r = v; last >= 0 && r >= last; r--) {
        if (!up[r * PIC_W]) up[r * PIC_W] = low[r * PIC_W];
        low[r * PIC_W] = (u8)s_void;
      }
    }
  for (int v = 1; v < PIC_H; v++) // sides, from their edge down
    for (int u = 0; u < PIC_W; u++) {
      if (s_seen[v * PIC_W + u] || !s_seen[(v - 1) * PIC_W + u]) continue;
      const u8 *seen = s_seen + u;
      u8 *up = s_up + u, *low = s_ground + u;
      int last = -1;
      for (int r = v, gap = 0; r < PIC_H && r - v < WALL && !seen[r * PIC_W]; r++) {
        if (!blank(low[r * PIC_W])) last = r, gap = 0;
        else if (++gap > GAP) break;
      }
      for (int r = v; r <= last; r++) {
        if (!up[r * PIC_W]) up[r * PIC_W] = low[r * PIC_W];
        low[r * PIC_W] = (u8)s_void;
      }
    }
  for (int v = PIC_H - 1; v >= 0; v--) // nothing stands, whichever layer it is in
    for (int u = 0; u < PIC_W; u++) {
      u8 *up = s_up + u;
      const u8 *seen = s_seen + u;
      if (!up[v * PIC_W] || seen[v * PIC_W] || !blank(up[v * PIC_W]) || (v + 1 < PIC_H && up[(v + 1) * PIC_W])) continue;
      for (int r = v; r >= 0 && up[r * PIC_W] && !seen[r * PIC_W] && blank(up[r * PIC_W]); r--) up[r * PIC_W] = 0;
    }
  for (int u = 0; u < PIC_W; u++) // nor does the nothing on top of a thing: a wall is no higher for the empty tiles above it
    for (int v = 0, open = 1; v < PIC_H; v++) {
      u8 *at = s_up + v * PIC_W + u;
      if (*at && open && !s_seen[v * PIC_W + u] && blank(*at)) *at = 0;
      open = !*at;
    }
}

// The edge of a road that runs aslant is a stair in the map and a straight line in the
// picture. What meets the ground along such an edge would stand in a zigzag: each run is
// put on the line through its neighbours, as far to the left as to the right.
static int beside(const int *first, int i, int column) {
  int best = -1;
  if (i < 0 || column < 0 || column >= PIC_W) return -1;
  for (int j = first[column]; j < first[column + 1]; j++)
    if (!s_run[j].turns && abs(s_run[j].base - s_run[i].base) <= 2 && (best < 0 || abs(s_run[j].base - s_run[i].base) < abs(s_run[best].base - s_run[i].base))) best = j;
  return best;
}
static bool straighten(const int *first) {
  int *left = malloc((s_runs + 1) * sizeof *left), *right = malloc((s_runs + 1) * sizeof *right);
  float *line = malloc((s_runs + 1) * sizeof *line);
  if (!left || !right || !line) { free(left); free(right); free(line); return false; }
  for (int i = 0; i < s_runs; i++) left[i] = beside(first, i, s_run[i].column - 1), right[i] = beside(first, i, s_run[i].column + 1);
  for (int i = 0; i < s_runs; i++) {
    float sum = s_run[i].base;
    int n = 1;
    for (int k = 0, l = i, r = i; k < EVEN; k++) {
      l = left[l], r = right[r];
      if (l < 0 || r < 0) break;
      sum += s_run[l].base + s_run[r].base, n += 2;
    }
    line[i] = sum / n;
  }
  for (int i = 0; i < s_runs; i++) {
    Run *r = &s_run[i];
    if (r->turns) continue;
    const float ground = r->h - (r->base - r->foot), d = line[i] - LEVEL + ground;
    r->x = r->column * 0.5f - d, r->y = r->column * 0.5f + d;
    r->h = ground + line[i] - r->foot;
  }
  free(left);
  free(right);
  free(line);
  return true;
}

// ---- the houses ---------------------------------------------------------------------------------
// A house of the city is a box, and the picture shows it from above its near corner: the two
// walls that look the picture's way, one with its windows and one in the dark, and the flat
// roof, which is one plain colour inside its rim. As a curtain the roof would stand up behind
// the walls. So the houses are found by their roofs and built again: the box, the wall with
// the windows on all four sides of it, and the roof lying on top.
//
// In the picture a point of the track x, y as high as h is at u = x + y, v = (y - x) / 2 +
// 1024 - h. With a = u - 2v and b = u + 2v the edges of a roof are lines of one a or one b:
// a = 2x - 2048 + 2h, b = 2y + 2048 - 2h.
typedef struct { s16 x0, y0, x1, y1, h, slid; bool windows_left, roofless; u32 left, right, roof; int shown; } House; // slid: so far towards the picture's front from where it is drawn; shown: how much of the window side is visible, of 256
static House *s_house;
static int s_houses;
enum { CITY = 0, ROOF_AREA = 400, RIM_FAR = 22, RIM_NEAR = 1, HOUSES = 400, LOWEST = 60, HIGHEST = 230, FOOTING = 12, SIDE_SHADE = 56, AROUND = 3, SMALLEST = 12, INSIDE = 6, SNAP = 3, EAVES = 28, USUAL = 3, ROOF_SURE = 2500, SHOWN = 100, ASIDE = 48 };
typedef struct { int a0, a1, b0, b1, area, colour; } Flat;
// A raised road may run through the picture of a house, behind it or in front of it. For
// each place of the picture: 0, or how near the raised ground shown there is, y - x and this.
enum { NEARNESS = WORLD + 1, IN_DOUBT = 4 };
static const s16 *s_in_front;
static inline int of_house(int u, int v, int near) { // what stands at a place, if something this near is what shows there
  if (u < 0 || v < 0 || u >= PIC_W || v >= PIC_H) return 0;
  const int road = s_in_front[v * PIC_W + u];
  return road && road - NEARNESS > near + IN_DOUBT ? 0 : s_up[v * PIC_W + u];
}

// The scenery is built just once, often on the first frame of the fade from black.
// In CGRAM the buildings, the sea and the shore may still be the same black.
// The game keeps the unfaded palette in work RAM. Only the analysis uses it.
static u16 track_colour(int index) { return (u16)ram16(0x3000 + 2 * index); }

// The pieces of what stands that are of one colour each, with how far each reaches: those
// that are big enough. Gives how many.
static int flats(Flat **out) {
  typedef struct { u16 from, to, colour; } Bit;
  static int first[PIC_H + 1];
  Bit *bit = NULL;
  int n = 0, room = 0;
  *out = NULL;
  for (int v = 0; v < PIC_H; v++) {
    const u8 *row = s_up + v * PIC_W;
    first[v] = n;
    for (int u = 0; u < PIC_W;) {
      if (!row[u]) { u++; continue; }
      const int from = u;
      const u16 colour = track_colour(row[u]); // the same colour may be at more than one place of the palette
      while (u < PIC_W && row[u] && track_colour(row[u]) == colour) u++;
      if (n == room) {
        room = room ? room * 2 : 1 << 16;
        Bit *more = realloc(bit, room * sizeof *more);
        if (!more) { free(bit); return 0; }
        bit = more;
      }
      bit[n++] = (Bit){(u16)from, (u16)u, row[from]};
    }
  }
  first[PIC_H] = n;
  int *of = malloc((n + 1) * sizeof *of);
  Flat *flat = malloc((n + 1) * sizeof *flat);
  if (!of || !flat) { free(bit); free(of); free(flat); return 0; }
  for (int i = 0; i < n; i++) of[i] = i, flat[i] = (Flat){1 << 30, -(1 << 30), 1 << 30, -(1 << 30), 0, bit[i].colour};
  for (int v = 1; v < PIC_H; v++)
    for (int i = first[v - 1], j = first[v]; i < first[v] && j < first[v + 1];) {
      if (bit[i].from < bit[j].to && bit[j].from < bit[i].to && track_colour(bit[i].colour) == track_colour(bit[j].colour)) of[root(of, i)] = root(of, j);
      if (bit[i].to < bit[j].to) i++;
      else j++;
    }
  for (int v = 0; v < PIC_H; v++)
    for (int i = first[v]; i < first[v + 1]; i++) {
      Flat *f = &flat[root(of, i)];
      const int from = bit[i].from, to = bit[i].to - 1;
      if (from - 2 * v < f->a0) f->a0 = from - 2 * v;
      if (to - 2 * v > f->a1) f->a1 = to - 2 * v;
      if (from + 2 * v < f->b0) f->b0 = from + 2 * v;
      if (to + 2 * v > f->b1) f->b1 = to + 2 * v;
      f->area += to - from + 1;
    }
  int kept = 0;
  for (int i = 0; i < n; i++)
    if (flat[i].area >= ROOF_AREA) flat[kept++] = flat[i];
  free(bit);
  free(of);
  *out = flat;
  return kept;
}
static bool is_roof(const Flat *f, int part) { // it fills so many hundredths of the lozenge it lies in
  return (long long)f->area * 400 >= (long long)(f->a1 - f->a0 + 2) * (f->b1 - f->b0 + 2) * part;
}

// The house under a roof: how high its walls are says where it stands. They reach from the
// near edge of the roof down to where what stands ends, as most columns have it; steps and
// the feet of its corners reach a little further down, on to the pavement. Something in front of the house
// makes them look longer, and then the house would stand on the road: of the heights that
// many columns have, it is the one with the most that leaves the road free. False: none.
static bool on_road(const House *o) {
  for (int y = (o->y0 + INSIDE) >> 4; y <= (o->y1 - INSIDE) >> 4; y++)
    for (int x = (o->x0 + INSIDE) >> 4; x <= (o->x1 - INSIDE) >> 4; x++)
      if (x >= 0 && y >= 0 && x < GRID && y < GRID && (s_map[y * GRID + x] & 15) && s_map[y * GRID + x] >> 4 != NO_LEVEL) return true; // ground without a level may be what a raised road hides
  return false;
}
static int snap(int at) { // the houses stand on a grid of eight
  const int to = (at + 4) & ~7;
  return abs(to - at) <= SNAP ? to : at;
}
static House stood(const Flat *f, int h) { // the house under a roof, if its walls are so high
  const int an = f->a0 - RIM_NEAR, am = f->a1 + RIM_FAR, bm = f->b0 - RIM_FAR, bn = f->b1 + RIM_NEAR;
  return (House){(s16)snap((an + 2048 - 2 * h) >> 1), (s16)snap((bm - 2048 + 2 * h + 1) >> 1), (s16)snap((am + 2048 - 2 * h + 1) >> 1), (s16)snap((bn - 2048 + 2 * h) >> 1), (s16)h, 0, false, false, (u32)f->colour, 0, 0, 0};
}
static int s_ends[HIGHEST + 2]; // how many columns under a roof end so far below its near edge
static int measure(const Flat *f) { // gives how many columns there are
  int *count = s_ends;
  const int an = f->a0 - RIM_NEAR, am = f->a1 + RIM_FAR, bm = f->b0 - RIM_FAR, bn = f->b1 + RIM_NEAR;
  int columns = 0;
  memset(s_ends, 0, sizeof s_ends);
  for (int u = (an + bm) / 2; u <= (am + bn) / 2; u++) {
    const int edge = (u - an < bn - u ? u - an : bn - u) / 2;
    if (u < 0 || u >= PIC_W || edge < 0 || edge >= PIC_H || !s_up[edge * PIC_W + u]) continue;
    int v = edge;
    while (v + 1 < PIC_H && s_up[(v + 1) * PIC_W + u]) v++;
    columns++;
    if (v + 1 - edge <= HIGHEST) count[v + 1 - edge]++;
  }
  return columns;
}
static bool house_under(const Flat *f, House *o, bool *sure) {
  int *count = s_ends;
  const int columns = measure(f);
  for (int tries = 0; tries < 4; tries++) {
    int most = 0, with = 0;
    for (int d = LOWEST; d <= HIGHEST; d++)
      if (count[d - 1] + count[d] + count[d + 1] > with) most = d, with = count[d - 1] + count[d] + count[d + 1];
    if (with < 3 || with < columns / 16) return false;
    *o = stood(f, most);
    *sure = with >= columns / 3;
    if (o->x1 - o->x0 < SMALLEST || o->y1 - o->y0 < SMALLEST) return false;
    if (!on_road(o)) return true;
    for (int d = most - 2; d <= most + FOOTING && d <= HIGHEST; d++) count[d] = 0;
  }
  return false;
}
// Where a raised road hides the walls there is nothing to measure. But the same house stands
// elsewhere: one with the same roof, and the same wall below the eaves.
static bool same_house(const Flat *f, const Flat *g) {
  if (abs((f->a1 - f->a0) - (g->a1 - g->a0)) > 1 || abs((f->b1 - f->b0) - (g->b1 - g->b0)) > 1) return false;
  const int an = f->a0, bn = f->b1, from = (f->a0 + f->b0) / 2, to = (f->a1 + f->b1) / 2, by_u = (g->a0 + g->b0) / 2 - from;
  int same = 0, all = 0;
  for (int u = from; u <= to; u++) {
    const int edge = (u - an < bn - u ? u - an : bn - u) / 2, w = u + by_u, other = (w - g->a0 < g->b1 - w ? w - g->a0 : g->b1 - w) / 2;
    for (int k = 4; k < EAVES; k++) {
      if (u < 0 || w < 0 || u >= PIC_W || w >= PIC_W || edge + k >= PIC_H || other + k >= PIC_H || edge < 0 || other < 0) continue;
      const int p = s_up[(edge + k) * PIC_W + u], q = s_up[(other + k) * PIC_W + w];
      if (p && q) all++, same += (p & 15) == (q & 15);
    }
  }
  return all > 200 && same * 8 >= all * 7;
}

static int nearer(const void *a, const void *b) { // the house nearer to the picture's side first
  const House *p = a, *q = b;
  return (q->y1 - q->x0) - (p->y1 - p->x0);
}
// A wall of a house out of the picture: so many columns of h pixels, each from the foot up,
// the first at u and then one further right and step half rows down each. Gives its place;
// *plain is how much of it is one colour, of 256.
static u8 *wall(int u, int row2, int step, int columns, int h, int *plain, int *there) {
  u8 *to = keep((u32)columns * h);
  static u32 count[256];
  if (!to) return NULL;
  memset(count, 0, sizeof count);
  for (int i = 0; i < columns; i++)
    for (int k = 0; k < h; k++) {
      const u8 c = (u8)of_house(u + i, ((row2 + i * step) >> 1) - 1 - k, row2 + i * step - 2 * LEVEL);
      to[i * h + k] = c;
      count[c]++;
    }
  int most = 1;
  for (int c = 2; c < 256; c++)
    if (count[c] > count[most]) most = c;
  *plain = (int)((u64)count[most] * 256 / ((u64)columns * h - count[0] + 1));
  *there = (int)(256 - (u64)count[0] * 256 / ((u64)columns * h));
  // What another house in front has taken, and where the wall stands back between its
  // corners: filled from the same height beside it, or from above.
  for (int k = h - 1; k >= 0; k--)
    for (int i = 0; i < columns; i++) {
      if (to[i * h + k]) continue;
      u8 c = 0;
      for (int d = 1; d < columns && !c; d++) {
        if (i - d >= 0 && to[(i - d) * h + k]) c = to[(i - d) * h + k];
        else if (i + d < columns && to[(i + d) * h + k]) c = to[(i + d) * h + k];
      }
      if (!c && k + 1 < h) c = to[i * h + k + 1];
      to[i * h + k] = c ? c : (u8)most;
    }
  return to;
}
static bool built(float x, float y, float ground, float dx, float dy, const u8 *pixels, int h, int shade, int of, int low) {
  if (s_runs == s_room) {
    int room = s_room ? s_room * 2 : 1 << 16;
    Run *more = realloc(s_run, room * sizeof *more);
    if (!more) return false;
    s_run = more, s_room = room;
  }
  s_run[s_runs++] = (Run){x, y, ground, dx, dy, (u32)(pixels - s_pixels_up), 0, 0, (u16)of, 0, (s16)h, 0, (u8)shade, (u8)low, 0, 0, false, true, false, OWN_FOOT, 0, 0, 0};
  return true;
}

// How unlike the walls of two houses are, of 256; 257 if they are not of one size. Every
// third pixel is looked at, and no further than it takes to say they are no twins.
enum { TWIN = 26, EVERY = 3 };
static int unlike(const House *a, const House *b) {
  const int wide = a->x1 - a->x0, deep = a->y1 - a->y0, all = (wide + deep) * a->h / EVERY;
  if (wide != b->x1 - b->x0 || deep != b->y1 - b->y0 || a->h != b->h || !all) return 257;
  const int most = all * TWIN / 256;
  int differ = 0;
  const u8 *p = s_pixels_up + a->left, *q = s_pixels_up + b->left;
  for (int i = 0; i < deep * a->h && differ <= most; i += EVERY) differ += p[i] != q[i];
  p = s_pixels_up + a->right, q = s_pixels_up + b->right;
  for (int i = 0; i < wide * a->h && differ <= most; i += EVERY) differ += p[i] != q[i];
  return differ * 256 / all;
}
static int lit(const House *o) { // how light the wall is that goes on all its sides
  const u8 *p = s_pixels_up + (o->windows_left ? o->left : o->right);
  const int n = (o->windows_left ? o->y1 - o->y0 : o->x1 - o->x0) * o->h;
  long sum = 0;
  for (int i = 0; i < n; i += EVERY) {
    const u16 c = track_colour(p[i]);
    sum += (c & 31) + (c >> 5 & 31) + (c >> 10 & 31);
  }
  return n ? (int)(sum * 8 * EVERY / n) : 0;
}
static bool houses(void) {
  s_houses = 0;
  // A roof is a piece of one colour that fills the lozenge it lies in, with walls below it.
  Flat *flat;
  const int n = flats(&flat);
  static u16 roof_of[HOUSES];
  static bool sure[HOUSES];
  static int usual[HIGHEST + 2];
  memset(usual, 0, sizeof usual);
  for (int i = 0; i < n && i < 0x10000 && s_houses < HOUSES; i++)
    if (is_roof(&flat[i], 55) && house_under(&flat[i], &s_house[s_houses], &sure[s_houses])) roof_of[s_houses] = (u16)i, usual[s_house[s_houses++].h]++;
  // The houses of a city come in a few heights. One measured to another height, and that by
  // few columns, was not measured well.
  int measured = 0;
  for (int k = 0; k < s_houses; k++) {
    const int h = s_house[k].h;
    if (!sure[k] && usual[h - 1] + usual[h] + usual[h + 1] < USUAL) continue;
    flat[roof_of[k]].area = 0;
    roof_of[measured] = roof_of[k], s_house[measured++] = s_house[k];
  }
  s_houses = measured;
  for (int i = 0; i < n && i < 0x10000 && s_houses < HOUSES; i++) {
    if (flat[i].area < ROOF_SURE || !is_roof(&flat[i], 55)) continue;
    bool found = false;
    for (int k = 0; k < measured && !found; k++) {
      House o = stood(&flat[i], s_house[k].h);
      if (!same_house(&flat[i], &flat[roof_of[k]]) || on_road(&o)) continue;
      s_house[s_houses++] = o, found = true;
    }
    // None like it: then of the heights that put it on the grid and off the road, the one
    // that most columns end at, few as they are; a usual one first.
    int best = 0, with = 1;
    const int columns = found ? 0 : measure(&flat[i]);
    for (int h = LOWEST; h <= HIGHEST && !found; h++) {
      const House o = stood(&flat[i], h);
      const int ends = (s_ends[h - 1] + s_ends[h] + s_ends[h + 1]) * 2 + (usual[h] >= USUAL);
      if (ends > with && ((flat[i].a0 - RIM_NEAR + 2048 - 2 * h + 2) >> 1 & 7) <= 2 && !on_road(&o) && o.x1 - o.x0 >= SMALLEST && o.y1 - o.y0 >= SMALLEST) best = h, with = ends;
    }
    if (best) s_house[s_houses++] = stood(&flat[i], best);
    if (best || found) continue;
    // Or its walls show well, and yet they stand in a raised road: the picture has that road
    // pass behind the house, where there is no room for it. The house steps out of its way.
    for (int h = LOWEST; h <= HIGHEST; h++)
      if (s_ends[h - 1] + s_ends[h] + s_ends[h + 1] > with) best = h, with = s_ends[h - 1] + s_ends[h] + s_ends[h + 1];
    if (with < columns / 3) continue;
    for (int by = 8; by <= ASIDE; by += 8) {
      House o = stood(&flat[i], best);
      o.x0 -= (s16)by, o.x1 -= (s16)by, o.y0 += (s16)by, o.y1 += (s16)by;
      if (on_road(&o)) continue;
      o = stood(&flat[i], best), o.slid = (s16)by;
      s_house[s_houses++] = o;
      break;
    }
  }
  free(flat);
  qsort(s_house, s_houses, sizeof *s_house, nearer);
  for (int n = 0; n < s_houses; n++) {
    House *o = &s_house[n];
    const int wide = o->x1 - o->x0, deep = o->y1 - o->y0, h = o->h;
    // the wall on the left of the picture, x0, from y0 on: and the one on the right, y1, from x0 on
    int plain_left, plain_right, there_left, there_right;
    const u8 colour = (u8)o->left; // of its roof, kept there until now
    const u32 before = s_kept;
    u8 *at = wall(o->x0 + o->y0, o->y0 - o->x0 + 2 * LEVEL, 1, deep, h, &plain_left, &there_left);
    if (!at) return false;
    o->left = (u32)(at - s_pixels_up);
    if (!(at = wall(o->x0 + o->y1, o->y1 - o->x0 + 2 * LEVEL, -1, wide, h, &plain_right, &there_right))) return false;
    o->right = (u32)(at - s_pixels_up);
    // The return jump covers the bottom three floors of this block. Its
    // windows repeat every 32 rows. Continue the intact storey downwards.
    if (ram16(COURSE) == 0 && o->x0 == 448 && o->y1 == 112 && h == 144)
      for (int i = 0; i < wide; i++)
        for (int k = 95; k >= 0; k--) at[i * h + k] = at[i * h + k + 32];
    if (there_left < SHOWN && there_right < SHOWN) { // the picture has next to nothing of it: left as it is
      s_kept = before;
      s_house[n--] = s_house[--s_houses];
      qsort(s_house + n + 1, s_houses - n - 1, sizeof *s_house, nearer);
      continue;
    }
    if (there_left < SHOWN) plain_left = 256; // and a wall it has little of is not the one to put on all sides
    if (there_right < SHOWN) plain_right = 256;
    if (!(at = keep((u32)wide * deep))) return false;
    o->roof = (u32)(at - s_pixels_up);
    o->windows_left = plain_left <= plain_right;
    o->shown = o->windows_left ? there_left : there_right;
    for (int y = 0; y < deep; y++)
      for (int x = 0; x < wide; x++) {
        const u8 c = (u8)of_house(o->x0 + x + o->y0 + y, ((o->y0 + y - o->x0 - x) >> 1) + LEVEL - h, o->y0 + y - o->x0 - x);
        at[y * wide + x] = c ? c : colour;
      }
    // What the picture has of this house is used up: all between its outline, and a little around.
    const int near_corner = o->x0 + o->y1, far_corner = o->x1 + o->y0;
    for (int u = o->x0 + o->y0 - 2 * AROUND; u <= o->x1 + o->y1 + 2 * AROUND; u++) {
      if (u < 0 || u >= PIC_W) continue;
      const int wall_near = u < near_corner ? u - 2 * o->x0 : 2 * o->y1 - u; // how near the wall of this column is
      const int from = (u < far_corner ? o->y0 * 2 - u : u - 2 * o->x1) / 2 + LEVEL - h - AROUND, eaves = wall_near / 2 + LEVEL - h, to = wall_near / 2 + LEVEL + FOOTING;
      for (int v = from < 0 ? 0 : from; v <= to && v < PIC_H; v++)
        if (of_house(u, v, v < eaves ? 2 * (v - LEVEL + h) : wall_near)) s_up[v * PIC_W + u] = 0;
    }
    o->x0 -= o->slid, o->x1 -= o->slid, o->y0 += o->slid, o->y1 += o->slid;
  }
  // A house is built many times over: those of one size are one house. Where a raised road
  // runs before one, the picture has the dark under the road for its walls, and they end
  // where the road begins. A dark house with no twin is built as the nearest in height of
  // those of its size that have one; and if there is none, or it would stand on the road,
  // it is none: only the dark under a road.
  static bool twin[HOUSES];
  memset(twin, 0, sizeof twin);
  for (int n = 0; n < s_houses; n++)
    for (int m = n + 1; m < s_houses; m++)
      if (unlike(&s_house[n], &s_house[m]) < TWIN) twin[n] = twin[m] = true;
  long all = 0;
  int twins = 0;
  for (int n = 0; n < s_houses; n++)
    if (twin[n]) all += lit(&s_house[n]), twins++;
  for (int n = 0; n < s_houses && twins; n++) {
    House *o = &s_house[n];
    if (twin[n] || lit(o) * 4 * twins >= all * 3) continue;
    int best = -1;
    for (int m = 0; m < s_houses; m++) {
      const House *t = &s_house[m];
      if (!twin[m] || t->x1 - t->x0 != o->x1 - o->x0 || t->y1 - t->y0 != o->y1 - o->y0) continue;
      if (best < 0 || abs(t->h - o->h) < abs(s_house[best].h - o->h)) best = m;
    }
    if (best >= 0) {
      const House *t = &s_house[best];
      const int more = t->h - o->h; // what is higher stands further from the picture's side
      o->x0 += more, o->x1 += more, o->y0 -= more, o->y1 -= more;
      o->h = t->h, o->left = t->left, o->right = t->right, o->windows_left = t->windows_left, o->shown = t->shown;
    }
    if (best < 0 || on_road(o)) {
      memmove(o, o + 1, (size_t)(s_houses - n - 1) * sizeof *o);
      memmove(twin + n, twin + n + 1, (size_t)(s_houses - n - 1) * sizeof *twin);
      s_houses--, n--;
    }
  }
  return true;
}
// The wall with the windows goes on all four sides of a house: as it is on its own side and
// on the one across, and as often as it fits on the other two, which lie in the shade.
static bool house_walls(void) {
  for (int n = 0; n < s_houses; n++) {
    const House *o = &s_house[n];
    const bool left = o->windows_left;
    const u8 *face = s_pixels_up + (left ? o->left : o->right);
    const int h = o->h, length = left ? o->y1 - o->y0 : o->x1 - o->x0, other = left ? o->x1 - o->x0 : o->y1 - o->y0;
    // A ramp in front of a house can hide entire floors. Look for an intact
    // stretch of the same wall elsewhere, matching the windows below the eaves.
    enum { INTACT = 240 };
    for (int j = 0; o->shown < INTACT && h >= 2 * EAVES && j < s_houses; j++) {
      const House *t = &s_house[j];
      if (t->roofless || t->shown < INTACT || t->windows_left != left || t->h != h || (left ? t->y1 - t->y0 : t->x1 - t->x0) < length) continue;
      const u8 *other_face = s_pixels_up + (left ? t->left : t->right);
      int col = 0;
      while (col < length && !memcmp(face + col * h + h - 2 * EAVES, other_face + col * h + h - 2 * EAVES, EAVES)) col++;
      if (col == length) { face = other_face; break; }
    }
    int times = (other + length / 2) / length;
    if (times < 1) times = 1;
    for (int i = 0; i < length; i++) {
      const u8 *pixels = face + (size_t)i * h;
      if (left ? !built(o->x0, (float)(o->y0 + i), 0, 0, 1, pixels, h, 0, n + 1, 0) || !built(o->x1, (float)(o->y0 + i), 0, 0, 1, pixels, h, 0, n + 1, 0)
               : !built((float)(o->x0 + i), o->y1, 0, 1, 0, pixels, h, 0, n + 1, 0) || !built((float)(o->x0 + i), o->y0, 0, 1, 0, pixels, h, 0, n + 1, 0)) return false;
    }
    for (int i = 0; i < other; i++) {
      const u8 *pixels = face + (size_t)((long long)i * times * length / other % length) * h;
      if (left ? !built((float)(o->x0 + i), o->y0, 0, 1, 0, pixels, h, SIDE_SHADE, n + 1, 0) || !built((float)(o->x0 + i), o->y1, 0, 1, 0, pixels, h, SIDE_SHADE, n + 1, 0)
               : !built(o->x0, (float)(o->y0 + i), 0, 0, 1, pixels, h, SIDE_SHADE, n + 1, 0) || !built(o->x1, (float)(o->y0 + i), 0, 0, 1, pixels, h, SIDE_SHADE, n + 1, 0)) return false;
    }
  }
  return true;
}

// ---- the walls ----------------------------------------------------------------------------------
// The fortress is a road between two walls. The picture has the one on the far side of the
// road whole, with its lanterns; the one on the near side it shows broken down to stumps, so
// that the road can be seen over it. From behind the bike that is a wall on one side of
// the road and rubble on the other. So the near wall is built again, from a piece of the far
// one that repeats: a lantern and the bricks up to the next. And as the picture does, a wall
// is shown whole only from the side of its road: from behind, and where it stands between
// the camera and its rider, it is cut down to its coping.
//
// The factory is a deck with a rail along both sides and a truss below them. The picture
// has the far rail, and on the near side rail and truss in one, in front of the deck. Taken
// as they are, those stand all over the place. So the near rail is the far one again, and
// under every side of the deck hangs a piece of the truss.
enum { PIECE = 64, PIECE_H = 128, COPING = 9, LOW_WALL = 40, ALIKE = 64, SKIPPED = 3, RAIL_GAP = 10 };
typedef struct { u32 at; int h; bool along_x; } Piece; // where its pixels are, a column after the other, each from its foot up and 0 where it has none; how high it is; and the way its edge ran. The picture draws the other way as in a mirror
static Piece s_wall, s_skirt;
static inline bool is_ground(int cx, int cy) { return cx >= 0 && cy >= 0 && cx < GRID && cy < GRID && (s_map[cy * GRID + cx] & 15); }
// Ground of the fortress that lies behind something the picture draws in front of it. Some
// of its tracks have a kind of ground for that, the others have road without a level there.
static inline bool nothing(int cx, int cy) { return !is_ground(cx, cy) && !(cx >= 0 && cy >= 0 && cx < GRID && cy < GRID && s_pit[cy * GRID + cx]); } // and no pit: an edge with its rail
static inline bool covered(int c) { return (s_map[c] & 15) == COVERED || (s_walled && s_map[c] == (NO_LEVEL << 4 | 1)); }
// What a column of the picture has from a row on, up or down: the nearest first, over gaps
// no longer than this. Gives how far it reaches. clear: the colour of nothing is a gap, too.
static int column_from(int u, int row, int step, int gap, bool clear, u8 *out) {
  int reach = 0;
  memset(out, 0, PIECE_H);
  if (u < 0 || u >= PIC_W) return 0;
  for (int skip = 0; skip < SKIPPED && row > 0 && row < PIC_H - 1 && !s_up[row * PIC_W + u]; skip++) row += step;
  for (int k = 0, empty = 0; k < PIECE_H && row + k * step >= 0 && row + k * step < PIC_H; k++) {
    const u8 c = s_up[(row + k * step) * PIC_W + u];
    if (c && !(clear && blank(c))) out[k] = c, reach = k + 1, empty = 0;
    else if (++empty > gap) break;
  }
  return reach;
}
// The rail of the factory is posts with a pipe from one to the next, and under the pipe a
// shadow in the colour of nothing: column_from has the end of the column there. This takes
// such a column on to the pipe, as high as the rail is, and the shadow with it.
static void to_the_pipe(int u, int row, int high, u8 *out) {
  int top = -1;
  if (u < 0 || u >= PIC_W) return;
  for (int skip = 0; skip < SKIPPED && row > 0 && row < PIC_H - 1 && !s_up[row * PIC_W + u]; skip++) row--;
  for (int k = 0; k < high && row - k >= 0; k++) {
    const u8 c = s_up[(row - k) * PIC_W + u];
    if (c && !blank(c)) top = k;
  }
  for (int k = 0; k <= top; k++) out[k] = s_up[(row - k) * PIC_W + u];
}
// A piece: of all that stands on the far edges of the road where they run straight, or of
// all that hangs from the near ones, the PIECE columns that are most like the PIECE before
// them and the PIECE after them; and of those, the ones that reach as far as most columns
// do: not a stretch of wall that lies in ruins. Or, lowest, the ones that reach least far:
// the rail alone, and not the machine that stands behind it somewhere. False: none.
static bool piece(bool hangs, bool lowest, int gap, bool clear, Piece *out) {
  u8 *strip = malloc((size_t)WORLD * PIECE_H);
  int *differs = malloc(WORLD * sizeof *differs), *tall = malloc(WORLD * sizeof *tall);
  long best = -1;
  int best_differs = 0, high = 0, best_way = 0;
  static u8 tile[PIECE][PIECE_H];
  static int as_high[PIECE_H + 1], from_u[PIECE], from_row[PIECE];
  out->h = 0;
  if (!strip || !differs || !tall) { free(strip); free(differs); free(tall); return false; }
  memset(as_high, 0, sizeof as_high);
  for (int pass = 0; pass < 2; pass++) // how far the columns mostly reach, then the piece
    for (int way = 0; way < 2; way++) // the edges that run along y, then those along x
      for (int line = 1; line < GRID - 1; line++)
        for (int c = 1; c < GRID - 1;) {
#define EDGE(c) (hangs ? (way ? is_ground(c, line) && nothing(c, line + 1) : is_ground(line, c) && nothing(line - 1, c)) \
                       : (way ? is_ground(c, line) && nothing(c, line - 1) : is_ground(line, c) && nothing(line + 1, c)))
          if (!EDGE(c)) { c++; continue; }
          const int c0 = c;
          while (c < GRID - 1 && EDGE(c)) c++;
#undef EDGE
          const int n = (c - c0) * PATCH;
          if (n < 3 * PIECE) continue;
          for (int i = 0; i < n; i++) {
            const int along = c0 * PATCH + i;
            const int x = way ? along : (line + !hangs) * PATCH, y = way ? (line + hangs) * PATCH : along; // on the edge
            const int h = s_high[(y - (way && hangs)) * WORLD + x - (!way && !hangs)] / 2;            // the ground beside it
            tall[i] = column_from(x + y, ((y - x) >> 1) + LEVEL - h - !hangs, hangs ? 1 : -1, gap, clear, strip + (size_t)i * PIECE_H);
            if (!pass) as_high[tall[i]]++;
          }
          if (!pass) continue;
          for (int i = 0; i + PIECE < n; i++) {
            const u8 *a = strip + (size_t)i * PIECE_H, *b = a + (size_t)PIECE * PIECE_H;
            differs[i] = 0;
            for (int k = 0; k < PIECE_H; k++) differs[i] += (a[k] ? g.cgram[a[k]] : 0xffff) != (b[k] ? g.cgram[b[k]] : 0xffff);
          }
          for (int a = PIECE; a + 2 * PIECE <= n; a++) {
            long usual = 0;
            int sum = 0, none = 0;
            for (int i = a - PIECE; i < a + PIECE; i++) sum += differs[i];
            for (int i = a; i < a + PIECE; i++) usual += as_high[tall[i]], none += !tall[i] || tall[i] == PIECE_H; // nothing there, or more than a piece holds
            if (sum > ALIKE || none) continue;
            if (lowest) {
              usual = 0;
              for (int i = a; i < a + PIECE; i++) usual = tall[i] > usual ? tall[i] : usual;
              usual = PIECE_H - usual;
            }
            if (usual < best || (usual == best && sum >= best_differs)) continue;
            best = usual, best_differs = sum, high = 0, best_way = way;
            for (int i = 0; i < PIECE; i++) {
              const int at = (c0 * PATCH + a + i) & (PIECE - 1); // the piece begins where the track counts a whole PIECE
              const int along = c0 * PATCH + a + i, x = way ? along : (line + !hangs) * PATCH, y = way ? (line + hangs) * PATCH : along;
              memcpy(tile[at], strip + (size_t)(a + i) * PIECE_H, PIECE_H);
              if (tall[a + i] > high) high = tall[a + i];
              from_u[at] = x + y, from_row[at] = ((y - x) >> 1) + LEVEL - s_high[(y - (way && hangs)) * WORLD + x - (!way && !hangs)] / 2 - !hangs;
            }
          }
        }
  free(strip);
  free(differs);
  free(tall);
  if (!high) return false;
  if (lowest && clear && !hangs)
    for (int i = 0; i < PIECE; i++) to_the_pipe(from_u[i], from_row[i], high, tile[i]);
  u8 *to = keep((u32)PIECE * high);
  if (!to) return false;
  out->at = (u32)(to - s_pixels_up), out->h = high, out->along_x = best_way != 0;
  for (int i = 0; i < PIECE; i++)
    for (int k = 0; k < high; k++) {
      to[i * high + k] = tile[i][hangs ? high - 1 - k : k];
    }
  return true;
}
// The rail of the far side, where the picture has it just as the piece is: there it is
// taken out of what stands and built like the rail of the near side, so that both are one
// rail. By the way the edge runs, its line, and how far along it. What else a run has there
// stays: a machine behind the rail, seen between its posts. Not the floor before the rail,
// which the picture has on the same tiles and which would stand up under it.
enum { MOSTLY = 7, STRETCH = 32, NEARLY = 28, MENDED = 4, LEFT_OVER = 4, FLOOR = 48, UP_SLOPE = 12, OF_RAIL = 4 };
static u8 (*s_far)[GRID + 1][WORLD];
static bool far_rails(const int *first) {
  static u8 column[PIECE_H], alike[WORLD], level[WORLD]; // level: so many rows of a rail that is none of the piece
  static int from[WORLD];
  if (!s_far && !(s_far = malloc(2 * sizeof *s_far))) return false;
  memset(s_far, 0, 2 * sizeof *s_far);
  for (int way = 0; way < 2; way++)
    for (int line = 1; line < GRID - 1; line++)
      for (int c = 1; c < GRID - 1;) {
#define EDGE(c) (way ? is_ground(c, line) && nothing(c, line - 1) : is_ground(line, c) && nothing(line + 1, c))
        if (!EDGE(c)) { c++; continue; }
        const int c0 = c;
        while (c < GRID - 1 && EDGE(c)) c++;
#undef EDGE
        const int a0 = c0 * PATCH, a1 = c * PATCH;
        u8 *taken = s_far[way][line + !way];
        if (a1 - a0 < STRETCH) continue;
#define U(a) ((way ? (a) : (line + 1) * PATCH) + (way ? line * PATCH : (a)))
#define IS(a) (s_pixels_up + s_wall.at + (size_t)(s_wall.along_x == (way != 0) ? (a) & (PIECE - 1) : PIECE - 1 - ((a) & (PIECE - 1))) * s_wall.h)
        for (int a = a0; a < a1; a++) {
          const int x = way ? a : (line + 1) * PATCH, y = way ? line * PATCH : a, u = U(a);
          const u8 *is = IS(a);
          int row = ((y - x) >> 1) + LEVEL - s_high[y * WORLD + x - !way] / 2 - 1;
          alike[a] = 0;
          for (int off = 0; off < 3 && !alike[a]; off++) { // an edge is a stair in the picture, and the rail is a row up or down on some of its steps
            int same = 0, at = row + (off == 2 ? 1 : -off), top = s_wall.h;
            while (top && !is[top - 1]) top--;
            column_from(u, at, -1, RAIL_GAP, true, column);
            to_the_pipe(u, at, top, column);
            for (int skip = 0; skip < SKIPPED && at > 0 && at < PIC_H - 1 && !s_up[at * PIC_W + u]; skip++) at--;
            for (int k = 0; k < s_wall.h; k++) same += (column[k] ? g.cgram[column[k]] : 0xffff) == (is[k] ? g.cgram[is[k]] : 0xffff);
            alike[a] = same * 8 >= s_wall.h * MOSTLY;
            if (alike[a] || !off) from[a] = at;
          }
          // Up a slope the edge is level in the picture, and the picture has a rail of its own
          // for that, a pipe that lies level: nothing of the piece. Where no more stands on
          // the edge than a rail is high, that is the rail still, and all of it goes.
          level[a] = 0;
          if (!alike[a] && (s_map[y / PATCH * GRID + (x - !way) / PATCH] & 15) >= SLOPE) {
            const int tall = column_from(u, row, -1, RAIL_GAP, true, column);
            if (tall && tall <= s_wall.h + UP_SLOPE) alike[a] = 1, level[a] = (u8)tall;
          }
          row = from[a];
          // A thing that turns is no rail, unless it is nothing but rail: a few columns of it
          // that the picture has apart from the rest, which stood as a thing of their own,
          // drawn as the game draws them, in a rail that is built.
          for (int j = first[u]; j < first[u + 1]; j++)
            if (s_run[j].turns && s_run[j].rows && row < s_run[j].foot && row >= s_run[j].foot - s_run[j].rows && (level[a] || s_run[j].rows > s_wall.h + OF_RAIL)) alike[a] = 0;
        }
        for (int a = a0; a + STRETCH <= a1; a++) { // where nearly all of a stretch is the piece, all of it is
          int n = 0;
          for (int k = 0; k < STRETCH; k++) n += alike[a + k];
          if (n >= NEARLY) memset(taken + a, 1, STRETCH);
        }
        for (int a = a0; a < a1; a++) { // but for what is not, at its ends or more than a few columns of it
          if (!taken[a] || alike[a]) continue;
          int to = a;
          while (to < a1 && taken[to] && !alike[to]) to++;
          if (a == a0 || !taken[a - 1] || to == a1 || !taken[to] || to - a > MENDED) memset(taken + a, 0, (size_t)(to - a));
          a = to - 1;
        }
        for (int a = a0; a < a1; a++) {
          const u8 *is = IS(a);
          if (!taken[a]) continue;
          for (int j = first[U(a)]; j < first[U(a) + 1]; j++) {
            Run *r = &s_run[j];
            u8 *pixels = s_pixels_up + r->at;
            int left = 0, above = 0;
            const int foot = r->foot - 1 - from[a]; // where the rail begins in the run
            if (foot < 0 || foot >= r->rows || (r->turns && (level[a] || r->rows > s_wall.h + OF_RAIL))) continue;
            if (foot <= FLOOR) memset(pixels, 0, (size_t)foot);
            const int rail = level[a] ? level[a] : s_wall.h;
            for (int k = 0; k < rail && foot + k < r->rows; k++)
              if (level[a] || is[k] || blank(pixels[foot + k])) pixels[foot + k] = 0;
            for (int k = 0; k < r->rows; k++) left += pixels[k] != 0, above += k >= foot + rail && pixels[k] != 0;
            if (left <= LEFT_OVER) r->rows = 0;
            else if (above > LEFT_OVER && r->stands == ON_GROUND) r->stands = OVER_THE_RAIL; // something behind the rail, drawn in one with it
          }
        }
#undef U
#undef IS
      }
  return true;
}
// The far wall of the fortress, where the picture has something in front of it and one with
// it: an arch over the road, a post. A column of that reaches down over the road, and took
// the wall behind it along; and beside those the arch goes on up the wall as if painted on
// it. So does the top of an arch that begins at the wall: there the wall is higher than a
// wall is, beside ground that the map says lies behind something. And where another road
// runs behind the wall, the picture has it cut down to a jagged stump, like the near wall,
// so that the other road can be seen: there it is lower than a wall. And along a road that
// climbs, the picture has the top of the wall in steps, each of them level in the picture
// and so not level at all. And where the stump of a near wall is in front of the wall, the
// picture has nothing of it. From such columns on to both sides, as far as the wall is not
// what the piece is, it is built from the piece like the near wall, and what the picture
// has there goes.
enum { ALL_BUT = 15, PLAIN_AGAIN = 8, MEND_MOST = 192, AT_FOOT = 3, HIGHER = 3, LOWER = 6 };
// A machine that the far rail hides in part: its columns that are seen over the rail were
// put at the edge of the deck, the others where their own foot is, far out. So it stood in
// two places, a slice of it on the rail. Those columns go where the rest of it is: from a
// column beside them that has the same rows of the picture, one after the other. Where the
// rail is the picture's own still, it stays, and what is above it goes.
enum { JOINED = 4 };
static bool rejoin(const int *first) {
  for (int pass = 0; pass < 2; pass++)
    for (int u = pass ? PIC_W - 2 : 1; pass ? u >= 0 : u < PIC_W; u += pass ? -1 : 1) {
      const int beside = pass ? u + 1 : u - 1;
      for (int i = first[u]; i < first[u + 1]; i++) {
        Run *r = &s_run[i];
        const bool with_rail = r->stands == ON_GROUND && r->rows > s_wall.h + JOINED;
        if (r->turns || !r->rows || (r->stands != OVER_THE_RAIL && !with_rail)) continue;
        int lowest = with_rail ? s_wall.h : 0; // of what is left of it
        while (lowest < r->rows && !s_pixels_up[r->at + lowest]) lowest++;
        for (int j = first[beside]; j < first[beside + 1]; j++) {
          const Run *o = &s_run[j];
          if (o->turns || !o->rows || o->stands != OWN_FOOT) continue;
          const int from = r->foot - lowest < o->foot ? r->foot - lowest : o->foot, to = r->foot - r->rows > o->foot - o->rows ? r->foot - r->rows : o->foot - o->rows;
          if (from - to < JOINED) continue;
          if (with_rail) {
            if (!again(i, r->x, r->y, r->dx, r->dy, (int)r->h + s_wall.h)) return false;
            r = &s_run[i], o = &s_run[j];
            r->at += (u32)s_wall.h, r->foot -= (s16)s_wall.h, r->rows -= (s16)s_wall.h;
          }
          r->x = o->x + (u - beside) * 0.5f, r->y = o->y + (u - beside) * 0.5f, r->h = o->h + (float)(o->foot - r->foot);
          r->dx = o->dx, r->dy = o->dy, r->stands = OWN_FOOT;
          break;
        }
      }
    }
  // One that the rail hides all along has no such column. It is a thing of its own out
  // there, like the machines the picture shows whole: on the lowest that is seen of it,
  // and turned to the camera. As a curtain on the rail it was a slab, seen from its edge.
#define BEHIND_RAIL(i) (!s_run[i].turns && s_run[i].rows && s_run[i].stands == OVER_THE_RAIL)
  for (int u = 1; u < PIC_W; u++) {
    int to = u, lowest = -1;
    for (; to < PIC_W; to++) {
      bool any = false;
      for (int i = first[to]; i < first[to + 1]; i++) {
        const Run *r = &s_run[i];
        if (!BEHIND_RAIL(i)) continue;
        int k = 0;
        while (k < r->rows && !s_pixels_up[r->at + k]) k++;
        if (r->foot - k > lowest) lowest = r->foot - k;
        any = true;
      }
      if (!any) break;
    }
    if (to == u) continue;
    const float middle = (u + to) * 0.5f;
    float x, y, h;
    stand(middle, (float)lowest, &x, &y, &h);
    for (int c = u; c < to && to - u <= HUT; c++)
      for (int i = first[c]; i < first[c + 1]; i++) {
        Run *r = &s_run[i];
        if (!BEHIND_RAIL(i)) continue;
        r->x = x, r->y = y, r->h = h + (float)(lowest - r->foot), r->dx = (float)c - middle, r->dy = 0;
        r->turns = true, r->way = r->stem = 0, r->stands = OWN_FOOT;
      }
    u = to;
  }
#undef BEHIND_RAIL
  return true;
}

// The towers of the factory. Out in the nothing around the track the picture has one machine
// some hundreds of times: eight tiles wide, a head of six rows with two spires on it, then
// its storeys of two rows each, then a foot of three. The game has it in whichever layer is
// free, most of it in both, and a rail or a sign in front of one takes the place of its
// tiles. Taken column by column like all else, such a tower stood in slices, each where the
// thing in front of it let its foot be. So the towers are taken out of the picture first,
// each whole, by the tiles a tower is made of: what a sign hides of one half is the other
// half, mirrored. One stands where its foot is, down on the nothing, and faces the camera.
enum { TOWER_W = 8, HEAD = 6, STOREY = 2, TOWER_FOOT = 3, TOWER_MOST = 40, TOWERS = 1024, SPIRE = 0x56, OWN_TILE = 0x1de, ROW_MOSTLY = 4 };
static const u16 k_tower[HEAD + STOREY + TOWER_FOOT][TOWER_W / 2] = { // the left half; the right is its mirror
  {0x1e5, 0x1e6, 0x1e7, 0x1e8}, {0x1e9, 0x1ea, 0x1eb, 0x1e7}, {0x1ec, 0x1ed, 0x1e6, 0x1ee}, {0x1ef, 0x1f0, 0x1f1, 0x1f2}, {0x1f3, 0x1f4, 0x1f5, 0x001}, {0x03a, 0x003, 0x1f5, 0x1f6},
  {0x1e1, 0x1e2, 0x1e3, 0x1e4}, {0x1de, 0x004, 0x1df, 0x1e0},
  {0x1f7, 0x1f8, 0x1f9, 0x1fa}, {0x1fb, 0x005, 0x1fc, 0x1fd}, {0x1fe, 0x005, 0x005, 0x1ff}};
typedef struct { s16 u, foot, rows; u32 at; } Tower; // its left column, the row below it, how many rows of pixels, and those: column by column, from the lowest up
static Tower s_tower[TOWERS];
static int s_towers;
static inline u16 tile_at(int bg, int tx, int ty) {
  u16 e;
  if (!wide_scenery(bg, tx * 8, ty * 8, &e)) e = wide_tile(bg, tx * 8, ty * 8);
  return e;
}
static int of_tower(int bg, int tx, int ty, int kind) { // how many tiles of a row are those of such a row of a tower
  int n = 0;
  for (int c = 0; c < TOWER_W; c++) n += (tile_at(bg, tx + c, ty) & 0x3ff) == k_tower[kind][c < TOWER_W / 2 ? c : TOWER_W - 1 - c];
  return n;
}
static bool towers(void) {
  static u32 count[256];
  static u8 kind[TOWER_MOST];
  int nothing = 0;
  s_towers = 0;
  memset(count, 0, sizeof count);
  for (size_t i = 0; i < (size_t)PIC_W * PIC_H; i++) count[s_ground[i]]++;
  for (int c = 1; c < 256; c++)
    if (count[c] > count[nothing]) nothing = c;
  for (int ty = 1; ty < PIC_H / 8; ty++)
    for (int tx = 0; tx + TOWER_W <= PIC_W / 8 && s_towers < TOWERS; tx++) {
      if ((tile_at(0, tx, ty) & 0x43ff) != k_tower[0][0] || of_tower(0, tx, ty, 0) < TOWER_W) continue;
      const int palette = tile_at(0, tx, ty) >> 10 & 7;
      int rows = 1, last = 0;
      kind[0] = 0;
      for (; ty + rows < PIC_H / 8 && rows < TOWER_MOST - 1; rows++) { // down it: the head, storeys, the foot
        int next = last + 1;
        if (last == HEAD + STOREY - 1 && of_tower(0, tx, ty + rows, next) + of_tower(1, tx, ty + rows, next) < 2) next = HEAD;
        if (next == HEAD + STOREY + TOWER_FOOT || of_tower(0, tx, ty + rows, next) + of_tower(1, tx, ty + rows, next) < 2) break;
        kind[rows] = (u8)(last = next);
      }
      const int high = (rows + 1) * 8, left = tx * 8, bottom = (ty + rows) * 8;
      const int x = left / 2 + TOWER_W * 2 - (bottom - LEVEL), y = left / 2 + TOWER_W * 2 + (bottom - LEVEL);
      if (x >= 0 && y >= 0 && is_ground(x / PATCH, y / PATCH)) continue; // its foot would be under the road: as the picture has it
      u8 *to = keep((u32)(TOWER_W * 8 * high));
      static bool have[TOWER_MOST][TOWER_W];
      if (!to) return false;
      memset(to, 0, (size_t)(TOWER_W * 8 * high));
      for (int j = -1; j < rows; j++) {
        const int near = j < 0 ? 0 : of_tower(0, tx, ty + j, kind[j]), far = j < 0 ? 0 : of_tower(1, tx, ty + j, kind[j]);
        for (int c = 0; c < TOWER_W; c++) {
          const int want = j < 0 ? ((c + 1) & 2 ? SPIRE : -1) : k_tower[kind[j]][c < TOWER_W / 2 ? c : TOWER_W - 1 - c];
          have[j + 1][c] = false;
          for (int bg = 0; bg < 2 && want >= 0; bg++) {
            const u16 e = tile_at(bg, tx + c, ty + j);
            u8 *layer = bg ? s_ground : s_up;
            // a tile that other things are made of too is the tower's where most of the row is
            if ((e & 0x3ff) != want || (j < 0 ? bg || (e >> 10 & 7) != palette : want < OWN_TILE && (bg ? far : near) < ROW_MOSTLY)) continue;
            for (int k = 0; k < 64; k++) {
              u8 *at = layer + ((ty + j) * 8 + (k >> 3)) * PIC_W + (tx + c) * 8 + (k & 7);
              if (!have[j + 1][c]) to[(c * 8 + (k & 7)) * high + high - 1 - ((j + 1) * 8 + (k >> 3))] = *at;
              *at = bg ? (u8)nothing : 0;
            }
            have[j + 1][c] = true;
          }
        }
        for (int c = 0; c < TOWER_W; c++) // what is in neither layer, from the other half
          for (int k = 0; k < 64 && !have[j + 1][c] && have[j + 1][TOWER_W - 1 - c]; k++) {
            const int at = high - 1 - ((j + 1) * 8 + (k >> 3));
            to[(c * 8 + (k & 7)) * high + at] = to[(TOWER_W * 8 - 1 - (c * 8 + (k & 7))) * high + at];
          }
      }
      s_tower[s_towers++] = (Tower){(s16)left, (s16)bottom, (s16)high, (u32)(to - s_pixels_up)};
    }
  return true;
}
static bool stand_towers(void) {
  for (int i = 0; i < s_towers; i++) {
    const Tower *t = &s_tower[i];
    const float middle = t->u + TOWER_W * 4;
    for (int c = 0; c < TOWER_W * 8; c++) {
      const u8 *pixels = s_pixels_up + t->at + (size_t)c * t->rows;
      int low = 0, rows = t->rows;
      while (rows && !pixels[rows - 1]) rows--;
      while (low < rows && !pixels[low]) low++;
      if (low == rows) continue;
      if (s_runs == s_room) {
        int room = s_room ? s_room * 2 : 1 << 16;
        Run *more = realloc(s_run, room * sizeof *more);
        if (!more) return false;
        s_run = more, s_room = room;
      }
      Run *r = &s_run[s_runs++];
      memset(r, 0, sizeof *r);
      r->x = middle * 0.5f - (float)(t->foot - LEVEL), r->y = middle * 0.5f + (float)(t->foot - LEVEL), r->h = (float)low;
      if (s_base) r->h += BASE_FLOOR;
      r->dx = (float)c + 0.5f - TOWER_W * 4, r->at = t->at + (u32)(c * t->rows + low);
      r->column = (u16)(t->u + c), r->foot = (s16)(t->foot - low), r->base = t->foot, r->rows = (s16)(rows - low);
      r->turns = true, r->stands = OWN_FOOT;
    }
  }
  return true;
}

// A sign of the factory hangs over the road, from a pipe that stands on the rail. The game
// draws it as it draws all that runs one way of the track, aslant, and the view cut that
// into columns, each standing where its lowest pixel was: a board in pieces all over the
// road. It is taken out of the picture whole and made straight: a board along its way of
// the track, on its pipe at the rail. From behind, its writing is turned to be read.
enum { SIGN_W = 16, SIGN_H = 18, SIGNS = 64, SIGN_ROWS = 152, SIGN_FOOT = 112, SIGN_BEND = 99, SIGN_UP = 8, FACE_LEFT = 1, FACE_RIGHT = 63, FACE_LOW = 63, FACE_TOP = 92, BOARD = 0x2b0, FLIPPED = 0x4000, PIPE_LEFT = 104, PIPE_RIGHT = 119, PIPE_AGAIN = 8, ON_RAIL = 40 };
static const u8 k_sign[SIGN_H][2] = { // the tiles of each of its rows, from the first to the last: the board to the left, the pipe to the right
  {0, 1}, {0, 3}, {0, 5}, {0, 7}, {0, 8}, {0, 9}, {2, 11}, {4, 11}, {6, 13}, {10, 14}, {12, 14}, {13, 14}, {13, 15}, {13, 15}, {12, 15}, {12, 14}, {13, 14}, {13, 14},
};
typedef struct { s16 x, y, h, rows; bool turned; u32 at; } Sign; // where its pipe stands, and its pixels: column by column, from the lowest up
static Sign s_sign[SIGNS];
static int s_signs;
static inline bool of_sign(u16 e) {
  const int tile = e & 0x3ff;
  return (tile >= 0x27b && tile <= 0x2a3) || (tile >= 0x2b0 && tile <= 0x2ff);
}
static bool signs(void) {
  s_signs = 0;
  for (int ty = 0; ty + SIGN_H < PIC_H / 8; ty++)
    for (int tx = 0; tx + SIGN_W <= PIC_W / 8 && s_signs < SIGNS; tx++) {
      // On the bases the US game suspends a machine where the
      // European game has a board. They share the upright and arm.
      const int left = tile_at(0, tx, ty + 1) & (FLIPPED | 0x3ff);
      const int right = tile_at(0, tx + SIGN_W - 1, ty + 1) & (FLIPPED | 0x3ff);
      const bool machine = s_base && (left == (0x2d2 | FLIPPED) || right == 0x2d2);
      const bool plain = machine ? left == (0x2d2 | FLIPPED) : left == BOARD;
      const bool turned = machine ? right == 0x2d2 : right == (BOARD | FLIPPED);
      if (plain == turned) continue;
      bool whole = true;
      for (int r = machine ? 10 : 0; r < SIGN_H && whole; r++)
        for (int c = k_sign[r][0]; c <= k_sign[r][1] && whole; c++) whole = of_sign(tile_at(0, tx + (turned ? SIGN_W - 1 - c : c), ty + r));
      if (!whole) continue;
      // The pipe ends over the rail of a road, and the higher the road, the higher over it: on
      // a post of the rail that is as much longer. Which road it is, that tells: the one
      // whose edge is under the pipe if the sign is as high as that.
      const int foot = tx * 8 + (turned ? SIGN_W * 8 - SIGN_FOOT : SIGN_FOOT), ground = (ty + SIGN_H) * 8 + SIGN_UP;
      int level = -1, x = 0, y = 0;
      for (int l = 0; l < NO_LEVEL && level < 0; l++) {
        const int nearer = 2 * (ground - LEVEL + l * PATCH);
        x = (foot - nearer) / 2, y = (foot + nearer) / 2;
        const int in_x = turned ? x + PATCH / 2 : x, in_y = turned ? y : y - PATCH / 2, out_x = turned ? x - PATCH / 2 : x, out_y = turned ? y : y + PATCH / 2;
        if (in_x < 0 || in_y < 0 || out_x < 0 || in_x >= WORLD || in_y >= WORLD || out_y >= WORLD) continue;
        const u8 in = s_map[(in_y / PATCH) * GRID + in_x / PATCH], out = s_map[(out_y / PATCH) * GRID + out_x / PATCH];
        if ((in & 15) && in >> 4 == l && !((out & 15) && out >> 4 == l)) level = l;
      }
      if (level < 0) continue;
      const int rise = s_base ? ON_RAIL - SIGN_UP : level * (PATCH / 2), rows = SIGN_ROWS + rise;
      const u32 size = (u32)((SIGN_W * 8 + FACE_RIGHT - FACE_LEFT + 1) * rows);
      u8 *to = keep(size);
      if (!to) return false;
      memset(to, 0, size);
      for (int r = 0; r < SIGN_H; r++)
        for (int c = machine && r < 10 ? 0 : k_sign[r][0] * 8; c < (k_sign[r][1] + 1) * 8; c++) {
          if (machine && !of_sign(tile_at(0, tx + (turned ? SIGN_W - 1 - c / 8 : c / 8), ty + r))) continue;
          for (int k = 0; k < 8; k++) {
            u8 *at = s_up + ((ty + r) * 8 + k) * PIC_W + tx * 8 + (turned ? SIGN_W * 8 - 1 - c : c);
            // the board and its arm run aslant, half a row down with each column; the pipe stands
            const int up = rise + (SIGN_H - r) * 8 + SIGN_UP - 1 - k - (c < SIGN_BEND ? (SIGN_BEND + 1 - c) / 2 : 0);
            if (*at && up >= 0 && up < rows) to[c * rows + up] = *at;
            *at = 0;
          }
        }
      for (int c = PIPE_LEFT; c <= PIPE_RIGHT; c++) // the post is the rail's, and the rail is built: the pipe goes on down to it
        for (int up = rise + SIGN_UP - 1; up >= (s_base ? 20 : ON_RAIL); up--) to[c * rows + up] = to[c * rows + up + PIPE_AGAIN];
      for (int c = FACE_LEFT; c <= FACE_RIGHT; c++) { // the same columns with the writing the other way round
        u8 *other = to + (SIGN_W * 8 + c - FACE_LEFT) * rows;
        memcpy(other, to + c * rows, (size_t)rows);
        if (!machine) memcpy(other + rise + FACE_LOW, to + (FACE_LEFT + FACE_RIGHT - c) * rows + rise + FACE_LOW, FACE_TOP - FACE_LOW + 1);
      }
      s_sign[s_signs++] = (Sign){(s16)x, (s16)y, (s16)(level * PATCH), (s16)rows, turned, (u32)(to - s_pixels_up)};
    }
  return true;
}
static int sign_offset(bool turned, int column) {
  return turned ? SIGN_FOOT - 1 - column : column - SIGN_FOOT;
}

static bool stand_signs(void) {
  for (int i = 0; i < s_signs; i++) {
    const Sign *o = &s_sign[i];
    for (int side = FRONT; side <= BACK; side++)
      for (int c = 0; c < SIGN_W * 8; c++) {
        const bool other = side == BACK && c >= FACE_LEFT && c <= FACE_RIGHT;
        const u8 *pixels = s_pixels_up + o->at + (size_t)(other ? SIGN_W * 8 + c - FACE_LEFT : c) * (size_t)o->rows;
        int low = 0, rows = o->rows;
        while (rows && !pixels[rows - 1]) rows--;
        while (low < rows && !pixels[low]) low++;
        if (low == rows) continue;
        const float along = (float)sign_offset(o->turned, c);
        if (!built(o->turned ? o->x + along : o->x, o->turned ? o->y : o->y + along, (float)(o->h + low), o->turned ? 1 : 0, o->turned ? 0 : 1, pixels + low, rows - low, 0, 0, 0)) return false;
        s_run[s_runs - 1].side = (u8)side;
        if (s_wide_base) s_run[s_runs - 1].column = (u16)c;
      }
  }
  return true;
}

static bool mend(const int *first) {
  static u8 alike[WORLD], seed[WORLD], again[WORLD], column[PIECE_H];
  for (int way = 0; way < 2; way++)
    for (int line = 1; line < GRID - 1; line++)
      for (int c = 1; c < GRID - 1;) {
#define EDGE(c) (way ? is_ground(c, line) && nothing(c, line - 1) : is_ground(line, c) && nothing(line + 1, c))
        if (!EDGE(c)) { c++; continue; }
        const int c0 = c;
        while (c < GRID - 1 && EDGE(c)) c++;
#undef EDGE
        const int a0 = c0 * PATCH, a1 = c * PATCH;
        bool any = false;
        if (c - c0 < 2) continue; // a step of an edge that runs aslant: the picture has one straight wall there
#define AT(a) (s_pixels_up + s_wall.at + (size_t)(s_wall.along_x == (way != 0) ? (a) & (PIECE - 1) : PIECE - 1 - ((a) & (PIECE - 1))) * s_wall.h)
#define X(a) (way ? (a) : (line + 1) * PATCH)
#define Y(a) (way ? line * PATCH : (a))
#define ROW(a) (((Y(a) - X(a)) >> 1) + LEVEL - s_high[Y(a) * WORLD + X(a) - !way] / 2) // where the wall meets the road
        for (int a = a0; a < a1; a++) {
          const int u = X(a) + Y(a), row = ROW(a);
          const u8 *is = AT(a);
          int same = 0, top = 0;
          column_from(u, row - 1, -1, 0, false, column);
          for (int k = 0; k < s_wall.h; k++) {
            const bool one = (column[k] ? g.cgram[column[k]] : 0xffff) == (is[k] ? g.cgram[is[k]] : 0xffff);
            same += one, top += one && k >= s_wall.h - COPING;
          }
          bool stands = false, over = false; // a wall the picture has, but no run of it at its foot, is no wall here either
          const int kind = s_map[(way ? line * GRID + a / PATCH : a / PATCH * GRID + line)] & 15;
          seed[a] = again[a] = 0;
          for (int j = first[u]; j < first[u + 1]; j++) {
            if (s_run[j].turns || !s_run[j].rows || abs(s_run[j].base - row) > AT_FOOT) continue;
            stands = true;
            // The wall ends where its coping is. What the picture has on top of that is the stump of
            // the near wall of another road, behind this one.
            if (top >= COPING - 1 && s_run[j].rows > s_wall.h + s_run[j].foot - row) s_run[j].rows = (s16)(s_wall.h + s_run[j].foot - row);
            if (s_run[j].foot - s_run[j].base > LIFTED || s_run[j].rows + LOWER <= s_wall.h) seed[a] = 1, any = true;
            if (s_run[j].rows >= s_wall.h + HIGHER && covered(way ? line * GRID + a / PATCH : a / PATCH * GRID + line)) over = true;
          }
          alike[a] = stands && same * 16 >= s_wall.h * ALL_BUT;
          if ((over || kind >= SLOPE || !stands) && !alike[a]) seed[a] = 1, any = true;
        }
        for (int a = a0; any && a < a1; a++) {
          if (!seed[a]) continue;
          for (int on = -1; on <= 1; on += 2) {
            int last = a;
            for (int at = a, plain = 0, n = 0; at >= a0 && at < a1 && plain < PLAIN_AGAIN && n < MEND_MOST; at += on, n++)
              if (alike[at] && !seed[at]) plain++;
              else plain = 0, last = at;
            for (int at = a; at != last + on; at += on) again[at] = 1;
          }
        }
        for (int a = a0; any && a < a1; a++) {
          if (!again[a]) continue;
          int end = a, before = -1, after = -1; // the picture's own columns on either side of the stretch
          while (end < a1 && again[end]) end++;
          for (int side = 0; side < 2; side++) {
            const int beside = side ? end : a - 1;
            if (beside < a0 || beside >= a1) continue;
            for (int j = first[X(beside) + Y(beside)]; j < first[X(beside) + Y(beside) + 1]; j++)
              if (!s_run[j].turns && s_run[j].rows && abs(s_run[j].base - ROW(beside)) <= AT_FOOT) *(side ? &after : &before) = j;
          }
          // It stands where they do, a hair off the edge, and joins them: the one before runs up
          // to its first column, and its last column up to the one after.
          const int by = before >= 0 ? before : after, at = before >= 0 ? a - 1 : end;
          const float ox = by < 0 ? 0 : s_run[by].x - X(at), oy = by < 0 ? 0 : s_run[by].y - Y(at);
          if (before >= 0) s_run[before].dx = X(a) + ox - s_run[before].x, s_run[before].dy = Y(a) + oy - s_run[before].y;
          for (; a < end; a++) {
            const int u = X(a) + Y(a), row = ROW(a);
            const float x = X(a) + ox, y = Y(a) + oy;
            const bool last = a == end - 1 && after >= 0;
            for (int j = first[u]; j < first[u + 1]; j++)
              if (!s_run[j].turns && abs(s_run[j].base - row) <= AT_FOOT) s_run[j].rows = 0;
            if (!built(x, y, s_high[Y(a) * WORLD + X(a) - !way] * 0.5f, last ? s_run[after].x - x : way ? 1.0f : 0.0f, last ? s_run[after].y - y : way ? 0.0f : 1.0f, AT(a), s_wall.h, 0, 0, COPING)) return false;
          }
        }
#undef AT
#undef X
#undef Y
#undef ROW
      }
  return true;
}
// What the picture does not have: along the edge of the ground, from the middle of each
// patch's side to the middle of the next, so that an edge that the map has as a stair is
// straight. With the ground to the left of the way it runs. The wall or the rail where the
// edge does not look the picture's way, and under every edge the truss.
//
// Before that, trim: the picture of the factory is tidied along the same edges. A rail that
// runs straight away from the picture's side is drawn as one pixel above the other, which
// would stand up as a mast; it goes, and is built. And what goes on above a rail of the far
// side is a machine that stands behind it: it is cut loose from the rail.
enum { BAND = 14, BEHIND_RAIL = 40, CUT = 3, BAND_OUT = 44 }; // out: the rail of an edge that runs straight up the picture is seen from above, as wide as its posts stick out
enum { SEWER_MARGIN = 7 }; // room beside the centre of a bike riding the last patch
// Each fan replaces one bay of pipe. The casing extends out from
// the edge. On Venus the crosswind changes sides twice on the way up.
typedef struct { int x, y, z, out; } Fan;
static const Fan k_mercury_fans[] = {
  {1664,1024,96,1}, {1664,1088,96,1}, {1920,1536,96,1}, {1920,1600,96,1}, {1920,1664,96,1}, {0}
};
static const Fan k_venus_fans[] = {
  {1728,1024,128,1}, {1344,1472,128,-1},
  {VENUS_LEFT,1280,VENUS_LOW,-1}, {VENUS_LEFT,1344,VENUS_LOW,-1},
  {VENUS_RIGHT,1088,VENUS_LOW,1}, {VENUS_RIGHT,1152,VENUS_LOW,1},
  {VENUS_LEFT,896,VENUS_LOW,-1}, {VENUS_LEFT,960,VENUS_LOW,-1}, {0}
};
static const Fan k_saturn_fans[] = {
  {1664,1024,128,1}, {1664,1152,128,1}, {1664,1280,128,1}, {0}
};
static const Fan k_mars_fans[] = {
  {1920,1088,160,1}, {1920,1216,160,1}, {1920,1344,160,1}, {0}
};
static const Fan *s_fans;
static bool fan_bay(int x, int y) {
  for (const Fan *f = s_fans; f->out; f++)
    if (f->x == x && f->y == (y & -PIECE)) return true;
  return false;
}

// The two breaks in Saturn's high road have ramps facing each other.
// The pipes stop at the flat deck, leaving both lips open to the jump.
static bool saturn_ramp(int x, int y) {
  return ((x >= 704 && x < 768) || (x >= 1152 && x < 1216)) &&
         ((y >= 384 && y < 512) || (y >= 768 && y < 896));
}

// The pipe threads through a pair of steel brackets per bay.
// Split each edge into half patches so the brackets and the gaps for
// the fans start and stop at their own boundaries, including on grades.
typedef struct { float x, y, h, dx, dy, half, slope, start, end; int post; } Pipe;
static Pipe s_pipe[2 * 1454]; // up to two lengths per exposed patch edge on Mars
static int s_pipes;

static bool pipe_edge(int mx, int my, int ex, int ey, int ox, int oy) {
  const bool corner = ex && ey;
  const float length = hypotf((float)ex, (float)ey), dx = ex / length, dy = ey / length;
  const int count = corner ? 1 : 2;
  for (int i = 0; i < count; i++) {
    const int x = mx + ex * (2 * i + 1) / (2 * count), y = my + ey * (2 * i + 1) / (2 * count);
    if (!ex && s_fans && fan_bay(x, y)) continue;
    const int along = ex ? x : y;
    const int post = !corner && (along & 31) == 20 ? along & 63 : 0;
    const float h = corner ? high(mx - 2 * ox, my - 2 * oy) : high(x - 2 * ox, y - 2 * oy);
    const float slope = corner || post ? 0 : high(x - 2 * ox + dx, y - 2 * oy + dy) - h;
    // The red edge strip is flush with the road. Move the pipe out
    // from it so that only the inner lip of each socket sits on it.
    const int offset = s_wide_base ? 7 : 4;
    for (int j = -4; j < 4; j++)
      for (int k = 0; k < 3; k++) {
        const int px = (int)floorf(x + dx * (j + 0.5f) - dy * (k + 0.5f));
        const int py = (int)floorf(y + dy * (j + 0.5f) + dx * (k + 0.5f));
        if (high(px, py) >= 0) s_column[py * WORLD + px] = k == 1 ? 41 : 40;
      }
    // At a bend both pieces end on the same mitre plane. Its slope
    // is tan(22.5 degrees), with the opposite sign on an inside bend.
    const float mitre = 0.41421356f;
    const int turn = ox * ex + oy * ey < 0 ? 1 : -1;
    float start = turn * mitre, end = start;
    if (!corner) {
      // Only the end at a patch midpoint can meet a diagonal.
      const int beyond = i ? 2 : -1;
      const int cx = (mx - 2 * ox) / PATCH - beyond * oy, cy = (my - 2 * oy) / PATCH + beyond * ox;
      const float cut = !is_ground(cx, cy) ? mitre : is_ground(cx + ox, cy + oy) ? -mitre : 0;
      start = i ? 0 : cut;
      end = i ? cut : 0;
    }
    const float shift = corner ? offset * 0.707107f : offset;
    const float half = corner ? length / 2 + turn * shift : length / 4;
    if (s_pipes >= (int)(sizeof s_pipe / sizeof *s_pipe)) return false;
    s_pipe[s_pipes++] = (Pipe){x + dy * shift, y - dx * shift, h, dx, dy, half, slope, start, end, post};
  }
  return true;
}

static bool walls(int low, bool trim) {
  static const s8 k_out[4][2] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};
  for (int cy = 0; cy < GRID; cy++)
    for (int cx = 0; cx < GRID; cx++) {
      if (!is_ground(cx, cy)) continue;
      for (int side = 0; side < 4; side++) {
        const int ox = k_out[side][0], oy = k_out[side][1], dx = -oy, dy = ox; // out of the ground, and along its edge
        if (is_ground(cx + ox, cy + oy)) continue;
        const int mx = cx * PATCH + PATCH / 2 + ox * PATCH / 2, my = cy * PATCH + PATCH / 2 + oy * PATCH / 2;
        int nx, ny, ex, ey; // the next side: what it looks at, and where its middle is from this one
        if (!is_ground(cx + dx, cy + dy)) nx = -dx, ny = -dy, ex = (dx - ox) * PATCH / 2, ey = (dy - oy) * PATCH / 2;
        else if (!is_ground(cx + dx + ox, cy + dy + oy)) nx = -ox, ny = -oy, ex = dx * PATCH, ey = dy * PATCH;
        else nx = dx, ny = dy, ex = (dx + ox) * PATCH / 2, ey = (dy + oy) * PATCH / 2;
        if (s_base && !s_mercury) {
          if (s_saturn && saturn_ramp(cx * PATCH, cy * PATCH)) continue;
          // The two west-facing launch ramps have flush red edges.
          if (s_mars && (s_map[cy * GRID + cx] & 15) == 10 && cx * PATCH >= 1024) continue;
          if (nothing(cx + ox, cy + oy) && !pipe_edge(mx, my, ex, ey, ox, oy)) return false;
          continue;
        }
        const bool shown = -(nx - ox) + (ny - oy) > 0; // it looks the picture's way: the picture has what stands on it
        // Offset both ends along their own normal. Adjacent walls still
        // meet at exactly the same point, including on diagonal corners.
        const int margin = s_sewer ? SEWER_MARGIN : 0;
        ex -= (nx + ox) * margin;
        ey -= (ny + oy) * margin;
        const int steps = abs(ex) > abs(ey) ? abs(ex) : abs(ey);
        for (int i = 0; i < steps; i++) {
          const float x = mx + ox * margin + (float)ex * i / steps, y = my + oy * margin + (float)ey * i / steps;
          int gx = (int)(x - ox * 2.0f), gy = (int)(y - oy * 2.0f);
          gx = gx < 0 ? 0 : gx >= WORLD ? WORLD - 1 : gx, gy = gy < 0 ? 0 : gy >= WORLD ? WORLD - 1 : gy;
          const int at = (int)(ex ? x : y) & (PIECE - 1), wall_at = s_wall.along_x == !ey ? at : PIECE - 1 - at, skirt_at = s_skirt.along_x == !ey ? at : PIECE - 1 - at;
          const float h = s_high[gy * WORLD + gx] * 0.5f;
          if (trim) {
            const int u = (int)(x + y), v = (int)((y - x) * 0.5f) + LEVEL - (int)h; // the edge in the picture
            if (u < BAND_OUT || u >= PIC_W - BAND_OUT || v < WALL || v >= PIC_H - CUT) continue;
            if (!shown && ex * ey < 0) {
              const int out = ox - nx + oy - ny, from = u - (out < 0 ? BAND_OUT : BAND), to = u + (out > 0 ? BAND_OUT : BAND);
              for (int r = v - s_wall.h - CUT; r < v + CUT; r++) memset(s_up + r * PIC_W + from, 0, (size_t)(to - from + 1));
            } else if (shown)
              for (int c = u; c <= u + (ex && ey); c++) {
                int reach = 0;
                while (reach < WALL && s_up[(v - 1 - reach) * PIC_W + c]) reach++;
                for (int k = 0; reach >= s_wall.h + BEHIND_RAIL && k < CUT; k++) s_up[(v - 1 - s_wall.h - k) * PIC_W + c] = 0;
              }
            continue;
          }
          if (s_mercury && !ex && fan_bay((int)x, (int)y)) continue;
          const bool rail = !s_walled && !s_base && (!ex || !ey), taken = rail && shown && s_far[!ey][(int)(ey ? x : y) / PATCH][(int)(ey ? y : x)];
          if ((s_sewer || s_base || !shown || taken) && s_wall.h && nothing(cx + ox, cy + oy)) { // no rail at a pit
            if (!built(x, y, h, (float)ex / steps, (float)ey / steps, s_pixels_up + s_wall.at + (size_t)wall_at * s_wall.h, s_wall.h, s_sewer && ey ? 26 : 0, 0, low)) return false;
            if (rail) s_run[s_runs - 1].way = ey ? 2 : 1;
          }
          if (s_skirt.h && !built(x, y, h - s_skirt.h, (float)ex / steps, (float)ey / steps, s_pixels_up + s_skirt.at + (size_t)skirt_at * s_skirt.h, s_skirt.h, 0, 0, 0)) return false;
        }
      }
    }
  return true;
}

// The fortress has ground that lies behind what the picture draws in front of it: the stump
// of the near wall, which is cut away so that the road can be seen, and an arch over the
// road. The map says which (riders there go behind that drawing), and the picture has no road
// there, or half of one under a jagged stump. From behind it would all lie flat on the road.
// Such ground gets the road next to it instead: from the nearest road that is not behind
// anything, as in a mirror at the line between them, and to and fro as far as that road goes.
enum { MIRROR_MOST = 12, AT_END = 4 };
static void uncover(void) {
  static const s8 k_way[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
  static u8 way[GRID * GRID], far[GRID * GRID], wide[GRID * GRID]; // which way the road is, how many patches away, and how many of them it is wide there
  const u8 *map = s_map;
  bool any = false;
#define HIGH(c) s_high[((c) / GRID * PATCH + PATCH / 2) * WORLD + (c) % GRID * PATCH + PATCH / 2]
  for (int c = 0; c < GRID * GRID; c++) {
    way[c] = 4, far[c] = 255;
    if (!covered(c)) continue;
    for (int w = 0; w < 4; w++) {
      int x = c % GRID, y = c / GRID, n = 0, room = 0;
      for (;;) {
        x += k_way[w][0], y += k_way[w][1], n++;
        if (x < 0 || y < 0 || x >= GRID || y >= GRID || n >= far[c]) { n = 0; break; }
        const int to = y * GRID + x;
        if (covered(to) && HIGH(to) == HIGH(c)) continue;
        if ((map[to] & 15) != 1 || covered(to) || HIGH(to) != HIGH(c)) n = 0; // no road there, or higher or lower
        break;
      }
      if (!n) continue;
      for (; room < MIRROR_MOST && x >= 0 && y >= 0 && x < GRID && y < GRID && (map[y * GRID + x] & 15) == 1 && !covered(y * GRID + x) && HIGH(y * GRID + x) == HIGH(c); room++) x += k_way[w][0], y += k_way[w][1];
      way[c] = (u8)w, far[c] = (u8)n, wide[c] = (u8)room, any = true;
    }
  }
  if (!any) return;
  for (int v = 0; v < PIC_H; v++)
    for (int u = 0; u < PIC_W; u++) {
      const int seen = s_seen[v * PIC_W + u];
      if (!seen) continue;
      const float h = (seen - 1) * 2.0f, d = (float)(v - LEVEL) + h;
      float x = u * 0.5f - d, y = u * 0.5f + d;
      if (x < 0 || y < 0 || x >= WORLD || y >= WORLD) continue;
      const int c = ((int)y / PATCH) * GRID + (int)x / PATCH, w = way[c];
      if (w == 4 || HIGH(c) != (int)(2 * h)) continue;
      const float line = (float)(((w < 2 ? c % GRID : c / GRID) + (k_way[w][0] + k_way[w][1] > 0 ? far[c] : 1 - far[c])) * PATCH); // where the road begins
      const float reach = (float)(wide[c] * PATCH - AT_END), off = fmodf(fabsf((w < 2 ? x : y) - line), 2 * reach); // the last of it has the foot of a wall on it
      const float in = (off < reach ? off : 2 * reach - off) + 0.25f, to = line + (k_way[w][0] + k_way[w][1] > 0 ? in : -in);
      if (w < 2) x = to;
      else y = to;
      const int tu = (int)(x + y), tv = (int)((y - x) * 0.5f + LEVEL - h);
      if (tu < 0 || tv < 0 || tu >= PIC_W || tv >= PIC_H || s_seen[tv * PIC_W + tu] != seen) { s_ground[v * PIC_W + u] = s_plain[1]; continue; }
      s_ground[v * PIC_W + u] = s_ground[tv * PIC_W + tu];
    }
#undef HIGH
}

// The cliffs that the picture shows whole: the longest and highest first. A side of the
// ground that the picture does not show and that has no other side of its own, the outside
// of a banked curve, is given the look of the first of them that has the same ground on top.
// Where its first point is, just inside its crest; which way it runs and how far; how high
// its crest is and what lies below it; and the colours on top of it.
typedef struct { float x, y, crest, below; int length, score; bool along_x, top[256]; } Face;
enum { CLIFF = 20, CLIFF_MOST = 80, FOOT_ROWS = 6, TOP_ROWS = 6, FACES = 24 };
static Face s_face[FACES];
static int s_faces;
static void faces(void) {
  const u8 *map = s_map;
  s_faces = 0;
  for (int way = 0; way < 2; way++) // those that look to -x, which run along y; and those that look to +y
    for (int a = 1; a < GRID - 1; a++) { // each line between two rows of patches
      float crest = 0, below = 0;
      for (int b = 1, from = 0; b < GRID; b++) {
        const int cx = way ? b : a, cy = way ? a - 1 : b;
        const float x = way ? b * PATCH + PATCH / 2 : a * PATCH + 0.5f, y = way ? a * PATCH - 0.5f : b * PATCH + PATCH / 2;
        const float in = high(x, y), out = way ? high(x, y + 1) : high(x - 1, y);
        const int u = (int)(x + y), v = (int)((y - x) * 0.5f + LEVEL - (in + out) * 0.5f);
        const bool cliff = b < GRID - 1 && (map[cy * GRID + cx] & 15) && in - out >= CLIFF && v >= 0 && v < PIC_H && s_seen[v * PIC_W + u] == 1 + (int)in / 2;
        if (cliff && from && in == crest && out == below) continue;
        if (from) {
          const int deep = (int)(crest - below), score = (b - from) * (deep < CLIFF_MOST ? deep : CLIFF_MOST);
          int at = s_faces < FACES ? s_faces++ : FACES - 1;
          if (at == s_faces - 1 || score > s_face[at].score) {
            for (; at > 0 && s_face[at - 1].score < score; at--) s_face[at] = s_face[at - 1];
            Face *f = &s_face[at];
            memset(f, 0, sizeof *f);
            f->x = way ? from * PATCH : a * PATCH + 0.5f, f->y = way ? a * PATCH - 0.5f : from * PATCH;
            f->crest = crest, f->below = below, f->length = (b - from) * PATCH, f->along_x = way, f->score = score;
          }
        }
        from = cliff ? b : 0, crest = in, below = out;
      }
    }
  for (int n = 0; n < s_faces; n++) {
    Face *f = &s_face[n];
    for (int t = 0; t < f->length; t++)
      for (int k = 1; k <= TOP_ROWS; k++) { // its top, from the crest inwards
        const float x = f->along_x ? f->x + t : f->x + k, y = f->along_x ? f->y - k : f->y + t;
        const int c = ground(x + y, (y - x) * 0.5f + LEVEL - f->crest);
        if (c > 0) f->top[c] = true;
      }
  }
}

static int by_plot(const void *a, const void *b) {
  const Run *p = a, *q = b;
  return p->plot != q->plot ? p->plot - q->plot : p->column != q->column ? p->column - q->column : q->foot - p->foot;
}

enum { AT_EDGE = 8, FAR_OUT = 3 };
// The pits of a factory. All ground of that kind that lies together is one, if the picture
// has nothing where it would show it: of its points that have no other ground there and
// nothing stands in front of, most by far in the colour of nothing.
static void pits(void) {
  enum { EVERY = 2, SEEN = 64 };
  static u32 count[256];
  static u16 stack[GRID * GRID], part[GRID * GRID];
  int none = 0;
  memset(count, 0, sizeof count);
  for (size_t i = 0; i < (size_t)PIC_W * PIC_H; i += 7)
    if (!s_up[i]) count[s_ground[i]]++;
  for (int c = 1; c < 256; c++)
    if (count[c] > count[none]) none = c;
  for (int from = 0; from < GRID * GRID; from++) {
    if ((s_map[from] & 15) != PIT || s_pit[from]) continue;
    int parts = 0, top = 0, seen = 0, empty = 0;
    stack[top++] = (u16)from, s_pit[from] = 2;
    while (top) {
      const int c = stack[--top], cx = c % GRID, cy = c / GRID, level = (s_map[c] >> 4) * PATCH;
      part[parts++] = (u16)c;
      for (int k = 0; k < 4; k++) {
        const int x = cx + (k == 0) - (k == 1), y = cy + (k == 2) - (k == 3);
        if (x >= 0 && y >= 0 && x < GRID && y < GRID && (s_map[y * GRID + x] & 15) == PIT && !s_pit[y * GRID + x]) s_pit[y * GRID + x] = 2, stack[top++] = (u16)(y * GRID + x);
      }
      if (s_map[c] >> 4 == NO_LEVEL) continue;
      for (int y = cy * PATCH; y < (cy + 1) * PATCH; y += EVERY)
        for (int x = cx * PATCH; x < (cx + 1) * PATCH; x += EVERY) {
          bool hidden = false;
          for (int other = 0; other < NO_LEVEL * PATCH && !hidden; other += PATCH) { // ground higher or lower that is drawn at the same place
            const int up = other - level, hx = x - up, hy = y + up, m = up && hx >= 0 && hy >= 0 && hx < WORLD && hy < WORLD ? s_map[hy / PATCH * GRID + hx / PATCH] : 0;
            const int its = (m >> 4) * PATCH;
            hidden = (m & 15) && (m & 15) != PIT && m >> 4 != NO_LEVEL && (its == other || ((m & 15) >= SLOPE && abs(its - other) <= PATCH));
          }
          const int at = (((y - x) >> 1) + LEVEL - level) * PIC_W + x + y;
          if (hidden || at < 0 || at >= PIC_W * PIC_H || s_up[at]) continue;
          seen++, empty += g.cgram[s_ground[at]] == g.cgram[none];
        }
    }
    const bool pit = seen >= SEEN && empty * 3 >= seen * 2; // the rest is what hangs from the road beside it
    for (int i = 0; i < parts; i++) {
      s_pit[part[i]] = pit ? 1 : 2;
      if (pit) s_map[part[i]] = 0;
    }
  }
  for (int c = 0; c < GRID * GRID; c++) s_pit[c] = s_pit[c] == 1;
}

// Each run with the one before it and the one after it in the wall, the rail or the thing
// they are columns of: what is drawn large has its steps rounded by what is beside it.
enum { PER_UNIT = 4, TOGETHER = 64 };
static inline u32 joint(const Run *r, bool end) {
  const float x = end && !r->turns ? r->x + r->dx : r->x, y = end && !r->turns ? r->y + r->dy : r->y;
  const u32 side = r->turns ? (u32)lroundf((r->dx + (end ? 1.0f : 0.0f)) * PER_UNIT) : 0;
  return ((u32)lroundf(x * PER_UNIT) * 0x9e3779b1u ^ (u32)lroundf(y * PER_UNIT) * 0x85ebca6bu ^ side * 0xc2b2ae35u) * 0x27d4eb2fu;
}
static bool in_a_row(void) {
  u32 size = 1024;
  while (size < 2 * (u32)s_runs) size *= 2;
  int *head = malloc(size * sizeof *head), *more = malloc(((size_t)s_runs + 1) * sizeof *more);
  if (!head || !more) { free(head); free(more); return false; }
  memset(head, -1, size * sizeof *head);
  for (int i = 0; i < s_runs; i++) {
    const u32 at = joint(&s_run[i], false) & (size - 1);
    s_run[i].last = s_run[i].next = 0, more[i] = head[at], head[at] = i;
  }
  for (int i = 0; i < s_runs; i++) {
    Run *r = &s_run[i];
    for (int j = head[joint(r, true) & (size - 1)]; j >= 0; j = more[j]) {
      Run *n = &s_run[j];
      if (j == i || n->last || n->turns != r->turns || n->built != r->built || n->of != r->of || n->way != r->way || n->shade != r->shade || n->side != r->side || fabsf(n->h - r->h) > TOGETHER) continue;
      if (r->turns ? n->x != r->x || n->y != r->y || fabsf(n->dx - r->dx - 1) > 0.25f
                   : fabsf(n->x - r->x - r->dx) > 0.25f || fabsf(n->y - r->y - r->dy) > 0.25f || n->dx * r->dx + n->dy * r->dy <= 0) continue;
      r->next = j + 1, n->last = i + 1;
      break;
    }
  }
  free(head);
  free(more);
  return true;
}

// Guardrails on the city courses. In the picture the bottom of the
// beam is up in the air. Using it as a foot moves it into the street, and
// a post seen end on can make the whole rail turn towards the camera.
// The tiles give us the endpoints on the ground, even behind a house.
// dx,dy is a unit vector along the beam. The normal (-dy,dx) * road
// points into the street. start and end include the mitres at the bends.
typedef struct { float x, y, dx, dy, length, start, end; int bays, road, base; } Guardrail;
enum { CITY_RAILS = 80, BAY = 16, POST_H = 24, BEAM_H = 8, BEAM_TOP = 20, BIKE_HALF = 8 };
static Guardrail s_guard[CITY_RAILS];
static int s_guards;
static u8 s_beam[2][BEAM_H][BAY], s_amber[BEAM_H][BAY], s_post[POST_H][4];

// A chain-link fence starts at the little notice on the first panel.
// Take the mesh before looking for houses, or a house behind it can take a
// diagonal bite out of it. The holes in the mesh stay transparent.
enum { WIRE_H = 43, WIRE_PANEL = 32, WIRE_LIMIT = 16 };
typedef struct { int x, y, width; bool flipped; u32 at; } WireFence;
static WireFence s_wire[WIRE_LIMIT];
static int s_wires;

static bool wire_tile(int tile) {
  const int t = tile & 0x3fff;
  return (t >= 0x0ce7 && t <= 0x0cf8) || (t >= (s_streets ? 0x0d10 : 0x0d11) && t <= 0x0d1f);
}

static bool wire_fence(int tx, int ty, bool flipped) {
  const int step = flipped ? -1 : 1, u = tx * 8 + (flipped ? 8 : 0), v = ty * 8;
  const int x = u / 2 + LEVEL - v - WIRE_PANEL;
  int width = WIRE_PANEL;
  while (width < (s_streets ? 7 : 3) * WIRE_PANEL) {
    const int next = tx + step * width / 8;
    if ((unsigned)next >= PIC_W / 8 || ty + width / 16 >= PIC_H / 8) break;
    // On the later city courses the start post of a plain fence can stand
    // immediately beside the last panel of a fence carrying a sign.
    const u16 e = tile_at(0, next, ty + width / 16);
    if (!wire_tile(e) || (s_streets && (e & 0x3fff) == 0x0d10)) break;
    width += WIRE_PANEL;
  }
  const int limit = u + step * width;
  if (v < 8 || v + width / 2 + 35 > PIC_H || limit < 0 || limit > PIC_W) return true;
  u8 *pixels = keep((u32)width * WIRE_H);
  if (!pixels) return false;
  s_wire[s_wires++] = (WireFence){x, u - x, width, flipped, (u32)(pixels - s_pixels_up)};
  for (int i = 0; i < width; i++) {
    const int column = u + (flipped ? -1 - i : i), foot = v + i / 2 + 35;
    for (int k = 0; k < WIRE_H; k++) {
      const int row = foot - k - 1;
      u8 *c = s_up + row * PIC_W + column;
      if (wire_tile(tile_at(0, column / 8, row / 8))) *pixels++ = *c, *c = 0;
      else *pixels++ = 0;
    }
  }
  return true;
}

static bool stand_fences(void) {
  for (int n = 0; n < s_wires; n++) {
    const WireFence *f = &s_wire[n];
    const int dx = f->flipped ? -1 : 0, dy = f->flipped ? 0 : 1;
    int x = f->x, y = f->y;
    if (s_corner) { // only these three stretches sit right on the kerb
      if (x == 256) x += BIKE_HALF;
      if (y == 1664) y += BIKE_HALF;
      if (y == 1536) y -= BIKE_HALF;
    } else if (s_twin) {
      if (x == 1792) x -= BIKE_HALF;
      if (y == 128 || y == 1664) y -= BIKE_HALF;
    } else if (s_snake && y == 1280) y -= BIKE_HALF;
    for (int i = 0; i < f->width; i++)
      if (!built(x + i * dx, y + i * dy, 0, dx, dy, s_pixels_up + f->at + i * WIRE_H, WIRE_H, 0, 0, 0)) return false;
  }
  return true;
}

// The broken palings have gaps all the way to the ground. Their tops
// give no reliable bearing. Follow the base of each stretch in course
// coordinates. The boarded-up ruins use the same projection, with a
// signed depth towards the back of the lot instead of a single fence.
typedef struct { int x, y, dx, dy, width, depth; } CityFront;
static const CityFront s_fronts[] = {
  {400,112,1,0,32,0}, {1408,128,1,0,32,0}, {1472,128,1,0,64,0}, {1552,112,1,0,32,0},
  {1808,912,0,1,64,0}, {1824,1120,0,1,224,0},
  {464,1648,1,0,32,0}, {912,1648,1,0,96,0}, {1168,1648,1,0,64,0},
  {272,304,0,1,64,0}, {272,528,0,1,32,0}, {112,624,0,1,96,0}, {112,752,0,1,192,0},
  {112,976,0,1,96,0}, {112,1104,0,1,96,0}, {112,1328,0,1,64,0}, {112,1424,0,1,32,0}, {112,1488,0,1,64,0},
  {1816,968,0,1,144,64}, {1048,664,1,0,80,-64}, {888,952,1,0,80,-64}, {1256,1640,1,0,208,-64},
  {264,568,0,1,80,64}, {600,1240,1,0,80,-64}, {264,1080,0,1,144,64}, {104,1208,0,1,112,-64},
  {264,1400,0,1,80,64}, {376,1656,1,0,80,-64}, {104,1560,0,1,144,-64},
  {2408,1384,1,0,80,-64}, {-840,952,1,0,80,-64}, {344,2200,1,0,80,-64},
};
// Broken Overpass has a stepped fence on the home straight. Its
// short returns run across the verge between the longer sections.
static const CityFront s_overpass_fronts[] = {
  {208,336,0,1,96,0}, {704,64,1,0,96,0}, {1552,688,1,0,32,0},
  {1664,960,0,1,32,0}, {1664,1024,0,1,128,0}, {1552,1424,0,1,96,0},
  {1296,1872,1,0,96,0}, {1392,1872,0,1,32,0}, {1392,1904,1,0,256,0},
  {1680,1872,1,0,96,0}, {336,1712,1,0,32,0}, {688,1712,1,0,64,0},
  {1168,1712,1,0,96,0}, {576,1920,1,0,32,0},
  {48,624,0,1,96,0}, {48,752,0,1,64,0}, {48,880,0,1,32,0}, {48,944,0,1,224,0},
  {64,1344,1,0,32,0}, {96,1344,0,1,128,0}, {96,1472,1,0,32,0}, {128,1472,0,1,256,0},
  {376,1720,1,0,80,-64}, {568,1720,1,0,112,-64}, {888,1720,1,0,80,-64},
  {1080,1720,1,0,80,-64}, {1272,1720,1,0,112,-64}, {472,1944,1,0,80,64},
  {1096,1864,1,0,80,64}, {1224,1864,1,0,80,64},
};
// Corner Corner's boarded-up buildings on the back and home straights.
static const CityFront s_corner_fronts[] = {
  {1928,216,0,1,112,80}, {1928,408,0,1,112,64}, {1784,392,0,1,112,-64},
  {1784,680,0,1,80,-64}, {1928,792,0,1,112,64},
  {888,1528,1,0,48,-64}, {968,1528,1,0,64,-64}, {840,1672,1,0,48,64},
};
// The long boarded fronts face opposite sides of the two home straights.
static const CityFront s_twin_fronts[] = {
  {1016,1144,1,0,144,-80}, {1208,1144,1,0,144,-80}, {1400,1144,1,0,144,-80},
  {1432,1816,1,0,144,64}, {1624,1816,1,0,144,64}
};
// The roofless blocks around Snake City's dirt corner. The tallest
// one backs onto the inside of the turn, beside the short fence.
static const CityFront s_snake_fronts[] = {
  {328,1528,0,1,144,80}, {184,1736,0,1,48,-64}, {184,1576,0,1,80,-64},
  {184,1288,0,1,176,-64}, {312,1272,1,0,80,-64}, {504,1272,1,0,48,-64}
};
// The ruins enclose both brick corners. On the inside of the
// southern bend the two walls meet at right angles.
static const CityFront s_sunset_fronts[] = {
  {1384,120,0,1,112,-64}, {1560,88,1,0,112,-64}, {1688,88,1,0,112,-64},
  {1752,1576,0,1,112,-64}, {1624,1752,1,0,80,-64},
  {1960,1560,0,1,144,64}, {1928,1816,0,1,112,64},
  {1368,1944,1,0,176,64}, {1624,1944,1,0,80,64}
};
enum { FRONTS = sizeof s_fronts / sizeof *s_fronts, OVERPASS_FRONTS = sizeof s_overpass_fronts / sizeof *s_overpass_fronts,
       CORNER_FRONTS = sizeof s_corner_fronts / sizeof *s_corner_fronts, TWIN_FRONTS = sizeof s_twin_fronts / sizeof *s_twin_fronts,
       SNAKE_FRONTS = sizeof s_snake_fronts / sizeof *s_snake_fronts,
       SUNSET_FRONTS = sizeof s_sunset_fronts / sizeof *s_sunset_fronts, RUIN_H = 112, PALING_H = 50 };
static u32 s_front_at[FRONTS > OVERPASS_FRONTS ? FRONTS : OVERPASS_FRONTS];

static bool city_fronts(void) {
  const CityFront *fronts = s_sunset ? s_sunset_fronts : s_snake ? s_snake_fronts : s_twin ? s_twin_fronts :
                            s_corner ? s_corner_fronts : s_overpass ? s_overpass_fronts : s_fronts;
  const int count = s_sunset ? SUNSET_FRONTS : s_snake ? SNAKE_FRONTS : s_twin ? TWIN_FRONTS :
                    s_corner ? CORNER_FRONTS : s_overpass ? OVERPASS_FRONTS : FRONTS;
  for (int n = 0; n < count; n++) {
    const CityFront *f = fronts + n;
    const int h = f->depth ? RUIN_H : PALING_H, palette = f->depth ? 4 : 6;
    u8 *pixels = keep((u32)f->width * h);
    if (!pixels) return false;
    const u32 at = (u32)(pixels - s_pixels_up);
    for (int i = 0; i < f->width; i++) {
      const int x = f->x + i * f->dx, y = f->y + i * f->dy;
      const int foot = LEVEL + ((y - x) >> 1) + (f->depth ? 0 : 1);
      // On Twin Road's inner straight the side of the next ruin
      // overlaps the sky above the last window of this one.
      const int top = s_twin && f->depth < 0 && i >= f->width - 32 ? 64 : h;
      for (int k = 0; k < h; k++) {
        u8 *c = s_up + (foot - k) * PIC_W + x + y;
        if (k < top && *c / 16 == palette) *pixels++ = *c, *c = 0;
        else *pixels++ = 0;
      }
      if (f->depth) { // the brick foundation is solid, the broken skyline stays open
        u8 *column = pixels - h;
        for (int k = 26; k >= 0; k--) if (!column[k]) column[k] = column[k + 1];
      }
    }
    if (!f->depth) {
      s_front_at[n] = at;
      continue;
    }
    // Let the same house code build and clip all four walls as one.
    if (s_houses == HOUSES) return false;
    const int shift = f->depth < 0 ? f->depth : 0;
    const int x0 = f->x + shift * f->dy, y0 = f->y + shift * f->dx;
    const int x1 = x0 + (f->dx ? f->width : abs(f->depth)), y1 = y0 + (f->dy ? f->width : abs(f->depth));
    s_house[s_houses++] = (House){(s16)x0, (s16)y0, (s16)x1, (s16)y1, RUIN_H, 0, f->dy != 0, true,
                                 at, at, 0, 256};
    // Discard the foreshortened stub of the side wall at the near corner.
    const int x = f->x, y = f->y + f->width * f->dy;
    for (int i = 0; i < (x == 1816 || abs(f->depth) == 80 ? 80 : 16); i++) {
      const int u = x + y + (f->dy ? i : -1 - i);
      const int foot = LEVEL + ((y - x - i) >> 1);
      for (int k = 0; k < h; k++) {
        u8 *c = s_up + (foot - k) * PIC_W + u;
        if (*c / 16 == palette) *c = 0;
      }
    }
  }
  return true;
}

static bool stand_palings(void) {
  for (int n = 0; n < (s_overpass ? OVERPASS_FRONTS : FRONTS); n++) {
    const CityFront *f = s_overpass ? &s_overpass_fronts[n] : &s_fronts[n];
    if (f->depth) continue;
    const u8 *face = s_pixels_up + s_front_at[n];
    const int y = f->y == 128 ? 120 : f->y; // set the fence just behind the kerb
    for (int i = 0; i < f->width; i++)
      if (!built(f->x + i * f->dx, y + i * f->dy, 0, f->dx, f->dy, face + i * PALING_H, PALING_H, 0, 0, 0)) return false;
  }
  return true;
}

static int rail_offset(int base) {
  // On the bridge, the posts straddle the raised kerb.
  return base ? -3 : BIKE_HALF;
}

static void guardrail(int x, int y, int dx, int dy, int bays, int road, int base) {
  if (s_guards >= CITY_RAILS) return;
  const float length = sqrtf((float)(dx * dx + dy * dy));
  Guardrail *r = &s_guard[s_guards];
  *r = (Guardrail){(float)x, (float)y, dx / length, dy / length, length, 0, length, bays, road, base};
  // The bike's centre can reach the edge of the road. Set the beam half
  // a bike beyond it, meeting the next beam at the intersection of the
  // two offset lines. Otherwise every bend opens up or doubles back.
  for (int i = 0; i < s_guards; i++) {
    Guardrail *q = &s_guard[i];
    if (q->base != base) continue;
    const float dot = (r->dx * q->dx + r->dy * q->dy) * road * q->road;
    if (dot <= -0.99f) continue;
    for (int a = 0; a < 2; a++)
      for (int b = 0; b < 2; b++) {
        const float at = b ? q->length : 0;
        if (fabsf(x + a * dx - q->x - at * q->dx) > 0.1f || fabsf(y + a * dy - q->y - at * q->dy) > 0.1f) continue;
        const float by = rail_offset(base) * (r->dx * q->dy - r->dy * q->dx) / (1 + dot);
        if (a) r->end = length + by * q->road;
        else r->start = by * q->road;
        if (b) q->end = at - by * road;
        else q->start = -by * road;
      }
  }
  s_guards++;
}

static bool city_rails(void) {
  // Where a bend runs horizontally across the picture it shows the
  // beam and a whole upright without foreshortening.
  const int beam_u = s_sunset || s_overpass ? 2472 : s_snake ? 2088 : s_twin ? 2664 : s_corner ? 1768 : 1896;
  const int beam_v = s_sunset ? 1664 : s_snake ? 1856 : s_twin ? 1456 : s_corner ? 1760 : s_overpass ? 608 : 320;
  for (int y = 0; y < BEAM_H; y++) {
    memcpy(s_beam[0][y], s_up + (beam_v + y) * PIC_W + beam_u, BAY);
    // The light face on Corner Corner is only visible on the inside
    // of the first bend. Follow its one-in-two slope across a full bay.
    if (s_corner) {
      for (int i = 0; i < BAY; i++) s_beam[1][y][i] = standing(1728 + i, 1617 + i / 2 + y);
    } else memcpy(s_beam[1][y], s_up + (beam_v - 128 + y) * PIC_W + beam_u, BAY);
  }
  for (int y = 0; y < POST_H; y++) memcpy(s_post[y], s_up + (beam_v - 4 + y) * PIC_W + beam_u - 5, 4);
  for (int ty = 0; ty < PIC_H / 8; ty++)
    for (int tx = 0; tx < PIC_W / 8; tx++) {
      const int e = tile_at(0, tx, ty), t = e & 0x3fff;
      if ((t == 0x0d12 || (s_streets && t == 0x0d10)) && s_wires < WIRE_LIMIT && !wire_fence(tx, ty, (e & 0x4000) != 0)) return false;
      // The boost arrows at the last bend are paint on the road. They
      // extend a little beyond the speed pads in the collision map.
      if (t == 0x1ead || (t >= 0x1ebd && t <= 0x1ebf)) {
        for (int y = 0; y < 8; y++)
          for (int x = 0; x < 8; x++) {
            const int i = (ty * 8 + y) * PIC_W + tx * 8 + x;
            if (s_up[i]) s_ground[i] = s_up[i], s_up[i] = 0;
          }
        continue;
      }
      if (!((t >= 0x1075 && t <= 0x1078) || (t >= 0x1086 && t <= 0x1088) ||
            (t >= 0x1123 && t <= 0x1136) || (t >= 0x12cc && t <= 0x12cf))) continue;
      const int u = tx * 8, v = ty * 8;
      // Remove only the rail tiles. The next tile may be part of a lamp.
      for (int j = 0; j < 8; j++) memset(s_up + (v + j) * PIC_W + u, 0, 8);
      const bool along_x = e == 0x1123 || e == 0x5076;
      if (along_x || e == 0x5124 || e == 0x1075) {
        // The first tile of a bay repeats two columns over, one row up
        // or down. A change of tile ends the beam, including at a lamp.
        const int step = along_x ? -1 : 1;
        if (tx >= 2 && (unsigned)(ty - step) < PIC_H / 8 && tile_at(0, tx - 2, ty - step) == e) continue;
        int n = 1;
        while (tx + 2 * n < PIC_W / 8 && (unsigned)(ty + step * n) < PIC_H / 8 && tile_at(0, tx + 2 * n, ty + step * n) == e) n++;
        const int x = u / 2 + LEVEL - v - (along_x ? 24 : 16);
        guardrail(x, u - x, along_x ? n * BAY : 0, along_x ? 0 : n * BAY, n, t < 0x1100 ? 1 : -1, 0);
      } else if (e == 0x1086 || e == 0x52cf) {
        if (tx >= 1 && tile_at(0, tx - 1, ty) == (e == 0x1086 ? 0x5086 : 0x12cf)) continue;
        const int x = u / 2 + LEVEL - v - 16;
        guardrail(x, u - x, 32, 32, 3, e == 0x1086 ? 1 : -1, 0);
      } else if (t == 0x1132) {
        // The two bends seen almost end on. Join the ends of the two
        // straights around the kerb, mirrored at the other end of the map.
        const bool flip = (e & 0x4000) != 0;
        const int at = u + (flip ? 8 : 0), x = at / 2 + LEVEL - v - 16, y = at - x;
        const int a = flip ? 30 : 10, b = 40 - a, side = flip ? -1 : 1;
        guardrail(x, y, -a, b, 2, side, 0);
        guardrail(x - a, y + b, -24, 24, 2, side, 0);
        guardrail(x - a - 24, y + b + 24, -b, a, 2, side, 0);
      }
    }
  return true;
}

// The two jumps in the first city. The map counts five blocks from the
// foot to the lip of each. The first rises along y, the second along x.
enum { RAMP_X = 1664, RAMP_Y = 768, RAMP_WIDTH = 128, RAMP_LENGTH = 160, RAMP_PAINT = 128, RAMP_RIM = 4,
       RETURN_X = 416, RETURN_Y = 128, RETURN_WIDTH = 112, PANEL_W = 32, PANEL_H = 24 };
enum { STREET, BEND_JUMP, RETURN_JUMP, WOOD_JUMP };
enum { BOARD_X = 192, BOARD_W = 64, BOARD_L = 128 };
static u8 s_boards[BOARD_L][BOARD_W];
static u8 s_concrete[PANEL_W][PANEL_H];
static u8 s_street_side[64][32];
// The first two wooden jumps are double-sided. The third is just the
// approach half, seen from the other end of the straight.
static inline float board_row(float y) {
  if (y >= 640 && y < 768) return y - 640;
  if (y >= 960 && y < 1088) return y - 960;
  if (y >= 1344 && y < 1408) return y - 1280;
  return -1;
}
static inline int city_jump(float x, float y) {
  if (x >= RAMP_X && x < RAMP_X + RAMP_WIDTH && y >= RAMP_Y && y < RAMP_Y + RAMP_LENGTH) return BEND_JUMP;
  if (x >= RETURN_X && x < RETURN_X + RAMP_LENGTH && y >= RETURN_Y && y < RETURN_Y + RETURN_WIDTH) return RETURN_JUMP;
  if (x >= BOARD_X && x < BOARD_X + BOARD_W && board_row(y) >= 0) return WOOD_JUMP;
  return STREET;
}

static inline bool city_parapet(int ramp, float x, float y) {
  const float across = ramp == BEND_JUMP ? x - RAMP_X : y - RETURN_Y;
  return across < 8 || across >= (ramp == BEND_JUMP ? RAMP_WIDTH : RETURN_WIDTH) - 8;
}

// Keep the painted planks on the slope only. The lower layer has the
// unbroken street under them. Flattening the upper layer onto it as well
// leaves a second jump displaced by the height of the boards.
static void wooden_jumps(void) {
  for (int j = 0; j < BOARD_L; j++)
    for (int i = 0; i < BOARD_W; i++) {
      const int x = BOARD_X + i, y = 640 + j;
      const int h2 = j < 64 ? j : BOARD_L - j;
      const u8 c = s_up[(LEVEL + ((y - x - h2) >> 1)) * PIC_W + x + y];
      s_boards[j][i] = c ? c : j < 64 ? 99 : 102;
    }
  // The stringer and support are below the planks in the same bay.
  for (int i = 0; i < BOARD_W; i++)
    for (int h = 0; h < 32; h++)
      s_street_side[i][h] = standing(832 + i, 1248 + h);
  static const int origin[][2] = {{832, 1216}, {1152, 1376}, {1536, 1568}};
  for (int k = 0; k < 3; k++)
    for (int v = origin[k][1]; v < origin[k][1] + 96; v += 8)
      for (int u = origin[k][0]; u < origin[k][0] + 192; u += 8) {
        const int t = tile_at(0, u / 8, v / 8) & 0x3fff;
        if ((t < 0x1a7e || t > 0x1aac) && t != 0x18a6 && t != 0x188d && t != 0x190a && t != 0x1804) continue;
        for (int j = 0; j < 8; j++) memset(s_up + (v + j) * PIC_W + u, 0, 8);
      }
}

// Keep a panel of the exposed flank for the sides the picture never shows.
// The flank and its post run down the picture at u + v = 1592 and below.
// Left in the upper layer they become a row of freestanding slivers.
static void jump_flank(void) {
  for (int x = 0; x < PANEL_W; x++) {
    const int u = 736 + x;
    for (int y = 0; y < PANEL_H; y++) s_concrete[x][y] = s_up[(1608 - u + y) * PIC_W + u];
  }
  for (int u = 672; u < 832; u++) {
    const int end = u >= 800 && u < 824 ? 1696 : 1632;
    for (int v = 1592 - u; v < end - u; v++) {
      u8 *c = s_up + v * PIC_W + u;
      if (*c >= 33 && *c <= 39) *c = 0;
    }
  }
}

static void trim_jump(void) {
  // The posts along the near side of the other jump and the ends of the
  // beams are part of the jump, too. They have no foot on the road.
  for (int v = 552; v < 624; v++)
    for (int u = 2432; u < 2664; u++) {
      u8 *c = s_up + v * PIC_W + u;
      if (*c / 16 == 2) *c = 0;
    }
}

// ---- the islands --------------------------------------------------------------------------------
enum { BAY_W = 64, TIMBER_H = 48, TIMBER_W = 8 };
static u8 s_timber[TIMBER_H][TIMBER_W];
static u8 s_pier_side[BAY_W][BAY_W];

// Recover each roadside object as one sprite before the raised sand
// takes its roots. The map has a unique tile for the foot of each trunk
// and for the top of each sign and tuft of grass.
enum { ISLAND_OBJECTS = 128, BANK = 64 };
enum { GRASS = 1920, PALMS = 1952, GRASS_START = 192, GRASS_END = 1792, GRASS_SCALE = 3 };
static int s_grass_end[WORLD];
typedef struct { int x, y, z, width, rows; u32 at; } IslandObject;
static IslandObject s_island_object[ISLAND_OBJECTS];
static int s_island_objects;

// Creek's two bridges share the height and driving surface of the
// headlands. Only the timber stretches have open water beneath them.
static bool creek_deck(int x, int y) {
  return (x >= 512 && x < 1408 && y >= 128 && y < 256) ||
         (x >= 1664 && x < 1792 && y >= 512 && y < 1344);
}

// The southbound jump at Whirlpools lands on a half-width pier.
// The shallows at its side have their own ramp back onto the island.
static bool whirlpools_pier(int x, int y) {
  return x >= 1408 && x < 1472 && y >= 880 && y < 1088;
}

// Big Rock's two piers are parallel. The sand between the two
// channels banks like a ramp but has a solid rock face on the inside.
enum { BIG_SUMMIT = 3 * BANK };
static bool big_rock_deck(int x, int y) {
  return (x >= 576 && x < 1344 && y >= 128 && y < 256) ||
         (x >= 1152 && x < 1280 && y >= 1728 && y < 1856);
}

static bool big_rock_bend(int x, int y) {
  return x >= 768 && x < 1088 && y >= 768 && y < 1280;
}

static void island_bridges(void) {
  // The outside plank and palm roots extend one patch beyond the
  // rideable edge. Continue the shoulder round the sandy bends.
  if (s_creek) {
    for (int y = 256; y < 1712; y++)
      for (int x = 1776; x < 1792; x++)
        s_low[y * WORLD + x] = 2 * BANK;
  }
  // The lower layer has one complete bay including the crossbeam,
  // diagonal brace and pile. The stakes in front are on the upper layer.
  for (int i = 0; i < BAY_W; i++)
    for (int k = 0; k < BAY_W; k++) {
      const int x = 640 + i, y = 256;
      // The picture puts the pile one patch back from the edge.
      // Extend the last solid rows down to the actual waterline.
      const int row = k < 48 ? k : 40 + (k & 7);
      const int c = ground(x + y, LEVEL + ((y - x) >> 1) - BANK + row);
      s_pier_side[i][k] = c >= 49 && c <= 55 ? c : 0;
    }
}

static void island_root(IslandObject *o, int u, int v) {
  const int x = u / 2 + LEVEL - v - BANK, y = u - x;
  if (s_whirl) {
    // All the eastern groves are on the raised headlands. The signs
    // and palms beside the sand bars to the west stand at sea level.
    const int h = x >= 1024 ? BANK : 0;
    o->x = x + BANK - h, o->y = y - BANK + h, o->z = h;
    if (o->x == 1972 && o->y == 1572) o->x -= PATCH; // corner pole
    return;
  }
  if (s_big_rock) {
    // The four carved poles on the summit project beyond the eastern
    // edge of the map at sea level. The lower headlands are one bank
    // high. The palms around the two sand bars stand in the shallows.
    const int h = x + BANK >= WORLD ? BIG_SUMMIT :
                  y <= 640 || (y >= 1664 && x >= 896 && x < 1280) ? BANK : 0;
    o->x = x + BANK - h, o->y = y - BANK + h, o->z = h;
    return;
  }
  if (s_creek) {
    // Both headlands carry palms and carved poles. The channel and
    // the two arrow signs are at sea level, even beside the bridge.
    const int h = high(x, y) == BANK && !creek_deck(x, y) ? BANK : 0;
    o->x = x + BANK - h, o->y = y - BANK + h, o->z = h;
    return;
  }
  if (s_crab) {
    // At Crab Hill the summit is twice as high as the other two
    // headlands. Try the foot on each terrace before the beach.
    for (int h = 2 * BANK; h >= 0; h -= BANK) {
      o->x = x + BANK - h, o->y = y - BANK + h, o->z = h;
      if (high(o->x, o->y) == h) return;
    }
    return;
  }
  if (s_ino) {
    // Only the northern headland carries palms above the waterline.
    // Keep roots in their drawn positions unless the lip hides them.
    if (x < 896 || y >= 448) {
      o->x = x + BANK, o->y = y - BANK, o->z = 0;
      return;
    }
    if (high(x, y) == BANK) {
      o->x = x, o->y = y, o->z = BANK;
      return;
    }
  } else if (x >= 1912) { // the grassy bank down the long straight
    o->x = x < 1936 ? 1936 : x;
    o->y = y < 198 ? 198 : y;
    o->z = BANK;
    return;
  }
  // The drawing can extend past a corner. Find the closest clifftop
  // with room for the foot, or keep the sign in the shallows below.
  int best = 2 * PATCH * PATCH;
  o->x = x + BANK, o->y = y - BANK, o->z = 0;
  for (int j = (y >> 4) - 1; j <= (y >> 4) + 1; j++)
    for (int i = (x >> 4) - 1; i <= (x >> 4) + 1; i++) {
      if ((unsigned)i >= GRID || (unsigned)j >= GRID || s_map[j * GRID + i] != 0x41) continue;
      const int a = i * PATCH + PATCH / 2, b = j * PATCH + PATCH / 2;
      const int d = (a - x) * (a - x) + (b - y) * (b - y);
      if (d < best) best = d, o->x = a, o->y = b, o->z = BANK;
    }
}

static bool island_objects(void) {
  s_island_objects = 0;
  for (int ty = 0; ty < PIC_H / 8; ty++)
    for (int tx = 0; tx < PIC_W / 8; tx++) {
      const int tile = tile_at(0, tx, ty);
      const bool flipped = (tile & 0x4000) != 0;
      int width, rows, du, dv, first, last;
      switch (tile & 0x3fff) {
        case 0x1e08:
          if (flipped) continue;
          width = 64, rows = 112, du = 8, dv = 8, first = 0x1da, last = 0x220;
          break;
        case 0x1255: width = 16, rows = 112, du = 8, dv = 8, first = 0x240, last = 0x25a; break;
        case 0x197b: width = 32, rows = 32, du = 16, dv = 32, first = 0x17b, last = 0x186; break;
        case 0x1187: width = 24, rows = 16, du = 12, dv = 16, first = 0x187, last = 0x18e; break;
        case 0x118a: width = 32, rows = 24, du = 8, dv = 24, first = 0x18a, last = 0x195; break;
        default: continue;
      }
      const int u = tx * 8 + (flipped ? 8 - du : du), v = ty * 8 + dv;
      if (u < width / 2 || u + width / 2 > PIC_W || v < rows || v > PIC_H || s_island_objects == ISLAND_OBJECTS) continue;
      u8 *pixels = keep((u32)width * rows);
      if (!pixels) return false;
      IslandObject *o = &s_island_object[s_island_objects++];
      o->width = width, o->rows = rows, o->at = (u32)(pixels - s_pixels_up);
      island_root(o, u, v);
      if (s_ino && rows == 32 && o->x == 440) o->x = 456; // post outside the starting straight
      for (int i = 0; i < width; i++)
        for (int k = 0; k < rows; k++) {
          const int col = u - width / 2 + i, row = v - 1 - k;
          u8 *c = s_up + row * PIC_W + col;
          const int id = tile_at(0, col / 8, row / 8) & 0x3ff;
          if (id >= first && id <= last) *pixels++ = *c, *c = 0;
          else *pixels++ = 0;
        }
    }
  return true;
}

// Keep the grain of one intact upright before separating the layers.
static void island_timber(int u, int v) {
  for (int k = 0; k < TIMBER_H; k++)
    for (int i = 0; i < TIMBER_W; i++) {
      const int c = standing(u + i, v - k);
      s_timber[k][i] = c >= 97 && c <= 103 ? c : 98;
    }
}

static void island_scenery(void) {
  // A full bay under the starting pier, excluding the stakes in front.
  // Keep the gaps so the view can go on under the planks to the next shore.
  for (int i = 0; i < BAY_W; i++)
    for (int k = 0; k < BAY_W; k++) {
      const int x = 512 + i, y = 320;
      const u8 c = s_ground[(LEVEL + ((y - x) >> 1) - BAY_W + k) * PIC_W + x + y];
      s_pier_side[i][k] = c >= 49 && c <= 55 ? c : 0;
    }
  // The stake tiles include the sloping struts between the uprights.
  // Leave the neighbouring planks and the piers in the upper layer.
  island_timber(800, 943);
  for (int j = 0; j < PIC_H / 8; j++)
    for (int i = 0; i < PIC_W / 8; i++) {
      const int t = tile_at(0, i, j) & 0x3fff;
      if (t >= 0x1929 && t <= 0x1942)
        for (int k = 0; k < 8; k++) memset(s_up + (j * 8 + k) * PIC_W + i * 8, 0, 8);
    }
}

// The red arrows mark the direction along the two straights. Undo
// the diagonal in the sign artwork, then mount the board along the
// road. Only the round post should turn towards the camera.
static bool island_sign(const IslandObject *o) {
  const bool north = s_whirl ? (o->x == 312 || o->x > 1856) :
                     s_big_rock ? o->x > 1664 : !s_island && o->y > 256;
  const int dx = north ? 0 : 1, dy = north ? -1 : 0;
  u8 *board = keep(32 * 32);
  if (!board) return false;
  const u8 *art = s_pixels_up + o->at;
  for (int i = 0; i < 32; i++) {
    const u8 *source = art + (north ? 31 - i : i) * 32;
    for (int h = 0; h < 32; h++) {
      const int row = h + i / 2 - 4;
      board[h] = (unsigned)row < 32 ? source[row] : 0;
      if (i >= 6 && i < 12 && (h < 9 || h > 24)) board[h] = 0;
    }
    if (!built(o->x + (i - 9) * dx, o->y + (i - 9) * dy, o->z, dx, dy, board, 32, 0, 0, 0)) return false;
    if (i >= 6 && i < 12) {
      if (!built(o->x, o->y, o->z, i - 9, 0, source, 9, 0, 0, 0)) return false;
      s_run[s_runs - 1].turns = true;
    }
    board += 32;
  }
  return true;
}

static bool stand_island_objects(void) {
  for (int n = 0; n < s_island_objects; n++) {
    const IslandObject *o = &s_island_object[n];
    if (!s_crab && o->rows == 32) {
      if (!island_sign(o)) return false;
      continue;
    }
    for (int i = 0; i < o->width; i++) {
      if (!built(o->x, o->y, o->z, i - o->width / 2, 0, s_pixels_up + o->at + i * o->rows, o->rows, 0, 0, 0)) return false;
      s_run[s_runs - 1].turns = true;
    }
  }
  return true;
}

// Each crossing is 128 units wide. A landing ramp runs right down to
// the water. A take-off or an unfinished pier ends in a drop of lip units.
typedef struct { int x0, x1, y, lip; } Pier;
static const Pier s_piers[] = {
  {416, 768, 192, 128}, {1024, 1088, 192, 32}, {1280, 1344, 192, 32}, {1536, 1664, 192, 0},
  {1408, 1744, 1664, -128}, {640, 768, 1664, 0}, {384, 720, 1024, 64}, {704, 832, 704, 0},
};

enum { PIERS = sizeof s_piers / sizeof *s_piers };
static const Pier *s_pier_at[GRID * GRID];
static inline const Pier *pier_at(float x, float y) {
  if (x < 0 || x >= WORLD || y < 0 || y >= WORLD) return NULL;
  return s_pier_at[((int)y >> 4) * GRID + ((int)x >> 4)];
}

static void island_ground(void) {
  for (int n = 0; n < PIERS; n++) {
    const Pier *p = &s_piers[n];
    for (int y = p->y; y < p->y + 128; y += PATCH)
      for (int x = p->x0; x < p->x1; x += PATCH) s_pier_at[(y >> 4) * GRID + (x >> 4)] = p;
  }
  // Trace the outer tips of the grass at clifftop height in the original
  // lower layer. Keep the small inlets as well as the larger bends. The
  // driving grid stops partway across the grass on the wider stretches.
  int outline[WORLD];
  for (int y = GRASS_START; y < GRASS_END; y++) {
    int end = PALMS;
    for (int x = PALMS; x + y < PIC_W && x < WORLD + 256; x++) {
      const int c = ground(x + y, LEVEL + ((y - x) >> 1) - BANK);
      if (c >= 65 && c <= 70) end = x + 1;
    }
    outline[y] = end;
    s_grass_end[y] = PALMS + (end - PALMS) / GRASS_SCALE;
  }
  // Fit the painted backdrop beyond the last palm into the remaining
  // space. The tips stand above the bank by the amount they project
  // beyond the neighbouring blades in the source picture.
  for (int y = GRASS_START; y < GRASS_END; y++) {
    const int left = outline[y - 8 < GRASS_START ? y : y - 8];
    const int right = outline[y + 8 >= GRASS_END ? y : y + 8];
    const int tips = outline[y] - (left + right) / 2;
    const int rise = tips < 0 ? 0 : tips > 8 ? 12 : tips * 3 / 2;
    for (int x = GRASS; x < s_grass_end[y]; x++) {
      const int at = x - (s_grass_end[y] - PATCH);
      s_low[y * WORLD + x] = 2 * BANK + (at > 0 ? 2 * at * rise / PATCH : 0);
    }
  }

  // The thin ends of the planks project past the sides of the ramps.
  // The piers supply those edges in 3D, so no freestanding splinters.
  static const int ends[][2] = {{1344,672}, {1600,544}, {1856,416}, {1664,1032}};
  for (int n = 0; n < 4; n++)
    for (int u = ends[n][0] - 16; u < ends[n][0] + 16; u++)
      for (int v = ends[n][1] - 16; v < ends[n][1] + 8; v++) {
        u8 *c = s_up + v * PIC_W + u;
        if (*c / 16 == 6) *c = 0;
      }
}

// The island cliff repeats every 32 units. Its outline and three bands
// of surf are in the lower layer at sea level, below the raised road.
// Carry this profile round the unseen sides too, without moving a single
// rideable patch or the piers and fences that stand in the water.
enum { COAST_PERIOD = 32, ROCK = 82, SURF = 93, FOAM = 95 };
static u8 s_coast[GRID * GRID], s_rim[COAST_PERIOD][PATCH];
static u8 s_rock[COAST_PERIOD][BIG_SUMMIT];

static int coast_colour(int x, int y) {
  const int sides = s_coast[(y >> 4) * GRID + (x >> 4)];
  if (!sides) return 0;
  const int i = x & (PATCH - 1), j = y & (PATCH - 1);
  const u8 *across = s_rim[x % COAST_PERIOD], *along = s_rim[y % COAST_PERIOD];
  const int a = sides & 1 ? along[i] : sides & 2 ? along[PATCH - 1 - i] : 0;
  const int b = sides & 4 ? across[j] : sides & 8 ? across[PATCH - 1 - j] : 0;
  // Where two sides meet, the stone of either takes precedence over water.
  return b && (!a || b < SURF) ? b : a;
}

static void island_coast(void) {
  for (int c = SURF; c <= FOAM; c++)
    for (int k = 1; k < 256; k++) s_water[k] |= track_colour(k) == track_colour(c);
  for (int i = 0; i < COAST_PERIOD; i++) {
    const int x = s_whirl ? 1856 : s_creek ? 1664 : s_crab ? 128 : 1792;
    const int y = (s_whirl ? 1024 : s_big_rock ? 576 : s_creek ? 1376 : s_crab ? 1600 : 352) + i;
    const int foot = LEVEL + ((y - x) >> 1);
    for (int h = 0; h < BANK; h++) {
      const int c = standing(x + y, foot - h);
      s_rock[i][h] = c ? c : ground(x + y, foot - h);
    }
    if (s_big_rock) {
      // The summit is three banks high. The wall immediately past
      // the long climb shows both upper storeys across the two layers.
      const int u = 1568 + i + 1856, base = LEVEL + ((1856 - 1568 - i) >> 1);
      for (int h = BANK; h < BIG_SUMMIT; h++) {
        const int c = standing(u, base - h);
        s_rock[i][h] = c ? c : ground(u, base - h);
      }
    }
    int wet = 0;
    for (int d = 1; d <= PATCH; d++) {
      const int c = ground(x - d + y, LEVEL + ((y - x + d) >> 1));
      if (c >= SURF && c <= FOAM) wet = d;
    }
    // The lip overhangs the blue water. Use the same stones on its top
    // as on its face and leave a narrow band of breaking water below it.
    const int lip = wet > 4 ? wet - 4 : 0;
    for (int d = 0; d < PATCH; d++) {
      if (d < lip) s_rim[i][d] = s_rock[i][BANK - 1 - d];
      else if (d < wet + 3) s_rim[i][d] = d < lip + 2 ? FOAM : d < wet ? SURF + 1 : SURF;
      else s_rim[i][d] = 0;
    }
    // At a grazing angle the horizontal band projects to less than a
    // pixel. Continue the wash a little way up the foot of the cliff.
    for (int h = 0; h < 2 + lip / 2; h++) s_rock[i][h] = h < 2 ? SURF + 1 : FOAM;
  }
  memset(s_coast, 0, sizeof s_coast);
  for (int cy = 1; cy < GRID - 1; cy++)
    for (int cx = 1; cx < GRID - 1; cx++) {
      const int at = cy * GRID + cx;
      const int kind = s_map[at] & 15;
      if (kind && !((s_ino || s_creek || s_big_rock || s_whirl) && kind == SHALLOWS)) continue;
      if ((s_creek || s_big_rock || s_whirl) && high(cx * PATCH, cy * PATCH) > 0) continue;
      if (s_island && cx * PATCH >= GRASS && cy * PATCH >= GRASS_START && cy * PATCH < GRASS_END) continue;
      int height = BANK;
      static const int neighbour[] = {-1, 1, -GRID, GRID};
      for (int d = 0; d < 4; d++) {
        const int n = at + neighbour[d];
        if (s_whirl) {
          const int x = (n % GRID) * PATCH, y = (n / GRID) * PATCH;
          if ((s_map[n] == 0x41 || s_map[n] == 0x44) && !whirlpools_pier(x, y)) s_coast[at] |= 1 << d;
          continue;
        }
        if (s_big_rock) {
          const int x = (n % GRID) * PATCH, y = (n / GRID) * PATCH;
          if (big_rock_deck(x, y) || (s_map[n] & 15) >= SLOPE) continue;
          if (!(s_map[n] & 15)) continue;
          const int top = (int)high(x, y);
          if (top == BANK || top == BIG_SUMMIT) height = top, s_coast[at] |= 1 << d;
          continue;
        }
        if (s_creek) {
          const int x = (n % GRID) * PATCH, y = (n / GRID) * PATCH;
          if (high(x, y) == BANK && !creek_deck(x, y)) s_coast[at] |= 1 << d;
          continue;
        }
        if (s_crab && s_map[n] == 0x81) height = 2 * BANK, s_coast[at] |= 1 << d;
        if (s_map[n] == 0x41 && (!s_island || !s_pier_at[n])) s_coast[at] |= 1 << d;
        if (s_ino && s_map[n] == 0x47) s_coast[at] |= 1 << d;
        if (s_ino && s_map[n] == 0x21) height = BANK / 2, s_coast[at] |= 1 << d;
      }
      if (!s_coast[at]) continue;
      for (int y = cy * PATCH; y < (cy + 1) * PATCH; y++)
        for (int x = cx * PATCH; x < (cx + 1) * PATCH; x++) {
          const int c = coast_colour(x, y);
          if (c >= ROCK && c < SURF) s_low[y * WORLD + x] = 2 * (height + c - ROCK);
        }
    }
}

// The sewers split the far wall between the two
// layers (the lamps alone are on top), and the near wall is a cutaway.
// Read one intact bay and follow both edges of the driving grid with
// it. Keep palette indices so the lamps still cycle during the race.
enum { SEWER_H = 88, PILLAR_W = 24, PILLAR_D = 8, ARCH_H = 96, ARCH_W = 128 };
// The three samples are feet in the isometric picture. The bat orbits
// and arch footprints are in track coordinates. Each arch is two
// patches deep, with along_x true when the rider passes through along x.
enum { FALL_LEFT = 896, FALL_RIGHT = 1408, FALL_Y = 1536, FALL_H = 96, DRAIN_RISE = 32 };
static inline bool black_shaft(float x, float y) {
  return x >= FALL_LEFT && x < FALL_RIGHT && y >= FALL_Y && y < FALL_Y + PIECE;
}

typedef struct { int x, y; bool along_x; } Arch;
static const struct Sewer {
  int bay_u, bay_v, pillar_u, pillar_v, arch_u, arch_v;
  int bat_x[2], bat_y[2];
  int rise, arches;
  Arch arch[7];
} k_maze = {
  2944, 1343, 2856, 1395, 2656, 1551,
  {832, 1312}, {256, 256},
  0, 3, {{800, 1856, true}, {1632, 256, true}, {1792, 1472, false}}
}, k_flame = {
  512, 831, 488, 851, 1120, 591,
  {680, 880}, {1728, 1728},
  64, 4, {{928, 192, true}, {1856, 1280, false}, {1120, 1600, true}, {192, 1216, false}}
}, k_trap = {
  640, 895, 1576, 435, 2527, 432,
  {640, 1472}, {1184, 1760},
  0, 1, {{1856, 640, false}}
}, k_black = {
  384, 959, 296, 1011, 2655, 528,
  {208, 1184}, {1096, 1440},
  FALL_H, 7, {{448, 1280, false}, {704, 1664, false}, {1728, 896, false}, {1728, 1024, false},
              {1728, 1152, false}, {1728, 1280, false}, {1728, 1408, false}}
}, k_across = {
  1408, 447, 872, 715, 1632, 399,
  {512, 1408}, {1120, 544},
  DRAIN_RISE, 1, {{1440, 192, true}}
}, k_king = {
  512, 863, 616, 811, 1696, 655,
  {1104, 1544}, {1376, 864},
  DRAIN_RISE, 4, {{192, 1600, false}, {192, 1408, false}, {192, 1216, false}, {1184, 512, true}}
};

// The two launches end abruptly over the first of three currents.
// Lift the vault over each whole group so it clears the airborne
// rider. One bay at either end joins it to the lower passage.
static float drain_roof(float x, float y) {
  if (y < 384 || (y >= 704 && y < 1664)) return 0;
  const float start = y >= 1664 ? 576 : 704;
  const float run = fminf(x - start + PIECE, start + 7 * PIECE - x);
  return fminf(DRAIN_RISE, fmaxf(0, run * 0.5f));
}

// The two grades meet the trap room from the east and north. Outside
// the driveable patches continue their surveyed profiles through the
// walls. A drop immediately behind a wall would pull the roof down too.
static void hall_shoulders(void) {
  for (int y = 0; y < WORLD; y++)
    for (int x = 0; x < WORLD; x++) {
      if (is_ground(x / PATCH, y / PATCH)) continue;
      // Sample only the straight section of each grade. The far side
      // of the chamber remains level all the way to its north wall.
      const int sx = x < 1408 ? 1408 : x > 1536 ? 1536 : x;
      const int sy = y < 1408 ? 1408 : (y > 1536 || (x >= 512 && y >= 1536 - PATCH)) ? 1536 : y;
      const int east = s_low[1600 * WORLD + sx], north = s_low[sy * WORLD + 192];
      s_low[y * WORLD + x] = (s16)(east > north ? east : north);
    }
}

// Black Walls climbs in two flights on the south straight and comes
// down the same way on the north straight. Carry the landings and
// both slopes through the seven-unit wall offset on either side.
static void black_shoulders(void) {
  for (int y = 0; y < WORLD; y++)
    for (int x = 0; x < WORLD; x++) {
      if (is_ground(x / PATCH, y / PATCH)) continue;
      int h;
      if (y < 512) h = s_low[192 * WORLD + (x < 512 ? 512 : x > 768 ? 768 : x)];
      else if (y >= 1696) h = s_low[1840 * WORLD + (x < 1024 ? 1024 : x > 1280 ? 1280 : x)];
      else h = x < 832 ? 0 : 2 * s_sewer_rise;
      s_low[y * WORLD + x] = (s16)h;
    }
}

// The last patch of each current turns down into the shaft. Its
// water continues over the edge, with the dry lane stopping short.
static bool labyrinth_spill(int x, int y) {
  return ((y >= 1472 && y < 1484) || (y >= 1920 && y < 1932)) &&
         (s_map[(y / PATCH - 1) * GRID + x / PATCH] & 15) == MIRE;
}

// King's Labyrinth starts on the lower floor. The first climb and
// the descent into the last straight join it to the upper passages.
// Carry those two grades out to the walls, leaving both jump pits
// and the drops at the ends of the currents on the lower floor.
static void labyrinth_shoulders(void) {
  for (int y = 0; y < WORLD; y++)
    for (int x = 0; x < WORLD; x++) {
      if (labyrinth_spill(x, y)) {
        const int d = y & (PATCH - 1);
        s_low[y * WORLD + x] = (s16)(2 * DRAIN_RISE - d * d / 2);
        continue;
      }
      if (is_ground(x / PATCH, y / PATCH)) continue;
      int h = 2 * DRAIN_RISE;
      if (x < 512 && y >= 896)
        h = y < 960 ? s_low[y * WORLD + 192] : 0;
      else if (y >= 1664 && x < 1280)
        h = x >= 1216 ? s_low[1840 * WORLD + x] : 0;
      else if ((y >= 1472 && y < 1600 && x >= 736 && x < 1504) || (y >= 1920 && x >= 1584))
        h = 0;
      s_low[y * WORLD + x] = (s16)h;
    }
}

// The boosted jumps share one high vault. Its ceiling clears the
// rider at the top of both arcs and stays level over the trap plates.
enum { KING_VAULT = 96 };
static float labyrinth_roof(float x, float y, float floor) {
  if (y < 384) {
    const float run = fminf(x - 384, 1728 - x);
    return DRAIN_RISE + fminf(KING_VAULT, fmaxf(0, run * 0.5f));
  }
  if (x >= 736 && y >= 1472 && (y < 1600 || x >= 1584)) return DRAIN_RISE;
  return floor;
}

static bool sewer_pillars(void) {
  // The two orientations of the top corner tile locate the fronts
  // eight units out from the brickwork. Use the same intact face for
  // both, with a return at each end to meet the wall.
  u8 *face = keep(PILLAR_W * ARCH_H);
  if (!face) return false;
  for (int i = 0; i < PILLAR_W; i++)
    for (int h = 0; h < ARCH_H; h++)
      face[i * ARCH_H + h] = ground(s_sewer->pillar_u + i, s_sewer->pillar_v - ((i + 1) >> 1) - h);
  for (int ty = 0; ty < PIC_H / 8; ty++)
    for (int tx = 0; tx < PIC_W / 8; tx++) {
      const int tile = tile_at(1, tx, ty);
      if (tile != 0x502d && tile != 0x1029) continue;
      const bool along = tile == 0x502d;
      const int dx = along, dy = !along;
      const int base = tx * 4 + LEVEL - ty * 8 - (along ? 100 : 96);
      // Raising a pillar by z shifts its apparent foot by (+z,-z).
      const int rise = s_sewer->rise;
      const int z = rise && high(base - rise, tx * 8 - base + rise) == rise ? rise : 0;
      int x = base - z + dy * SEWER_MARGIN, y = tx * 8 - base + z - dx * SEWER_MARGIN;
      if (!is_ground(x / PATCH, y / PATCH) || is_ground(x / PATCH + dy, y / PATCH - dx)) continue;
      // On the narrow courses the outer racing line runs flush with the posts.
      // Recess their fronts into the brickwork to clear a passing bike.
      const int depth = s_sewer_rise || s_spike_walls ? 3 : PILLAR_D;
      x += dy * (PILLAR_D - depth);
      y -= dx * (PILLAR_D - depth);
      for (int i = 0; i < PILLAR_W; i++)
        if (!built(x + i * dx, y + i * dy, z, dx, dy, face + i * ARCH_H, ARCH_H, 0, 0, COPING)) return false;
      for (int i = 0; i < depth; i++) {
        const u8 *side = face + (i + PILLAR_D) * ARCH_H;
        if (!built(x + (i + 1) * dy, y - (i + 1) * dx, z, -dy, dx, side, ARCH_H, 85, 0, COPING) ||
            !built(x + PILLAR_W * dx + i * dy, y + PILLAR_W * dy - i * dx, z, dy, -dx, side, ARCH_H, 60, 0, COPING)) return false;
      }
    }
  return true;
}

enum { ARCH_DEPTH = 32, ARCH_SPRING = 42, ARCH_RISE = SEWER_H - ARCH_SPRING };
static u8 s_arch_face[ARCH_W / 2][ARCH_H];

static void arch_stones(void) {
  // The cross passages on Sewer Trap and Black Walls show the left
  // half, the others the right. Mirror at the crown and repeat the masonry
  // where the original near wall hides the foot.
  for (int i = 0; i < ARCH_W / 2; i++)
    for (int h = 0; h < ARCH_H; h++) {
      const int u = s_sewer->arch_u + (s_sewer == &k_trap || s_black ? -i : i), v = s_sewer->arch_v + i / 2 - h;
      int c = standing(u, v);
      if (c < 49 || c > 54) c = standing(u, v - 32);
      s_arch_face[i][h] = c == 49 || c == 51 || c == 52 ? c : 51;
    }
}

// Wall columns for this course come straight from the repeated bay.
// Use the spare column buffer for the shade on the floor, once per
// course. The pillars stand out from the wall and cast their own shade.
static void sewer_shade(void) {
  memset(s_column, 0, (size_t)WORLD * WORLD);
  for (int i = 0; i < s_runs; i++) {
    const int x = (int)s_run[i].x, y = (int)s_run[i].y;
    for (int dy = -12; dy <= 12; dy++)
      for (int dx = -12; dx <= 12; dx++) {
        if ((unsigned)(x + dx) >= WORLD || (unsigned)(y + dy) >= WORLD) continue;
        const int shade = 60 - (dx * dx + dy * dy) / 2;
        u8 *at = s_column + (y + dy) * WORLD + x + dx;
        if (shade > *at) *at = (u8)shade;
      }
  }
  for (int n = 0; n < s_sewer->arches; n++) {
    const Arch *a = &s_sewer->arch[n];
    for (int t = -12; t < ARCH_DEPTH + 12; t++)
      for (int d = -ARCH_W / 2; d < ARCH_W / 2; d++) {
        const int x = a->x + (a->along_x ? t : d), y = a->y + (a->along_x ? d : t);
        const int fade = abs(t - ARCH_DEPTH / 2) - ARCH_DEPTH / 2;
        s_column[y * WORLD + x] = (u8)((48 + abs(d) / 2) * (fade > 0 ? 12 - fade : 12) / 12);
      }
  }
}

// The lamps on these walls are a separate animated layer.
// Place a whole fixture between supports. Repeating it as part of
// the wall texture folds it around the inside of the short elbows.
static bool sewer_lamps(int walls) {
  enum { W = 26, H = 37, SILL = 42, SIGN_H = 36, SIGN_BASE = 31 };
  const int signs = s_king ? 2 : s_across ? 1 : 0;
  u8 *lamp = keep(W * H + signs * PIECE * SIGN_H);
  if (!lamp) return false;
  for (int i = 0; i < W; i++)
    for (int h = 0; h < H; h++)
      lamp[i * H + h] = standing(s_sewer->bay_u + i, s_sewer->bay_v - ((i + 1) >> 1) - SILL - h);
  const int pillars = s_runs;
  u8 *sign[2] = {NULL, NULL};
  for (int j = 0; j < walls; j++) {
    const Run *r = &s_run[j];
    const int dx = (int)r->dx, dy = (int)r->dy, x = (int)r->x, y = (int)r->y;
    if (abs(dx) + abs(dy) != 1 || (dx ? x % PIECE != 16 : y % PIECE != 48)) continue;
    if ((signs && dx == 1) || (s_king && dy == 1)) {
      // The European courses have full-width signs in some bays.
      // King's Labyrinth uses both wall directions and both levels.
      const int sx = dx ? x - 16 : x - SEWER_MARGIN, sy = dx ? y + SEWER_MARGIN : y - 48;
      const int z = s_king ? (int)high(x, y) : 0;
      const int u = sx + sy, v = LEVEL + (sy - sx) / 2 - z;
      if (dx ? tile_at(0, u / 8 + 1, v / 8 - 6) == 0x16e7 : tile_at(0, u / 8, v / 8 - 8) == 0x56b5) {
        if (!sign[dy]) {
          sign[dy] = lamp + W * H + dy * PIECE * SIGN_H;
          for (int i = 0; i < PIECE; i++)
            for (int h = 0; h < SIGN_H; h++)
              sign[dy][i * SIGN_H + h] = standing(u + i, v - 1 + (dy ? i / 2 : -((i + 1) >> 1)) - SIGN_BASE - h);
        }
        for (int i = 0; i < PIECE; i++)
          if (!built(dx ? sx + i : x - 1, dy ? sy + i : y + 1, SIGN_BASE + z,
                     dx, dy, sign[dy] + i * SIGN_H, SIGN_H, 0, 0, 0)) return false;
        continue;
      }
    }
    bool clear = true;
    for (int d = -16; d <= 16; d += 16) {
      const int u = x + d * dx, v = y + d * dy;
      const int cx = (u - 12 * dy) / PATCH, cy = (v + 12 * dx) / PATCH;
      if (is_ground((u + dy) / PATCH, (v - dx) / PATCH) || !is_ground(cx, cy)) { clear = false; break; }
      const int kind = s_map[cy * GRID + cx] & 15;
      if (kind != 1 && !((s_sewer == &k_maze || s_black || s_across || s_king) && kind == COVERED)) clear = false;
    }
    for (int k = walls; clear && k < pillars; k++)
      if (fabsf(s_run[k].x - x) < 16 && fabsf(s_run[k].y - y) < 16) clear = false;
    if (!clear) continue;
    for (int i = 0; i < W; i++) {
      const int along = i - W / 2;
      const float lift = 3 - along * along / 64.0f;
      const float next = 3 - (along + 1) * (along + 1) / 64.0f;
      if (!built(x + along * dx - lift * dy, y + along * dy + lift * dx, SILL + high(x, y),
                 dx - (next - lift) * dy, dy + (next - lift) * dx, lamp + i * H, H, dy ? 26 : 0, 0, 0)) return false;
    }
  }
  return true;
}

// The currents run east on Sewer Trap and north on Across the Drain.
// Measure depth along the current and width across it. Each row of
// drains has a matching row of recessed spike plates at the far end.
static bool trap_strip(int depth, int across, int z, const u8 *pixels, int rows, int low) {
  if (s_across) return built(across, -depth, z, 1, 0, pixels, rows, 0, 0, low);
  return built(depth, across, z, 0, 1, pixels, rows, 0, 0, low);
}

static bool sewer_traps(void) {
  typedef struct { int drain, spikes, first, count; } Channel;
  static const Channel east[] = {{128, 1152, 1152, 1}, {1024, 1920, 1728, 1}};
  static const Channel north[] = {
    {-256, -128, 768, 3}, {-640, -448, 768, 3}, {-1216, -1024, 640, 3}, {-1856, -1728, 640, 3}
  };
  const Channel *channels = s_across ? north : east;
  const int groups = (s_across ? sizeof north : sizeof east) / sizeof *channels;
  enum { WIDTH = 64, GRATE = 56, BARS = 69, TEETH = 20, DIAMETER = 10 };
  u8 *gate = keep(GRATE * BARS + WIDTH * ARCH_H + TEETH * DIAMETER * DIAMETER);
  if (!gate) return false;
  u8 *plate = gate + GRATE * BARS, *tooth = plate + WIDTH * ARCH_H;
  // The cutaway contains the bars and the front edge of the opening.
  // Darken the tunnel behind the bars, leaving water at its foot.
  for (int i = 0; i < GRATE; i++)
    for (int h = 0; h < BARS; h++) {
      int c = s_across ? standing(1028 + i, 765 - ((i + 1) >> 1) - h) : standing(1280 + i, 1535 + i / 2 - h);
      if (!c && h < 52) c = h < 5 ? 105 : 49;
      gate[i * BARS + h] = (u8)c;
    }
  // Keep the frame, bottom rail and rivets. The diagonal spikes in
  // the source are replaced by tapering points in the same palette.
  for (int i = 0; i < WIDTH; i++)
    for (int h = 0; h < ARCH_H; h++) {
      int c = s_across ? ground(896 + i, 703 - ((i + 1) >> 1) - h) : ground(2304 + i, 1023 + i / 2 - h);
      if (h >= 16 && h < 78) c = 68;
      if (h >= SEWER_H) c = 50;
      plate[i * ARCH_H + h] = (u8)c;
    }
  for (int d = 0; d < TEETH; d++)
    for (int i = 0; i < DIAMETER; i++) {
      u8 *slice = tooth + (d * DIAMETER + i) * DIAMETER;
      const int y = 2 * i + 1 - DIAMETER, radius = 2 + d * 8 / (TEETH - 1);
      for (int h = 0; h < DIAMETER; h++) {
        const int z = 2 * h + 1 - DIAMETER;
        slice[h] = y * y + z * z > radius * radius ? 0 : d >= TEETH - 2 ? 65 :
                   z > y + 2 ? 71 : z >= y ? 70 : z > y - 5 ? 69 : 67;
      }
    }
  for (int n = 0; n < groups; n++)
    for (int bay = 0; bay < channels[n].count; bay++) {
      const int depth = channels[n].spikes, side = channels[n].first + bay * 2 * WIDTH;
      for (int i = 0; i < GRATE; i++)
        if (!trap_strip(channels[n].drain - 3, side + 4 + i, 0, gate + i * BARS, BARS, 0)) return false;
      for (int i = 0; i < WIDTH; i++)
        if (!trap_strip(depth + TEETH, side + i, 0, plate + i * ARCH_H, ARCH_H, COPING)) return false;
      for (int d = 0; d < TEETH; d++)
        for (int i = 0; i < DIAMETER; i++) {
          const u8 *slice = tooth + (d * DIAMETER + i) * DIAMETER;
          if (!slice[DIAMETER / 2]) continue;
          for (int row = 0; row < 4; row++)
            for (int col = 0; col < 4; col++)
              if (!trap_strip(depth + d, side + col * 16 + 3 + i, 18 + row * 16, slice, DIAMETER, 0)) return false;
        }
    }
  return true;
}

static inline int fall_face(int x, int h) {
  return ground(x + FALL_Y, LEVEL + (FALL_Y - x) / 2 - h - 1);
}

// The barred drains feed the currents on the upper floor. Their
// last four patches are an open drop. The front of each ledge
// contains the brickwork and the moving water in the lower picture.
static bool sewer_drains(void) {
  static const int black[][2] = {{960, 128}, {1344, 128}, {1152, 1344}};
  static const int king[][2] = {{832, 448}, {1024, 1280}, {1152, 1280}, {1344, 768}, {1664, 768}};
  const int (*mouths)[2] = s_king ? king : black;
  const size_t count = (s_king ? sizeof king : sizeof black) / sizeof *mouths;
  enum { BARS = 55 };
  u8 *gate = keep(PIECE * BARS);
  if (!gate) return false;
  const int u = mouths[0][0] + mouths[0][1];
  const int v = LEVEL + (mouths[0][1] - mouths[0][0]) / 2 - s_sewer_rise - 1;
  for (int i = 0; i < PIECE; i++) {
    for (int h = 0; h < BARS; h++) {
      const int c = ground(u + i, v - ((i + 1) >> 1) - h);
      gate[i * BARS + h] = (u8)(c ? c : 49);
    }
    for (size_t j = 0; j < count; j++)
      if (!built(mouths[j][0] + i, mouths[j][1] - SEWER_MARGIN + 1, s_sewer_rise,
                 1, 0, gate + i * BARS, BARS, 0, 0, 0)) return false;
  }
  static const int black_drop[][3] = {{FALL_LEFT, FALL_RIGHT, FALL_Y}};
  static const int king_drop[][3] = {{768, 1472, 1472}, {1600, 1792, 1920}};
  const int (*drops)[3] = s_king ? king_drop : black_drop;
  const size_t ledges = (s_king ? sizeof king_drop : sizeof black_drop) / sizeof *drops;
  for (size_t n = 0; n < ledges; n++) {
    const int left = drops[n][0], right = drops[n][1], y = drops[n][2];
    u8 *front = keep((right - left) * s_sewer_rise);
    if (!front) return false;
    for (int x = left; x < right; x++) {
      for (int h = 0; h < s_sewer_rise; h++)
        front[h] = (u8)ground(x + y, LEVEL + (y - x) / 2 - h - 1);
      if (!built(x, y, 0, 1, 0, front, s_sewer_rise, 0, 0, 0)) return false;
      front += s_sewer_rise;
    }
  }
  return true;
}

static bool sewer(void) {
  s_runs = 0;
  s_walled = s_edged = true;
  s_void = ground(0, 0);
  if (s_king) labyrinth_shoulders();
  else if (s_black) black_shoulders();
  else if (s_sewer == &k_flame) hall_shoulders();
  else shows();
  const int height = ARCH_H + (s_king ? DRAIN_RISE + KING_VAULT : s_across ? DRAIN_RISE : 0);
  s_wall = (Piece){s_kept, height, true};
  const bool fixtures = s_sewer != &k_flame;
  u8 *bay = keep(PIECE * height);
  if (!bay) return false;
  for (int i = 0; i < PIECE; i++)
    for (int h = 0; h < height; h++) {
      // Continue the brickwork above the red trim in the jump rooms.
      const int row = (s_across && h >= SEWER_H) || (s_king && h >= ARCH_H) ?
                      40 + ((h - SEWER_H) & 31) : h;
      const int u = s_sewer->bay_u + i, v = s_sewer->bay_v - ((i + 1) >> 1) - row;
      const int light = fixtures ? 0 : standing(u, v);
      bay[i * height + h] = row >= SEWER_H ? 50 : light ? light : ground(u, v);
    }
  arch_stones();
  if (!walls(COPING, false)) return false;
  const int edges = s_runs;
  if (!sewer_pillars() || (fixtures && !sewer_lamps(edges))) return false;
  sewer_shade();
  if (s_king) {
    // Shade the floor of the two recessed traps beneath the launches.
    for (int x = 640; x <= 1152; x += 512)
      for (int y = 128; y < 256; y++) memset(s_column + y * WORLD + x, 72, 128);
  }
  if (s_black || s_king) return sewer_drains();
  return !s_spike_walls || sewer_traps();
}

// ---- Dirt circuits ------------------------------------------------------------------------------
// The upper layer is shared by the raised road and the objects in
// front of it. Sample those separately before projecting either one.
// No columns have to be inferred here, so use the two WORLD by WORLD
// halves of the column buffer for the road and its contact shadows.
enum { BALE = 16, SIGNPOST = 130, BANNER = 120, PICKETS = 32 };
enum { KERB_RIM = 16, KERB_BANK = 64 };
enum { TABLE_RAILS = 2 * (2 + 3 + 3), TABLE_DECK = 32, TABLE_TOP = TABLE_DECK + 16 };
static u8 s_jump_side[32][96];

// The finish, platform side, kerb and sand are in track coordinates. Each
// remaining pair locates the foot of an intact object in the loaded
// region's isometric layers.
static const struct Circuit {
  int finish_x, finish_y, finish_z, half_width;
  int side_x, side_y, kerb_x, kerb_y, sand_x, sand_y;
  int bale_u, bale_v, marked_u, marked_v;
  int rope_u, rope_v;
  int banner_u, banner_v, flag_u, flag_v;
  int stack_u, stack_v;
} k_square = {
  1632, 448, 0, 96, 256, 288, 1056, 256, 704, 704,
  2160, 368, 1776, 256, 1020, 771, 1608, 353, 2176, 381, 0, 0
}, k_storm = {
  1280, 1024, 32, 64, 192, 960, 1216, 832, 704, 704,
  2288, 240, 1712, 288, 1756, 261, 1352, 481, 2368, 837, 0, 0
}, k_silent = {
  1856, 1216, 64, 64, 128, 192, 1792, 1616, 576, 384,
  2336, 264, 2896, 992, 1916, 1124, 1608, 1089, 3008, 669, 3200, 584
}, k_two_five = {
  1088, 518, 0, 64, 128, 640, 128, 640, 576, 384,
  3760, 976, 3600, 1152, 1184, 546, 904, 705, 0, 0, 1696, 648
}, k_crown = {
  192, 576, 32, 64, 128, 1024, 128, 1024, 416, 704,
  2128, 160, 2192, 192, 3432, 1099, 552, 801, 704, 1213, 896, 1128
}, k_valley = {
  832, 1088, 64, 64, 128, 320, 128, 320, 1152, 1024,
  2544, 368, 2160, 512, 2080, 546, 1800, 225, 1856, 1117, 0, 0
};

static int circuit_pixel(int x, int y, int h2) {
  const int u = x + y, v = LEVEL + ((y - x - h2) >> 1);
  const int c = standing(u, v);
  return c > 0 ? c : ground(u, v);
}

// Gravel hidden by a jump in the isometric layers. Match its phase
// to an unobstructed patch beside the long approach to the boost.
static int storm_gravel(int x, int y) {
  const int sx = 1216 + (x & 63), sy = 192 + (y & 63);
  return ground(sx + sy, LEVEL + ((sy - sx) >> 1));
}

static void circuit_road(void) {
  const struct Circuit *track = s_circuit;
  // Silent, Crown and Valley have a separate starting straight.
  const int start = s_valley ? 1408 : s_crown ? 928 : s_silent ? 1600 : track->finish_x;
  const int width = s_crown ? 96 : track->half_width;
  const int stripe = s_valley ? 1662 : s_crown ? 1518 : s_silent ? 1472 :
                     track->finish_y - (s_two_five ? PATCH / 2 : s_storm ? 0 : PATCH);
  // A full period of each metal surface from the middle of a ramp.
  // At the edges the picture also contains the planks along its side.
  u8 slope[3][32][32] = {0};
  for (int j = 0; j < 32; j++)
    for (int i = 0; i < 32; i++) {
      if (s_valley) {
        slope[0][j][i] = circuit_pixel(1728 + i, 1312 + j, 32 + j);
        slope[1][j][i] = circuit_pixel(512 + i, 160 + j, 128 - i);
        slope[2][j][i] = circuit_pixel(800 + i, 1120 + j, 96 - j);
      } else if (s_crown) {
        slope[0][j][i] = circuit_pixel(160 + i, 480 + j, 32 + j);
        slope[2][j][i] = circuit_pixel(960 + i, 576 + j, 64 - j);
      } else if (s_two_five) {
        slope[0][j][i] = circuit_pixel(1792 + i, 800 + j, 32 + j);
        slope[2][j][i] = circuit_pixel(1792 + i, 832 + j, 64 - j);
      } else if (s_silent) {
        slope[0][j][i] = circuit_pixel(160 + i, 1184 + j, 32 + j);
        slope[1][j][i] = circuit_pixel(976 + i, 1824 + j, 112 - i);
        slope[2][j][i] = circuit_pixel(160 + i, 544 + j, 96 - j);
      } else if (s_storm) {
        slope[0][j][i] = circuit_pixel(224 + i, 864 + j, 32 + j);
        slope[1][j][i] = circuit_pixel(1408 + i, 224 + j, 64 - i);
        slope[2][j][i] = circuit_pixel(224 + i, 1056 + j, 96 - j);
      } else {
        slope[0][j][i] = circuit_pixel(1632 + i, 736 + j, 32 + j);
        slope[1][j][i] = circuit_pixel(576 + i, 160 + j, 64 - i);
        slope[2][j][i] = circuit_pixel(1600 + i, 1504 + j, 96 - j);
      }
    }
  // Crown's tall banks need two courses of planks. Above the first
  // 32 units the source panel includes a rail and part of the ramp.
  for (int i = 0; i < 32; i++)
    for (int h = 0; h < (s_silent ? 96 : s_valley ? KERB_BANK + KERB_RIM : 64); h++)
      s_jump_side[i][h] = circuit_pixel(track->side_x, track->side_y + i, 2 * ((s_crown ? h % TABLE_DECK : h) + 1));

  for (int y = 0; y < WORLD; y++)
    for (int x = 0; x < WORLD; x++) {
      const int at = y * WORLD + x, kind = s_map[(y >> 4) * GRID + (x >> 4)] & 15;
      const int h = s_low[at] / 2, u = x + y, v = LEVEL + ((y - x) >> 1) - h;
      int c = ground(u, v);
      if (track != &k_square && (kind == 12 || kind == 15)) {
        // The small dirt kickers are steep, single-patch jumps. Their
        // painted tops are on the upper layer, unlike the lane below.
        c = circuit_pixel(x, y, s_low[at]);
        if (c < 97 || c > 103) c = 100;
      } else if (kind >= 9 && kind <= 11) {
        c = slope[kind - 9][y & 31][x & 31];
      } else if ((s_two_five || s_crown || s_valley) && kind == 5) {
        // The teeth stand above the plates. Keep only the metal frame
        // and the recess for each row in the road surface.
        const int i = x & 31, j = y & 15;
        if (!i || !j || i == 31 || j == 15) c = 81;
        else if (i == 1 || j == 1 || i == 30) c = 86;
        else c = j < 4 || j >= 12 ? 83 : 82;
      } else if (s_silent && kind == 3) {
        // Continue the transverse ridges under the cutaways and bales.
        // The last run is at right angles to the first two.
        const bool north = x < 256;
        if (c < 97 || c > 103)
          c = north ? circuit_pixel(192 + (x & 31), 704 + (y & 63), 0)
                    : circuit_pixel(1344 + (x & 63), 1824 + (y & 31), 0);
        // A shallow crown per patch, in half units. Leave the wheels
        // and their shadows within reach of the original road level.
        const int phase = (north ? y : x) & 15;
        s_low[at] = (s16)((phase * (16 - phase) + 5) / 10);
      } else if ((s_silent && kind == 2) || (s_crown && (kind == 2 || kind == 3))) {
        // The gravel weaves in and out of the dirt on the infield.
        if ((c < 41 || c > 47) && (c < 97 || c > 103) && c != 24 && c != 30) c = 45;
      } else if (kind == 2 && (s_storm || s_valley || !h)) {
        // The soft shoulders continue around the turns on the high deck.
        if (!((c >= 41 && c <= 47) || c == 24 || c == 30)) c = s_storm ? storm_gravel(x, y) : 45;
      } else if (h) {
        // The return bend and the isolated launch pads in Desert Storm
        // carry the surface on the upper layer, with gravel beneath.
        const int ink = standing(u, v);
        if (track != &k_square && ink >= 33 && ink <= 37) c = ink;
        if (c < 33 || c > 37) c = 36;
        if ((s_crown || s_valley) && kind == 4 && ink >= 104 && ink <= 111) c = ink;
      } else if (!kind) {
        // Continue the desert behind the jumps, where the flat
        // picture would otherwise show a second ramp on the sand.
        if (c < 25 || c > 29) {
          const int sx = track->sand_x + (x & 255), sy = track->sand_y + (y & 255);
          // The top layer can include a banner over the sand.
          c = (s_two_five || s_valley) ? ground(sx + sy, LEVEL + ((sy - sx) >> 1)) : circuit_pixel(sx, sy, 0);
        }
      } else {
        const int ink = standing(u, v);
        if (kind == 4 && ink >= 104 && ink <= 111) c = ink; // boost strips
        else if (c != 31 && c != 47 && c != 62 && c != 63 && (c < 97 || c > 103)) c = 100;
      }
      if (y >= stripe && y < stripe + PATCH && x >= start - width && x < start + width) {
        if (track == &k_square || s_two_five || s_crown || s_valley) {
          // The picture has a single narrow row of checks. Continue it
          // across both halves of the lane and stagger the second row.
          const int row = y - stripe;
          c = !row || row == PATCH - 1 ? 50 : ((x ^ row) & 8) ? 55 : 51;
        } else {
          const int ink = standing(u, v);
          if (ink >= 50 && ink <= 55) c = ink;
        }
      }
      s_column[at] = (u8)c;
    }
  memset(s_column + WORLD * WORLD, 0, (size_t)WORLD * WORLD);
}

// Contact shadows use the second half of the ground buffer.
// Overlapping shadows share a shade.
static void contact_shadow(int x, int y, int radius, int strength) {
  for (int dy = -radius; dy <= radius; dy++)
    for (int dx = -radius; dx <= radius; dx++) {
      if ((unsigned)(x + dx) >= WORLD || (unsigned)(y + dy) >= WORLD) continue;
      const int part = strength - strength * (dx * dx + dy * dy) / (radius * radius);
      u8 *shade = s_column + WORLD * WORLD + (y + dy) * WORLD + x + dx;
      if (part > *shade) *shade = (u8)part;
    }
}

// The timber stand outside the north bend has six bays across its
// front and two at each end. Repeat two clear bays around the box
// and pin the advert to the south wall only.
static bool two_five_stand(void) {
  enum { X = 1728, Y = 64, W = 192, D = 64, H = 80, BOARD_H = 25 };
  const u32 roof = s_kept, side = roof + W * D;
  u8 *pixels = keep(W * D + D * H + D * BOARD_H);
  if (!pixels || s_houses == HOUSES) return false;
  for (int j = 0; j < D; j++)
    for (int i = 0; i < W; i++)
      pixels[j * W + i] = circuit_pixel(X + i, Y + j, 2 * H);
  s_house[s_houses++] = (House){X, Y, X + W, Y + D, H, 0, true, false, side, side, roof, 256};
  u8 *wall = pixels + W * D, *board = wall + D * H;
  for (int i = 0; i < D; i++) {
    for (int h = 0; h < H; h++)
      wall[i * H + h] = circuit_pixel(X + D + i, Y + D, 2 * (h + 1));
    for (int h = 0; h < BOARD_H; h++) {
      const int c = circuit_pixel(X + i, Y + D, 2 * (8 + h));
      board[i * BOARD_H + h] = c >= 113 ? c : 0;
    }
    if (!built(X + i, Y + D + 1, 8, 1, 0, board + i * BOARD_H, BOARD_H, 0, s_houses, 0)) return false;
  }
  for (int i = 0; i < W; i += 8) contact_shadow(X + i, Y + D, 13, 84);
  return true;
}

// The flat decks on Two & Five and Crown each have two solid side walls.
// Extend the support outwards, keeping the inside face at the edge of
// the riding surface. Share one plank wall and cap across all sections.
static bool circuit_table_rails(void) {
  enum { LENGTH = 64, WIDTH = 10 };
  const u32 roof = s_kept, side = roof + LENGTH * WIDTH;
  u8 *pixels = keep(LENGTH * (WIDTH + TABLE_TOP));
  if (!pixels) return false;
  for (int i = 0; i < LENGTH; i++) {
    // The ends of the pictured kerb overlap the metal slopes. Take
    // the clear middle panel and line its joints up with the cap.
    const int panel = i & 15;
    for (int j = 0; j < WIDTH; j++) {
      const bool edge = j == 0 || j == WIDTH - 1;
      pixels[i * WIDTH + j] = !panel ? 83 : edge ? 85 : panel == 1 || j == 1 ? 87 : 86;
    }
    u8 *wall = pixels + LENGTH * WIDTH + i * TABLE_TOP;
    memcpy(wall, s_jump_side[i & 31], TABLE_DECK);
    for (int h = TABLE_DECK; h < TABLE_TOP; h++) {
      const int ink = circuit_pixel(s_circuit->kerb_x, s_circuit->kerb_y + 16 + panel, 2 * (h + 1));
      wall[h] = h == TABLE_TOP - 1 ? 83 : ink;
    }
  }
  for (int cy = 1; cy < GRID - 1; cy++)
    for (int cx = 1; cx < GRID - 1; cx++) {
      const int patch = s_map[cy * GRID + cx];
      if ((patch >> 4) * PATCH != TABLE_DECK || ((patch & 15) != 1 && (patch & 15) != COVERED)) continue;
      // Crown's decks start on 64-unit boundaries and run for two or
      // three sections. Each deck on Two & Five needs just one.
      if (s_crown ? (cy * PATCH) % LENGTH != 0 : s_map[(cy - 1) * GRID + cx] == patch) continue;
      for (int dir = -1; dir <= 1; dir += 2) {
        if (is_ground(cx + dir, cy)) continue;
        const int edge = (cx + (dir > 0)) * PATCH, x = edge - (dir < 0 ? WIDTH : 0), y = cy * PATCH;
        if (s_houses == HOUSES + TABLE_RAILS) return false;
        s_house[s_houses++] = (House){x, y, x + WIDTH, y + LENGTH, TABLE_TOP, 0, true, false, side, side, roof, 256};
        for (int i = 0; i < LENGTH; i += 2) contact_shadow(edge, y + i, 7, 92);
      }
    }
  return true;
}

// Bales are small closed boxes. The two tiles at the far corner of
// the top locate the centre even in the staggered row inside turn one.
// Use the same walls and horizontal top as the city's closed buildings.
static bool circuit_bales(void) {
  const struct Circuit *track = s_circuit;
  const u32 first = s_kept;
  u8 *pixels = keep(4 * BALE * BALE);
  if (!pixels) return false;
  for (int j = 0; j < BALE; j++)
    for (int i = 0; i < BALE; i++) {
      const int at = j * BALE + i, u = i + j - BALE, v = ((j - i) >> 1) - BALE;
      pixels[at] = standing(track->bale_u + u, track->bale_v + v);
      pixels[BALE * BALE + at] = standing(track->bale_u - BALE + j, track->bale_v - 1 + j / 2 - i);
      pixels[2 * BALE * BALE + at] = standing(track->marked_u + u, track->marked_v + v);
      pixels[3 * BALE * BALE + at] = standing(track->marked_u + j, track->marked_v + 7 - (j + 1) / 2 - i);
    }
  for (int ty = 0; ty < PIC_H / 8; ty++)
    for (int tx = 0; tx < PIC_W / 8; tx++) {
      const u16 e = tile_at(0, tx, ty);
      const int id = e & 0x3ff;
      if (id != 0xab && id != 0xad) continue;
      if ((e & FLIPPED) && tx && (tile_at(0, tx - 1, ty) & 0x3ff) == id) continue;
      const int u = tx * 8 + (e & FLIPPED ? 0 : 8), v = ty * 8 + 24;
      // Only some tops of the double stack behind the finish are
      // visible on this layer. Build the stack as one box below.
      if (track->stack_u && ((u == track->stack_u && v == track->stack_v) ||
          (abs(u - track->stack_u) == BALE && v == track->stack_v + BALE / 2))) continue;
      const int x = u / 2 + LEVEL - v, y = u - x;
      if (s_houses == HOUSES) return false;
      const u32 roof = first + (id == 0xad ? 2 * BALE * BALE : 0), side = roof + BALE * BALE;
      s_house[s_houses++] = (House){x - 8, y - 8, x + 8, y + 8, BALE, 0, false, false, side, side, roof, 256};
      contact_shadow(x, y, 15, 84);
    }
  if (track->stack_u) {
    enum { STACK = 2 * BALE };
    const u32 roof = s_kept, side = roof + STACK * STACK;
    u8 *stack = keep(2 * STACK * STACK);
    if (!stack || s_houses == HOUSES) return false;
    for (int i = 0; i < 2 * STACK; i++)
      for (int j = 0; j < STACK; j++)
        stack[i * STACK + j] = s_pixels_up[first + (i / STACK) * BALE * BALE + (i % BALE) * BALE + j % BALE];
    // Drop the rear bale by one storey and step half a bale to the centre.
    const int centre = track->stack_u / 2 + LEVEL - track->stack_v - BALE - BALE / 2;
    const int x = centre - BALE, y = track->stack_u - centre - BALE;
    s_house[s_houses++] = (House){x, y, x + STACK, y + STACK, STACK, 0, false, false, side, side, roof, 256};
    contact_shadow(x + BALE, y + BALE, 30, 84);
  }
  return (!s_two_five || two_five_stand()) && (!(s_two_five || s_crown) || circuit_table_rails()) && house_walls();
}

// The dirt tracks repeat two groups of four striped posts. Their bases are
// eight units apart. The diagonal brace starts outside the row and
// leans back towards its taller neighbour.
typedef struct { int x, y, height, band; float dx, dy; } Picket;
enum { CIRCUIT_PICKETS = 4 * 118 }; // Dragon's Valley has the most groups
static Picket s_picket[CIRCUIT_PICKETS];
static int s_pickets;

static bool circuit_pickets(int x, int y, int dx, int dy, int road, bool flip, bool second) {
  // Height, first change of colour and displacement along the row,
  // measured from the two 32-unit sections of artwork.
  static const struct { int height, band, lean; } pattern[2][4] = {
    {{26,2,0}, {24,4,6}, {33,2,0}, {30,6,0}},
    {{26,2,0}, {21,6,0}, {33,2,0}, {22,5,-6}}
  };
  if (s_pickets + 4 > CIRCUIT_PICKETS) return false;
  for (int i = 0; i < 4; i++) {
    const int at = 4 + 8 * (flip ? 3 - i : i);
    const int h = pattern[second][i].height, along = pattern[second][i].lean * (flip ? -1 : 1);
    const int out = along ? 5 * road : 0;
    const int bx = x + at * dx + out * dy, by = y + at * dy + out * dx;
    const int sx = along * dx - out * dy, sy = along * dy - out * dx;
    s_picket[s_pickets++] = (Picket){bx, by, h, pattern[second][i].band, (float)sx / h, (float)sy / h};
    contact_shadow(bx, by, 5, 116);
    for (int j = 1; j <= h; j += 2)
      contact_shadow(bx + sx * j / h + j / 3, by + sy * j / h + j / 5, 3, 64);
  }
  return true;
}

// The alternating sets of leaning stakes span two patches. Use the
// middle tile to recover the direction, never the angle of a stake.
static bool circuit_fences(void) {
  s_pickets = 0;
  u8 *pixels = keep(48 * 12);
  if (!pixels) return false;
  for (int i = 0; i < 48; i++)
    for (int h = 0; h < 12; h++) {
      const int col = i * 32 / 48;
      const int c = standing(s_circuit->rope_u + col, s_circuit->rope_v - (col + 1) / 2 - h);
      pixels[i * 12 + h] = c >= 68 && c <= 79 ? c : 0;
    }
  for (int ty = 0; ty < PIC_H / 8; ty++)
    for (int tx = 0; tx < PIC_W / 8; tx++) {
      const u16 e = tile_at(0, tx, ty);
      const int id = e & 0x3ff;
      if (id != 0x190 && id != 0x196 && id != 0xc0) continue;
      const bool flip = (e & FLIPPED) != 0, rope = id == 0xc0;
      const int dx = rope ? !flip : flip, dy = !dx;
      const int u = tx * 8 + (!rope && ((id == 0x190) != flip) ? 8 : 0);
      const int v = ty * 8 + (rope ? 0 : 24);
      int x = u / 2 + LEVEL - v, y = u - x;
      const int w = rope ? 48 : PICKETS;
      if (rope) {
        x += dx ? 4 : -24;
        y += dx ? 12 : 0;
      }
      x -= dx * w / 2;
      y -= dy * w / 2;
      // The collision grid locates the edge. Leave room for the side
      // of the bike when its centre touches that edge.
      const int road = is_ground((x + dx * 16 + dy * 8) / PATCH, (y + dy * 16 + dx * 8) / PATCH) ? -1 : 1;
      x += road * dy * BIKE_HALF;
      y += road * dx * BIKE_HALF;
      if (!rope) {
        if (!circuit_pickets(x, y, dx, dy, road, flip, id == 0x196)) return false;
        continue;
      }
      for (int i = 0; i < w; i++) {
        const int px = x + i * dx, py = y + i * dy;
        const u8 *piece = pixels + (flip ? w - 1 - i : i) * 12;
        if (!built(px, py, 0, dx, dy, piece, 12, 0, 0, 0)) return false;
        if (piece[0]) contact_shadow(px, py, 6, 84);
      }
    }
  return true;
}

// Jumping Square and Dragon's Valley wrap both decks with solid kerbs.
// Extend each deck into the empty half-patch outside it, including
// the convex corners. Leave all adjacent lanes and jump lips clear.
// Only the renderer's height and colour buffers get this extra width.
static void bank_kerbs(void) {
  // On Jumping Square the clean coping runs along x on the lower deck.
  if (s_circuit == &k_square)
    for (int i = 0; i < 32; i++)
      for (int h = 0; h < KERB_RIM; h++)
        s_jump_side[i][KERB_BANK + h] = circuit_pixel(s_circuit->kerb_x + i, s_circuit->kerb_y, 2 * (32 + 1 + h));
  enum { WIDTH = PATCH / 2 };
  for (int cy = 1; cy < GRID - 1; cy++)
    for (int cx = 1; cx < GRID - 1; cx++) {
      const int patch = s_map[cy * GRID + cx], kind = patch & 15;
      const int z = (patch >> 4) * PATCH;
      // The short descent on the north straight joins the two decks.
      const bool link = s_valley && kind == 10 && cy * PATCH < 256;
      if (!link && ((z != 32 && z != KERB_BANK) ||
                    (kind != 1 && kind != 2 && kind != 4 && kind != COVERED))) continue;
      for (int j = -WIDTH; j < PATCH + WIDTH; j++)
        for (int i = -WIDTH; i < PATCH + WIDTH; i++) {
          const int x = cx * PATCH + i, y = cy * PATCH + j;
          if (is_ground(x / PATCH, y / PATCH)) continue;
          const int dx = i < 0 ? -i : i >= PATCH ? i - PATCH + 1 : 0;
          const int dy = j < 0 ? -j : j >= PATCH ? j - PATCH + 1 : 0;
          const int gap = dx > dy ? dx : dy;
          const int at = y * WORLD + x;
          // Clamp the sample to the ramp itself at its four corners.
          const int ramp_x = cx * PATCH + (i < 0 ? 0 : i < PATCH ? i : PATCH - 1);
          const int deck = link ? s_low[cy * PATCH * WORLD + ramp_x] : 2 * z;
          s_low[at] = (s16)(deck + 2 * KERB_RIM);
          const int joint = (dx > dy ? y : x) & 15;
          s_column[at] = !joint ? 83 : gap == 1 || gap == WIDTH ? 85 : joint == 1 ? 86 : 87;
        }
    }
}

static bool circuit_kerbs(void) {
  if (s_two_five || s_crown) return true; // already closed and capped by circuit_table_rails
  if (s_valley || s_circuit == &k_square) {
    bank_kerbs();
    return true;
  }
  // The pale coping runs around the flat platforms, including the
  // inside corners. Stop at every slope and at the open jump lips.
  enum { KERB_H = 16 };
  u8 *edge = keep(32 * KERB_H);
  if (!edge) return false;
  for (int i = 0; i < 32; i++)
    for (int h = 0; h < KERB_H; h++)
      edge[i * KERB_H + h] = circuit_pixel(s_circuit->kerb_x, s_circuit->kerb_y + i,
                                           2 * ((s_silent ? 64 : 32) + 1 + h));
  static const int direction[][2] = {{0,-1}, {1,0}, {0,1}, {-1,0}};
  for (int cy = 1; cy < GRID - 1; cy++)
    for (int cx = 1; cx < GRID - 1; cx++) {
      const int patch = s_map[cy * GRID + cx];
      if (s_storm && cx * PATCH < 1216) continue; // only the raised start and return bends have coping
      // The short descent on the back straight links two terraces.
      // Keep the outside kerb continuous here, even beside the camera.
      const bool shoulder = s_silent && cy * PATCH == 128 - PATCH;
      const bool link = shoulder && (patch & 15) == 10;
      if ((patch & 15) != 1 && (patch & 15) != COVERED && !(s_storm && (patch & 15) == 2) && !link) continue;
      const int z = (patch >> 4) * PATCH;
      if (z != 32 && z != 64 && !(s_silent && z == 96) && !link) continue;
      for (int d = 0; d < 4; d++) {
        const int ox = direction[d][0], oy = direction[d][1];
        if (is_ground(cx + ox, cy + oy)) continue;
        for (int i = 0; i < PATCH; i++) {
          const int x = (cx + (ox > 0)) * PATCH + (oy ? i : 0);
          const int y = (cy + (oy > 0)) * PATCH + (ox ? i : 0);
          const u8 *piece = edge + ((x + y) & 31) * KERB_H;
          const float foot = link ? high(x, y) : (float)z;
          if (!built(x, y, foot, oy != 0, ox != 0, piece, KERB_H, 0, 0, shoulder ? KERB_H : 0)) return false;
        }
      }
    }
  return true;
}

static bool silent_terraces(void) {
  // The outside of the bank has a low slatted fence at its crest.
  // Remove the checkerboard visible through it in the source picture.
  enum { FENCE_H = 14, BOARD_W = 64, BOARD_H = 25 };
  u8 *fence = keep(8 * FENCE_H);
  if (!fence) return false;
  for (int i = 0; i < 8; i++)
    for (int h = 0; h < FENCE_H; h++) {
      const int c = standing(1696 + i, 207 - (i + 1) / 2 - h);
      fence[i * FENCE_H + h] = c >= 50 && c <= 55 ? c : 0;
    }
  for (int x = 1536; x < 1920; x++)
    if (!built(x, 128, 96, 1, 0, fence + (x & 7) * FENCE_H, FENCE_H, 0, 0, 0)) return false;

  // The small adverts are attached to the wall below the kerb.
  // Each anchor is the lower left corner on the exposed south face.
  static const int board[][3] = {
    {384,256,40}, {640,256,8}, {768,256,8}, {896,256,8}, {1664,1920,8}, {1792,1920,8}
  };
  u8 *panel = keep(BOARD_W * BOARD_H);
  if (!panel) return false;
  for (int i = 0; i < BOARD_W; i++)
    for (int h = 0; h < BOARD_H; h++) {
      const int c = circuit_pixel(640 + i, 256, 2 * (8 + h));
      panel[i * BOARD_H + h] = c >= 113 ? c : 0;
    }
  for (size_t n = 0; n < sizeof board / sizeof *board; n++)
    for (int i = 0; i < BOARD_W; i++)
      if (!built(board[n][0] + i, board[n][1] + 1, board[n][2], 1, 0, panel + i * BOARD_H, BOARD_H, 0, 0, 0)) return false;
  return true;
}

// The face and both posts occupy one vertical plane. Reverse the text
// on the back, leaving the poles at the same two world coordinates.
static bool circuit_sign(int x, int y, int z, const u8 *front, const u8 *back, int width, int rows) {
  for (int side = FRONT; side <= BACK; side++)
    for (int i = 0; i < width; i++) {
      const u8 *pixels = side == FRONT ? front + i * rows : back + (width - 1 - i) * rows;
      if (!built(x + i, y, z, 1, 0, pixels, rows, 0, 0, 0)) return false;
      s_run[s_runs - 1].side = (u8)side;
    }
  return true;
}

static bool circuit_signs(void) {
  // One undamaged banner. Only its own palette, since a row of
  // pickets can be seen through the gap below the canvas.
  u8 *banner = keep(BANNER * SIGNPOST);
  if (!banner) return false;
  for (int i = 0; i < BANNER; i++)
    for (int h = 0; h < SIGNPOST; h++) {
      const int c = standing(s_circuit->banner_u + i, s_circuit->banner_v - (i + 1) / 2 - h);
      banner[i * SIGNPOST + h] = c >= 113 ? c : 0;
    }
  for (int ty = 7; ty < PIC_H / 8; ty++)
    for (int tx = 0; tx + 14 < PIC_W / 8; tx++) {
      if ((tile_at(0, tx, ty) & 0x3ff) != 0x260 || (tile_at(0, tx + 14, ty - 7) & 0x3ff) != 0x260) continue;
      const int u = tx * 8 + 4, v = ty * 8 + 128;
      // Intersect the picture's post with the highest matching deck.
      int x = u / 2 + LEVEL - v, y = u / 2 + v - LEVEL - 6, z = s_silent ? 96 : 64;
      while (z && ((unsigned)(x - z) >= WORLD || (unsigned)(y + z) >= WORLD ||
                   s_low[(y + z) * WORLD + x - z] != 2 * z)) z -= 32;
      x -= z;
      y += z;
      if (s_silent && z && y == 128) y -= PATCH; // outside edge of the terrace shoulder
      if (s_valley) y -= z ? 4 : PATCH; // on the raised kerb or behind the stakes
      if (s_crown && y == 1536) y -= PATCH; // behind the stakes at the inside of the last turn
      if (!circuit_sign(x - 4, y, z, banner, banner, BANNER, SIGNPOST)) return false;
      contact_shadow(x, y, 9, 84);
      contact_shadow(x + 112, y, 9, 84);
    }

  // The ninth banner is cropped by the top of the picture. Its two
  // feet survive just beyond the fence on the high bank.
  if (s_silent && !circuit_sign(1704, 128, 96, banner, banner, BANNER, SIGNPOST)) return false;
  if (s_two_five) return true; // no flags flanking the stripe

  // The finish flags face the approaching rider. On the left post
  // the plaque overhangs to the left, with the lettering still upright.
  enum { FLAG_W = 32 };
  const int rows = s_storm ? 104 : 96;
  u8 *flag = keep(2 * FLAG_W * rows);
  if (!flag) return false;
  for (int i = 0; i < FLAG_W; i++)
    for (int h = 0; h < rows; h++) {
      const int c = standing(s_circuit->flag_u + i, s_circuit->flag_v + i / 2 - h);
      flag[i * rows + h] = c >= 65 && c <= 79 ? c : 0;
    }
  u8 *left = flag + FLAG_W * rows;
  for (int i = 0; i < FLAG_W; i++)
    for (int h = 0; h < rows; h++) {
      const bool letters = h >= rows - 48 && h <= rows - 40 && i >= 5 && i <= 27;
      const int col = letters ? i - 1 : FLAG_W - 1 - i;
      left[i * rows + h] = flag[col * rows + h];
    }
  const int x = s_circuit->finish_x, y = s_circuit->finish_y, z = s_circuit->finish_z;
  const int offset = s_circuit->half_width + (s_valley ? 0 : s_silent ? -4 : 4);
  return circuit_sign(x + offset, y, z, flag, left, FLAG_W, rows) &&
         circuit_sign(x - offset - FLAG_W, y, z, left, flag, FLAG_W, rows);
}

// Spike plates on Two & Five, Crown Circuit and Dragon's Valley.
// Each pair shares a road patch. Taper the tooth in both axes so it
// still has a lit face when viewed from the preceding turn.
static bool circuit_spikes(void) {
  enum { WIDTH = 7, HEIGHT = 10 };
  u8 *tooth = keep(WIDTH * WIDTH * HEIGHT);
  if (!tooth) return false;
  for (int j = 0; j < WIDTH; j++)
    for (int i = 0; i < WIDTH; i++) {
      const int dx = i - WIDTH / 2, dy = j - WIDTH / 2;
      const int radius = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
      u8 *line = tooth + (j * WIDTH + i) * HEIGHT;
      const int face = !radius ? 87 : abs(dx) == abs(dy) ? 81 :
                       dx == -radius ? 85 : dy == -radius ? 86 : dx == radius ? 82 : 83;
      for (int h = 0; h < HEIGHT; h++)
        line[h] = 2 * radius * HEIGHT > WIDTH * (HEIGHT - h) ? 0 : face;
    }
  for (int cy = 0; cy < GRID; cy++)
    for (int cx = 0; cx < GRID; cx++) {
      if ((s_map[cy * GRID + cx] & 15) != 5) continue;
      for (int k = 0; k < 2; k++) {
        const int x = cx * PATCH + k * 8 + 4, y = cy * PATCH + 8;
        contact_shadow(x, y, 6, 124);
        for (int j = 0; j < WIDTH; j++)
          for (int i = 0; i < WIDTH; i++)
            if (!built(x + i - WIDTH / 2, y + j - WIDTH / 2, 0, 1, 0,
                       tooth + (j * WIDTH + i) * HEIGHT, HEIGHT, 0, 0, 0)) return false;
      }
    }
  return true;
}

static bool dirt_circuit(void) {
  circuit_road();
  return circuit_bales() && circuit_fences() && circuit_kerbs() && (!s_silent || silent_terraces()) &&
         (!(s_two_five || s_crown || s_valley) || circuit_spikes()) && circuit_signs();
}

// ---- The suspended bases -----------------------------------------------------------------------
// A single suspended track. The original drawing already contains
// both the rail and the truss below it on the near side. They have
// different heights and must follow the same edge around every bend.
static u8 s_base_truss[PIECE][64], s_base_lift[64][64];

static bool base_rails(void) {
  s_pipes = 0;
  // One full bay clear of signs and ramps on each course. Take the
  // pipe from the far edge and the steelwork from the near one.
  const int rail_x = s_saturn || s_mars ? 1536 : s_jupiter ? 384 : s_venus ? 1408 : 1344;
  const int rail_y = s_jupiter ? 512 : s_venus ? 1856 : s_mercury || s_saturn || s_mars ? 1792 : 1536;
  const int rail_z = s_jupiter ? 192 : s_mars ? 160 : s_venus || s_saturn ? 128 : 64;
  const int girder_y = rail_y + 128;
  enum { RAIL_H = 40 };
  u8 *bay = keep(PIECE * RAIL_H);
  if (!bay) return false;
  s_wall = (Piece){(u32)(bay - s_pixels_up), RAIL_H, true};
  s_skirt.h = 0;
  for (int i = 0; i < PIECE; i++) {
    for (int h = 0; h < RAIL_H; h++) {
      // The top faces of the brackets recede to the left in the
      // isometric picture. Straighten them above the pipe.
      const int x = rail_x + ((i - (h > 27 ? h - 27 : 0)) & (PIECE - 1));
      const int c = standing(x + rail_y, LEVEL + ((rail_y - x) >> 1) - rail_z - h);
      bay[i * RAIL_H + h] = c >= 33 && c <= 47 ? c : 0;
    }
    for (int h = 0; h < 64; h++) {
      const int x = rail_x + i;
      s_base_truss[i][h] = standing(x + girder_y, LEVEL + ((girder_y - x) >> 1) - rail_z + 20 + h);
      if (s_venus) {
        const int sx = VENUS_LEFT + i;
        s_base_lift[i][h] = ground(sx + 448, LEVEL + ((448 - sx) >> 1) - VENUS_LOW - h);
      } else if (!s_fans && !s_jupiter) {
        const int y = 1536 + i;
        s_base_lift[i][h] = ground(1216 + y, LEVEL + ((y - 1216) >> 1) - h);
      }
    }
  }
  if (!walls(0, false)) return false;
  // The launch ramp meets the lower straight in plan, 160 units
  // above it. Continue the lower pipe under the lip of the jump.
  if (s_mars)
    for (int y = 512; y < 640; y += PATCH)
      if (!pipe_edge(1472, y + PATCH / 2, 0, PATCH, 1, 0)) return false;
  return true;
}

// The rails join the midpoints of adjacent patch edges. Chamfer
// the floor along the very same diagonals. On the outside of a
// bend the middle of a diagonal can sit over an empty patch.
static void base_corners(void) {
  for (int cy = 1; cy < GRID - 1; cy++)
    for (int cx = 1; cx < GRID - 1; cx++) {
      const bool road = is_ground(cx, cy);
      for (int dy = -1; dy <= 1; dy += 2)
        for (int dx = -1; dx <= 1; dx += 2) {
          if (is_ground(cx + dx, cy) == road || is_ground(cx, cy + dy) == road) continue;
          const int x = cx * PATCH + (dx > 0 ? PATCH - 1 : 0);
          const int y = cy * PATCH + (dy > 0 ? PATCH - 1 : 0);
          const int level = road ? 2 * BASE_FLOOR : s_low[y * WORLD + x + dx];
          for (int j = 0; j < PATCH / 2; j++)
            for (int i = 0; i + j < PATCH / 2; i++) {
              const int at = (y - j * dy) * WORLD + x - i * dx;
              s_low[at] = (s16)level;
              s_column[at] = road ? (u8)s_void : 68;
            }
        }
    }
}

static void moon_deck(void) {
  // The collision map skips the glowing grate under the jump. It
  // still has a visible floor and uninterrupted rails on both sides.
  // Change only the view's copy of this strip.
  for (int cy = 1536 / PATCH; cy < 1664 / PATCH; cy++)
    for (int cx = 768 / PATCH; cx < 1040 / PATCH; cx++) s_map[cy * GRID + cx] = 1;

  for (int y = 0; y < WORLD; y++)
    for (int x = 0; x < WORLD; x++) {
      const int at = y * WORLD + x;
      if (!is_ground(x / PATCH, y / PATCH)) {
        s_low[at] = 2 * BASE_FLOOR;
        s_column[at] = (u8)s_void;
        continue;
      }
      int sx = x;
      if (y >= 1536 && y < 1664) {
        if (x >= 704 && x < 768) {
          // The second ramp covers part of the floor behind it.
          // Both ramps use the same blue surface and edge markings.
          sx = x - 256;
        } else if (x >= 768 && x < 1040) {
          s_low[at] = 0;
          sx = x < 784 ? 1048 : 928 + (x & 15);
        } else if (x >= 1216 && x < 1280) {
          // The fans throw the bike up a vertical face. The arrows
          // belong on that face, with the finish deck flat above it.
          s_low[at] = 128;
        }
      }
      const int h = s_low[y * WORLD + sx] / 2;
      int c = ground(sx + y, LEVEL + ((y - sx) >> 1) - h);
      // Keep the expansion joints, warning triangles and start line.
      // The pink girders and orange pipe belong to the side of the deck.
      if (y >= 1536 && y < 1664 && x >= 624 && x < 1216) {
        if (c < 66 && c != 43) c = 68;
      } else if (c < 66 || c > 79) c = 68;
      if (x >= 1530 && x < 1542 && y >= 1536 && y < 1664 && (y & 31) >= 3 && (y & 31) < 30)
        c = x == 1530 || x == 1541 ? 78 : 71;
      s_column[at] = (u8)c;
    }
}

// Pits opposite the fans record where a rider falls. Leave the edge
// open and the space below it clear for the recovery crane.
static void base_gaps(int from_y) {
  for (int i = from_y / PATCH * GRID; i < GRID * GRID; i++) {
    if ((s_map[i] & 15) != PIT) continue;
    s_map[i] = 0;
    s_pit[i] = 1;
  }
}

// The last ramp on Mercury launches over the grating. The collision
// map leaves the first few rows of grate at the level of the rider.
static void mercury_deck(void) {
  base_gaps(256);
  for (int cy = 128 / PATCH; cy < 256 / PATCH; cy++)
    for (int cx = 768 / PATCH; cx < 1040 / PATCH; cx++) s_map[cy * GRID + cx] = 1;

  for (int y = 0; y < WORLD; y++)
    for (int x = 0; x < WORLD; x++) {
      const int at = y * WORLD + x;
      const int kind = s_map[y / PATCH * GRID + x / PATCH] & 15;
      if (!kind) {
        s_low[at] = 2 * BASE_FLOOR;
        s_column[at] = (u8)s_void;
        continue;
      }
      int sx = x;
      const bool jump = y >= 128 && y < 256;
      const bool grate = jump && x >= 768 && x < 1040;
      if (grate) {
        // Repeat an unobscured row of lamps under the lip.
        s_low[at] = 0;
        sx = 928 + (x & 15);
      } else if (jump && x >= 704 && x < 768) {
        // The near girder hides the right half of the launch ramp.
        sx = x - 256;
      }
      const int h = s_low[y * WORLD + sx] / 2;
      int c = ground(sx + y, LEVEL + ((y - sx) >> 1) - h);
      if (grate) {
        if (c < 97 || y < 144) c = 68;
      } else if (kind != PAINTED && (c < 66 || c > 79)) {
        // Only the boost arrows use the fan palette on the deck.
        c = kind == 9 ? 67 : kind == 8 ? 69 : 68;
      }
      // Black and yellow stripes mark the unguarded sides. Keep
      // their width on the deck independent of the viewing angle.
      if ((x >= 1536 && x < 1546 && y >= 976 && y < 1296) ||
          (x >= 1792 && x < 1802 && y >= 1536 && y < 1680))
        c = (y + x / 2) & 8 ? 59 : 51;
      s_column[at] = (u8)c;
    }
}

static void venus_deck(void) {
  base_gaps(0);
  for (int y = 0; y < WORLD; y++)
    for (int x = 0; x < WORLD; x++) {
      const int at = y * WORLD + x;
      const int kind = s_map[y / PATCH * GRID + x / PATCH] & 15;
      if (!kind) {
        s_low[at] = 2 * BASE_FLOOR;
        s_column[at] = (u8)s_void;
        continue;
      }
      // Start stripe, joints, warning triangles and grades all belong
      // to the lower layer. Only the six upward-facing fans belong on
      // the deck. Other fans are mounted vertically outside the lane.
      int c = ground(x + y, LEVEL + ((y - x - s_low[at]) >> 1));
      const bool straight = x >= VENUS_LEFT && x < VENUS_RIGHT;
      const bool lift = straight && y >= 448 && y < 576;
      if ((c < 66 || c > 79) && !(lift && c >= 113))
        c = kind == 8 ? 69 : kind == 9 || kind == 10 ? 67 : 68;
      if ((straight && y >= 704 && y < 1472 && (x < VENUS_LEFT + 10 || x >= VENUS_RIGHT - 10)) ||
          (y >= 1024 && y < 1088 && x >= 1718 && x < 1728) ||
          (y >= 1472 && y < 1536 && x >= 1344 && x < 1354))
        c = (y + x / 2) & 8 ? 59 : 51;
      s_column[at] = (u8)c;
    }
}

// The long descent from Jupiter's starting deck drops 192 units.
// Read each joint at its actual height, keeping the inset lights on
// the lowest straight but leaving girders and pipes to the edges.
static void jupiter_deck(void) {
  for (int y = 0; y < WORLD; y++)
    for (int x = 0; x < WORLD; x++) {
      const int at = y * WORLD + x, kind = s_map[y / PATCH * GRID + x / PATCH] & 15;
      if (!kind) {
        s_low[at] = 2 * BASE_FLOOR;
        s_column[at] = (u8)s_void;
        continue;
      }
      int c = ground(x + y, LEVEL + ((y - x - s_low[at]) >> 1));
      const bool lights = y >= 1408 && y < 1536 && x >= 608 && x < 1072;
      if (c < (lights ? 65 : 66) || c > 79)
        c = kind == 8 ? 69 : kind == 10 ? 67 : 68;
      // Keep all four dashes visible as the bike crosses the stripe.
      if (x >= 1536 && x < 1664 && y >= 634 && y < 646 && (x & 31) >= 3 && (x & 31) < 30)
        c = y == 634 || y == 645 ? 78 : 71;
      s_column[at] = (u8)c;
    }
}

// The jump lips are carried on separate uprights. The bumpers
// have a shorter support under each bay, with space between.
enum { BASE_LIP, BASE_BUFFER, BASE_SPAN = 2 * PIECE };
static u8 s_base_side[2][BASE_SPAN][BASE_SPAN];

static void base_supports(int lip_x, int lip_y, int lip_z, int buffer_x, int buffer_z) {
  for (int i = 0; i < BASE_SPAN; i++)
    for (int h = 0; h < BASE_SPAN; h++) {
      const int lip = circuit_pixel(lip_x, lip_y + i, 2 * (lip_z - h));
      const int strut = circuit_pixel(buffer_x, 1024 + i, 2 * (buffer_z - h));
      s_base_side[BASE_LIP][i][h] = lip >= 33 && lip <= 47 ? lip : 0;
      s_base_side[BASE_BUFFER][i][h] = strut >= 33 && strut <= 63 ? strut : 0;
    }
}

static void saturn_deck(void) {
  // Both jumps and the unguarded drop opposite the fans use pit
  // patches. None should sprout a floor or a rail below the rider.
  base_gaps(0);
  base_supports(1152, 384, 160, 1536, 128);

  for (int y = 0; y < WORLD; y++)
    for (int x = 0; x < WORLD; x++) {
      const int at = y * WORLD + x, kind = s_map[y / PATCH * GRID + x / PATCH] & 15;
      if (!kind) {
        s_low[at] = 2 * BASE_FLOOR;
        s_column[at] = (u8)s_void;
        continue;
      }
      // The left halves of both jumps and one group of boost arrows
      // cover other scenery on the lower layer. Keep the cycling
      // colours of the chevrons, but leave the fans off the road.
      const int u = x + y, v = LEVEL + ((y - x - s_low[at]) >> 1);
      int c = ground(u, v);
      const bool lights = x >= 128 && x < 256 && y >= 1152 && y < 1792;
      if (saturn_ramp(x, y) && x < 768) c = standing(u, v);
      if (kind == PAINTED) {
        const int ink = standing(u, v);
        if (ink >= 113) c = ink;
      }
      if ((c < (lights ? 65 : 66) || c > 79) && !(kind == PAINTED && c >= 113))
        c = kind == 8 ? 69 : kind == 10 ? 67 : 68;
      // The alternating stripes cap the five steel bays at the drop.
      if (x >= 1536 && x < 1552 && y >= 1024 && y < 1344)
        c = ((y + x / 2) & 8) ? 59 : 51;
      if (x >= 1594 && x < 1606 && y >= 1792 && y < 1920 && (y & 31) >= 3 && (y & 31) < 30)
        c = x == 1594 || x == 1605 ? 78 : 71;
      s_column[at] = (u8)c;
    }
}

// Mars has two west-facing jumps. The higher one crosses the first
// straight, the lower one is a shortcut over an open pit. The jump in
// the opposite direction has a bed of lights underneath it instead.
static void mars_deck(void) {
  base_gaps(0);
  for (int cy = 1792 / PATCH; cy < 1920 / PATCH; cy++)
    for (int cx = 768 / PATCH; cx < 1024 / PATCH; cx++) {
      s_map[cy * GRID + cx] = 1;
      s_pit[cy * GRID + cx] = 0;
    }
  // The seven striped bays start one patch before the fall trigger.
  // Stop the pipe at their edge, clear of the bike during a rescue.
  s_pit[1024 / PATCH * GRID + 1792 / PATCH - 1] = 1;
  base_supports(1472, 512, 192, 1792, 160);

  for (int y = 0; y < WORLD; y++)
    for (int x = 0; x < WORLD; x++) {
      const int at = y * WORLD + x, kind = s_map[y / PATCH * GRID + x / PATCH] & 15;
      if (!kind) {
        s_low[at] = 2 * BASE_FLOOR;
        s_column[at] = (u8)s_void;
        continue;
      }
      // The first patch of the climb is marked flat. Continue the
      // grade down to the road instead of exposing an eight-unit step.
      if (x >= 384 && x < 400 && y >= 1792 && y < 1920) s_low[at] = (s16)(64 + x - 384);
      if (x >= 768 && x < 1024 && y >= 1792 && y < 1920) {
        // The ramp hides the first rows. Repeat a clear row of lamps.
        const int sx = 928 + (x & 15);
        s_low[at] = 0;
        s_column[at] = y < 1808 ? 68 : (u8)ground(sx + y, LEVEL + ((y - sx) >> 1));
        continue;
      }
      const int u = x + y, v = LEVEL + ((y - x - s_low[at]) >> 1);
      const bool descent = y >= 512 && y < 640 && x >= 768 && x < 1152;
      const bool lights = (x >= 1536 && x < 1664 && y >= 1152 && y < 1408) ||
                          (x >= 1136 && x < 1264 && y >= 1216 && y < 1456);
      // The long descent is entirely on the top layer. The two
      // boost arrows and the inset lights are on the lower layer.
      int c = descent ? standing(u, v) : ground(u, v);
      if ((c < (lights ? 65 : 66) || c > 79) && !(kind == PAINTED && c >= 113))
        c = kind == 8 ? 69 : kind == 10 ? 67 : 68;
      if ((x >= 1344 && x < 1356 && y >= 384 && y < 704) ||
          (x >= 1792 && x < 1804 && y >= 1024 && y < 1472) ||
          (x >= 500 && x < 512 && y >= 832 && y < 960))
        c = (y + x / 2) & 8 ? 59 : 51;
      if (kind == 10 && x >= 1024) {
        // The shortcut starts half a lane out of phase with the high jump.
        const int across = y - (x < 1088 ? 832 : 512);
        if (across < 3 || across >= 125) c = 41;
      }
      if (x >= 1018 && x < 1030 && y >= 128 && y < 256 && (y & 31) >= 3 && (y & 31) < 30)
        c = x == 1018 || x == 1029 ? 78 : 71;
      s_column[at] = (u8)c;
    }
}

// Side fans blow across the track. The drawing of a fan extends
// below the edge of the road. Set its foot on the deck and give
// the casing solid ends so it also reads from along the straight.
static bool base_fans(void) {
  enum { WIDTH = 56, HEIGHT = 52, DEPTH = 12 };
  const int u = s_fans->x + s_fans->y;
  const int v = LEVEL + (s_fans->y - s_fans->x) / 2 - s_fans->z + 8;
  u8 *face = keep((WIDTH + DEPTH) * HEIGHT);
  if (!face) return false;
  for (int i = 0; i < WIDTH; i++)
    for (int h = 0; h < HEIGHT; h++) {
      const int dx = i - WIDTH / 2, dh = h - HEIGHT / 2, r2 = dx * dx + dh * dh;
      const int edge = i < WIDTH / 2 ? i : WIDTH - 1 - i;
      int c;
      if (r2 < 17 * 17) {
        // The rotor is foreshortened in the isometric layers. Read
        // straight across the blades, keeping their cycling palette.
        const int col = 24 + 3 * dx / 4;
        c = standing(u + col, v + 12 - h);
        if (c < 124) c = 66;
        if (r2 < 10) c = dh < 0 ? 67 : 71;
      } else if (r2 < 19 * 19) c = dh < dx ? 70 : 65;
      else if (edge < 10) {
        // Both pipes have the intact elbow from the left of the fan.
        c = standing(u + edge, v + edge / 2 - h);
        if (c < 65) c = 0;
      } else c = h >= 50 ? 71 : h >= 47 ? 70 : h < 4 ? 67 : 69;
      face[i * HEIGHT + h] = (u8)c;
    }
  for (int i = 0; i < DEPTH; i++)
    for (int h = 0; h < HEIGHT; h++)
      face[(WIDTH + i) * HEIGHT + h] = face[(3 + i / 2) * HEIGHT + h];
  for (const Fan *f = s_fans; f->out; f++) {
    const int x = f->x, y = f->y + (PIECE - WIDTH) / 2;
    for (int i = 0; i < WIDTH; i++)
      if (!built(x, y + i, f->z, 0, 1, face + i * HEIGHT, HEIGHT, 0, 0, 0)) return false;
    for (int i = 0; i < DEPTH; i++)
      for (int side = 0; side < 2; side++)
        if (!built(x + i * f->out, y + (side ? WIDTH - 5 : 4), f->z, f->out, 0,
                   face + (WIDTH + i) * HEIGHT, HEIGHT, 48, 0, 0)) return false;
  }
  return true;
}

static bool suspended_base(void) {
  s_void = 65;
  if (s_mars) mars_deck();
  else if (s_saturn) saturn_deck();
  else if (s_jupiter) jupiter_deck();
  else if (s_venus) venus_deck();
  else if (s_mercury) mercury_deck();
  else moon_deck();
  base_corners();
  if (!base_rails() || (s_fans && !base_fans()) || !towers() || !signs()) return false;
  memset(s_column + WORLD * WORLD, 0, (size_t)WORLD * WORLD);
  for (int i = 0; i < s_pipes; i++)
    contact_shadow((int)s_pipe[i].x, (int)s_pipe[i].y, 12, s_pipe[i].post ? 108 : 64);
  for (int i = 0; i < s_runs; i += 4)
    contact_shadow((int)s_run[i].x, (int)s_run[i].y, 10, 64);
  for (int i = 0; i < s_towers; i++) {
    const int mid = s_tower[i].u / 2 + TOWER_W * 2, d = s_tower[i].foot - LEVEL;
    contact_shadow(mid - d, mid + d, 40, 100);
  }
  for (int i = 0; i < s_signs; i++) {
    const Sign *o = &s_sign[i];
    for (int d = 0; d < SIGN_FOOT; d += 4)
      contact_shadow(o->x + (o->turned ? d : 0), o->y - (o->turned ? 0 : d), d < 48 ? 8 : 16, 48);
  }
  return stand_towers() && stand_signs();
}

// ---- Broken Overpass ---------------------------------------------------------------------------
// The second city has one high viaduct and a separate jump over
// the dirt. The three wooden ramps on the way home alternate lanes.
// Sample the boards on the slope, leaving the level street next to
// each one in the lower layer.
enum { VIADUCT = 112, FASCIA = 40, LIP = 1344, LIP_H = 96 };
static u8 s_fascia[PANEL_W][FASCIA];

// Repeat a clear stretch of the lot under the girders and beyond the map.
static int overpass_pavement(int x, int y) {
  const int sx = 416 + (x & 255), sy = 400 + (y & 255);
  return ground(sx + sy, LEVEL + ((sy - sx) >> 1));
}

static bool overpass_deck(int x, int y) {
  return (x >= 800 && x < 1216 && y >= 64 && y < 176 && x - y < 1120) ||
         (x >= 1104 && x < 1216 && y >= 176 && y < 816 && x - y >= 320) ||
         (x >= 1216 && x < 1536 && y >= 704 && y < 816);
}

static void overpass_road(void) {
  memset(s_column + WORLD * WORLD, 0, WORLD * WORLD);
  for (int i = 0; i < PANEL_W; i++) {
    const int y = 176 + i;
    for (int h = 0; h < FASCIA; h++)
      s_fascia[i][h] = standing(1104 + y, LEVEL + ((y - 1104) >> 1) - VIADUCT + h);
  }
  for (int i = 0; i < BOARD_L; i++)
    for (int j = 0; j < BOARD_W; j++) {
      const int x = 448 + i, y = 1728 + j, h2 = i < 64 ? i : BOARD_L - i;
      const int c = standing(x + y, LEVEL + ((y - x - h2) >> 1));
      s_boards[i][j] = c >= 97 && c <= 103 ? c : i < 64 ? 102 : 100;
    }

  for (int y = 0; y < WORLD; y++)
    for (int x = 0; x < WORLD; x++) {
      const int at = y * WORLD + x;
      const int kind = s_map[(y / PATCH) * GRID + x / PATCH] & 15;
      int c = ground(x + y, LEVEL + ((y - x) >> 1));
      const bool jump = x >= 1680 && x < 1792 && y >= 1152 && y < LIP;
      if (overpass_deck(x, y) || jump) {
        // The lane markings, cracks and expansion joints switch layers
        // partway up the hill. Trace both layers at the deck height before
        // the houses are lifted out. Fill in the asphalt behind the roofs.
        const int u = x + y, v = LEVEL + ((y - x - s_low[at]) >> 1);
        c = standing(u, v);
        if (!c) c = ground(u, v);
        if (c < 33 || (c > 39 && c != 46)) c = jump || x >= 1312 ? 35 : 36;
      } else if (y >= 1728 && y < 1856 && x >= 448 && x < 1088) {
        const int i = x >= 960 ? x - 960 : x >= 704 ? x - 704 : x - 448;
        const int j = y - (x >= 704 && x < 832 ? 1792 : 1728);
        if (i < BOARD_L && (unsigned)j < BOARD_W) c = s_boards[i][j];
        else s_low[at] = 0;
      } else if ((!kind && x >= 800 && x < 1650 && y < 832) ||
                 (x >= 1104 && x < 1216 && y >= 64 && y < 816) ||
                 (x >= 1664 && x < 1896 && y >= 1152 && y < 1408)) {
        // Cut the outside corners diagonally to meet the painted kerbs.
        s_low[at] = 0;
        c = overpass_pavement(x, y);
      } else if (c < 33 || c > 46) c = kind == 2 ? 42 : kind ? 36 : 37;
      s_column[at] = (u8)c;
    }
}

// ---- Snake City and Sunset City -----------------------------------------------------------------
// Both approaches climb towards +x. At the crossing, a single collision
// patch describes two streets. Keep the deck and the road in its shadow
// separate even where the picture switches layers halfway across the span.
enum { BRIDGE_HEIGHT = 128, BRIDGE_KERB = 8, GIRDER = 24, SOFFIT = BRIDGE_HEIGHT - GIRDER };

static bool bridge_span(int x, int y) {
  if (s_sunset) return x >= 896 && x < 1024 && y >= 240 && y < 1088;
  return x >= 1024 && x < 1152 && y >= 752 && y < 1792;
}

static int bridge_pavement(int x, int y) {
  const int sx = 352 + (x & 255), sy = 896 + (y & 255);
  const int c = ground(sx + sy, LEVEL + ((sy - sx) >> 1));
  return c >= 33 && c <= 39 ? c : 37;
}

// Sunset City's first ramp joins the long span. Its second ramp
// launches across the lower street, with a square drop at the far end
// of the landing deck. Heights here are in half units, as in s_high.
static int sunset_rise(int x) {
  if (x < 672) return x - 416;
  if (x >= 1248 && x <= 1344) return 2 * BRIDGE_HEIGHT + x - 1248;
  return 2 * BRIDGE_HEIGHT;
}

static bool sunset_deck(int x, int y) {
  if (y >= 128 && y < 240) return x >= 416 && x < 1024 && x - y < 848;
  if (bridge_span(x, y)) return true;
  if (y >= 1088 && y < 1200)
    return (x >= 896 && x < 1344 && y - x < 272) || (x >= 1472 && x < 1920 && x - y < 816);
  return x >= 1792 && x < 1920 && y >= 1200 && y < 1472;
}

// Keep the lane below the crossing independent of its roof. The lower
// picture contains a second, offset copy of the raised road and pieces
// of the neighbouring buildings. Copy uninterrupted paint from the same
// straight, an integral number of dash periods away.
static int sunset_below(int x, int y) {
  if (y >= 512 && y < 640 && x >= 896 && x < 1152) {
    const int sx = 640 + (x & 127);
    return ground(sx + y, LEVEL + ((y - sx) >> 1));
  }
  if (x >= 1344 && x < 1472 && y >= 928 && y < 1152) {
    const int sy = 832 + (y & 63);
    return ground(x + sy, LEVEL + ((sy - x) >> 1));
  }
  return bridge_pavement(x, y);
}

static void sunset_road(void) {
  s_between = BRIDGE_HEIGHT / 2;
  memset(s_column + WORLD * WORLD, 0, WORLD * WORLD);
  for (int k = 0; k < BEAM_H; k++)
    for (int i = 0; i < BAY; i++) s_amber[k][i] = standing(1096 + i, 448 + k);
  for (int i = 0; i < PANEL_W; i++) {
    const int x = 1088 + i;
    for (int k = 0; k < GIRDER; k++)
      s_fascia[i][k] = standing(x + 1200, LEVEL + ((1200 - x) >> 1) - BRIDGE_HEIGHT + k);
  }
  for (int y = 0; y < WORLD; y++)
    for (int x = 0; x < WORLD; x++) {
      const int at = y * WORLD + x, kind = s_map[(y / PATCH) * GRID + x / PATCH] & 15;
      const int u = x + y;
      s_low[at] = s_upper[at] = 0;
      int c;
      if (sunset_deck(x, y)) {
        const int rise = sunset_rise(x), v = LEVEL + ((y - x - rise) >> 1);
        s_upper[at] = (s16)rise;
        if (!bridge_span(x, y)) s_low[at] = (s16)rise;
        // The small launch ramp and the patched middle of the bridge
        // live in the foreground layer. The first climb is on the other.
        const bool launch = x >= 1248 && x < 1344;
        const bool patched = x < 1024 && y >= 512 && y < 800;
        c = launch || patched ? standing(u, v) : ground(u, v);
        if (c < 33 || c > 39) c = launch || rise < 2 * BRIDGE_HEIGHT ? 37 : 36;
        if (bridge_span(x, y) && (x < 904 || x >= 1016)) c = 35;
        if (launch || rise < 2 * BRIDGE_HEIGHT) {
          const int across = y - (launch ? 1088 : 128);
          if (across < 4 || across >= 108) c = 35;
        }
      } else if ((x >= 1024 && x < 1152 && y >= 512 && y < 640) ||
                 (x >= 1344 && x < 1472 && y >= 928 && y < 1152)) {
        c = sunset_below(x, y);
      } else if (!kind) {
        c = bridge_pavement(x, y);
      } else if (x >= 451 && x < 467 && y >= 512 && y < 640) {
        c = x == 451 || x == 466 || ((x ^ y) & 8) ? 33 : 39;
      } else {
        c = ground(u, LEVEL + ((y - x) >> 1));
        if (c < 33 || c > 46) c = kind == 2 ? 42 : 36;
      }
      s_column[at] = (u8)c;
    }
}

static int bridge_below(int x, int y) {
  if (s_sunset) return sunset_below(x, y);
  // The missing stretch has the same joints and lane paint as its
  // neighbour, exactly two dash periods to the west.
  if (y >= 1280 && y < 1408) return s_column[y * WORLD + 768 + (x & 127)];
  return bridge_pavement(x, y);
}

static void snake_road(void) {
  s_between = BRIDGE_HEIGHT / 2;
  memset(s_column + WORLD * WORLD, 0, WORLD * WORLD);
  for (int i = 0; i < BAY; i++) {
    const int y = 1184 + i;
    for (int k = 0; k < BEAM_H; k++)
      s_amber[k][i] = standing(1152 + y, LEVEL + ((y - 1152) >> 1) - BRIDGE_HEIGHT - 32 + k);
  }
  for (int i = 0; i < PANEL_W; i++) {
    const int y = 1568 + i;
    for (int h = 0; h < GIRDER; h++)
      s_fascia[i][h] = standing(1024 + y, LEVEL + ((y - 1024) >> 1) - BRIDGE_HEIGHT + h);
  }
  for (int y = 0; y < WORLD; y++)
    for (int x = 0; x < WORLD; x++) {
      const int at = y * WORLD + x, kind = s_map[(y / PATCH) * GRID + x / PATCH] & 15;
      const bool span = bridge_span(x, y);
      const bool north = x >= 480 && x < 1152 && y >= 640 && y < 752 && x - y < 480;
      const bool south = x >= 608 && x < 1152 && y >= 1792 && y < 1904 && x + y < 3008;
      int c = ground(x + y, LEVEL + ((y - x) >> 1));
      s_low[at] = s_upper[at] = 0;
      if (north || span || south) {
        int rise = span ? 2 * BRIDGE_HEIGHT : x - (north ? 480 : 608);
        if (rise > 2 * BRIDGE_HEIGHT) rise = 2 * BRIDGE_HEIGHT;
        s_upper[at] = (s16)rise;
        if (!span) s_low[at] = (s16)rise;
        const int u = x + y, v = LEVEL + ((y - x - rise) >> 1);
        c = ground(u, v);
        if (span && y >= 1248 && y < 1440) {
          const int upper = standing(u, v);
          if (upper) c = upper;
        }
        if (c < 33 || c > 39) c = rise < 2 * BRIDGE_HEIGHT ? 37 : 36;
        // The isometric tiles leave triangular glimpses of the lot
        // along either edge of the span, inside the kerbs.
        if (span && (x < 1040 || x >= 1136)) c = x < 1028 || x >= 1148 ? 35 : 36;
        if (rise < 2 * BRIDGE_HEIGHT) {
          const int across = y - (north ? 640 : 1792);
          if (across < 4 || across >= 108) c = 35;
        }
      } else if (x >= 1152 && x < 1312 && y >= 1280 && y < 1408) {
        c = bridge_below(x, y);
      } else if (!kind && ((x >= 480 && x < 1296 && y >= 512 && y < 752) ||
                           (x >= 1024 && x < 1296 && y >= 752 && y < 1792) ||
                           (x >= 608 && x < 1296 && y >= 1664 && y < 1904))) {
        // Erase the offset second copy of the climb left in the lot.
        c = bridge_pavement(x, y);
      } else if (x >= 1024 && x < 1040 && y >= 128 && y < 256) {
        c = x == 1024 || x == 1039 || ((x ^ y) & 8) ? 33 : 39;
      } else if (c < 33 || c > 46) c = kind == 2 ? 42 : kind ? 36 : 37;
      s_column[at] = (u8)c;
    }
}

// Some lamps are hidden behind buildings in the original view.
// Take one whole lamp, then point each arm towards its street.
static bool city_lights(void) {
  enum { LAMP_W = 32, LAMP_H = 80 };
  u8 *lamp = keep(LAMP_W * LAMP_H);
  if (!lamp) return false;
  for (int i = 0; i < LAMP_W; i++)
    for (int h = 0; h < LAMP_H; h++) {
      const int c = s_sunset ? standing(2424 + i, 1199 - h) : s_snake ? standing(2016 + i, 383 - h) :
                    s_twin ? standing(2272 + i, 383 - h) : s_corner ? standing(2144 + i, 319 - h) :
                    standing(640 + i, 1311 - h);
      lamp[i * LAMP_H + h] = c / 16 == 5 ? c : 0;
    }
  static const int corner[][4] = {
    {1648,240,0,-1}, {1776,368,1,0}, {1776,560,1,0}, {1928,960,-1,0},
    {1168,1680,0,-1}, {912,1680,0,-1}, {592,1680,0,-1}
  };
  static const int overpass[][4] = {
    {40,608,1,0}, {40,736,1,0}, {40,928,1,0}, {464,208,0,-1}, {656,208,0,-1},
    {1664,944,1,0}, {1216,256,-1,0}, {1216,384,-1,0}, {1216,512,-1,0},
    {1104,384,1,0}, {1104,768,1,0}
  };
  static const int twin[][4] = {
    {1776,496,1,0}, {1776,688,1,0}, {1776,816,1,0}, {1616,272,0,-1}, {1488,272,0,-1}, {1360,272,0,-1},
    {264,1152,-1,0}, {272,1616,0,-1}, {400,1616,0,-1}, {528,1616,0,-1}, {656,1616,0,-1}, {784,1616,0,-1},
    {1000,1632,-1,0}, {976,1808,0,-1}, {1152,1656,0,1}, {1360,1808,0,-1},
    {1928,1664,-1,0}, {1928,1344,-1,0}, {1928,1216,-1,0}
  };
  static const int snake[][4] = {
    {1424,272,0,-1}, {1296,272,0,-1}, {1168,272,0,-1}, {656,272,0,-1}, {464,272,0,-1},
    {112,624,1,0}, {272,784,0,-1}, {912,752,0,-1},
    {1024,992,1,0}, {1024,1120,1,0}, {1024,1248,1,0}, {1152,1248,-1,0},
    {1552,1424,0,-1}, {1872,1072,0,1}, {1648,624,1,0}, {1648,496,1,0}, {1648,368,1,0}, {1808,368,-1,0}
  };
  static const int sunset[][4] = {
    {112,272,1,0}, {272,368,-1,0}, {528,656,0,-1}, {272,656,0,-1},
    {752,240,0,-1}, {880,240,0,-1}, {896,288,1,0}, {896,480,1,0}, {1024,480,-1,0},
    {1008,1200,0,-1}, {1504,1088,0,1}, {1504,1200,0,-1}, {1792,1440,1,0}, {1920,1440,-1,0},
    {1360,1776,0,1}, {1040,1776,0,1}, {720,1936,0,-1}, {976,1552,0,-1}, {1296,1552,0,-1},
    {1040,1392,0,1}, {1328,1392,0,1}, {1648,688,0,1}, {1808,496,-1,0}
  };
  const int (*lights)[4] = s_sunset ? sunset : s_snake ? snake : s_twin ? twin : s_corner ? corner : overpass;
  const int count = (s_sunset ? sizeof sunset : s_snake ? sizeof snake : s_twin ? sizeof twin :
                     s_corner ? sizeof corner : sizeof overpass) / sizeof *lights;
  for (int n = 0; n < count; n++) {
    const int *p = lights[n];
    const int z = s_sunset && sunset_deck(p[0] + p[2], p[1] + p[3]) ? BRIDGE_HEIGHT :
                  s_snake && (p[0] == 1024 || p[0] == 1152 || p[1] == 752) ? BRIDGE_HEIGHT :
                  s_overpass && (p[0] == 1104 || p[0] == 1216) ? VIADUCT : 0;
    for (int i = 0; i < LAMP_W; i++) {
      const int side = p[2] + p[3] < 0 ? 3 - i : i - 4;
      if (!built(p[0], p[1], z, side, 0, lamp + i * LAMP_H, LAMP_H, 0, 0, 0)) return false;
      Run *r = &s_run[s_runs - 1];
      r->turns = true, r->built = false, r->way = p[2] ? 1 : 2, r->stem = 4;
    }
    if (!s_city_bridge || !z) contact_shadow(p[0], p[1], 10, 78);
  }
  return true;
}

static bool city_hydrants(void) {
  enum { TAP_W = 16, TAP_H = 32 };
  u8 *tap = keep(TAP_W * TAP_H);
  if (!tap) return false;
  for (int i = 0; i < TAP_W; i++)
    for (int h = 0; h < TAP_H; h++) {
      const int c = s_twin ? standing(744 + i, 1151 - h) : standing(1192 + i, 1439 - h);
      tap[i * TAP_H + h] = c / 16 == 1 ? c : 0;
    }
  static const int overpass[][2] = {{200,1016},{232,1208},{312,1720}};
  static const int twin[][2] = {{1048,280},{632,504},{504,504},{376,504},{248,504}};
  const int (*taps)[2] = s_twin ? twin : overpass;
  const int count = (s_twin ? sizeof twin : sizeof overpass) / sizeof *taps;
  for (int n = 0; n < count; n++) {
    contact_shadow(taps[n][0], taps[n][1], 11, 80);
    for (int i = 0; i < TAP_W; i++) {
      if (!built(taps[n][0], taps[n][1], 0, i - TAP_W / 2, 0, tap + i * TAP_H, TAP_H, 0, 0, 0)) return false;
      s_run[s_runs - 1].turns = true;
    }
  }
  return true;
}

// The edges of the viaduct are a shallow girder and separate piers.
// A glimpse underneath is possible from both streets beside it.
static bool overpass_bridge(void) {
  enum { KERB = 7, PIER_W = 8, PIER_H = VIADUCT - FASCIA };
  u8 *kerb = keep(PANEL_W * (KERB + POST_H) + 2 * PIER_W * PIER_H);
  if (!kerb) return false;
  u8 *pier = kerb + PANEL_W * KERB, *beam = pier + 2 * PIER_W * PIER_H;
  for (int i = 0; i < PANEL_W; i++) {
    for (int k = 0; k < KERB; k++) kerb[i * KERB + k] = s_fascia[i][KERB - 1 - k];
    for (int k = 0; k < POST_H; k++) {
      const int c = standing(1248 + i, 339 - k);
      beam[i * POST_H + k] = c >= 33 && c <= 46 ? c : 0;
    }
  }
  for (int i = 0; i < PIER_W * 2; i++) {
    const int y = 216 + i;
    for (int k = 0; k < PIER_H; k++) pier[i * PIER_H + k] = standing(1104 + y, LEVEL + ((y - 1104) >> 1) - 1 - k);
  }

  static const int pillars[][2] = {
    {960,168}, {1072,168}, {1112,224}, {1112,352}, {1112,480}, {1112,608}, {1112,768},
    {1208,224}, {1208,352}, {1208,480}, {1208,608}, {1248,808}, {1360,808}, {1690,1328}, {1782,1328}
  };
  for (int n = 0; n < (int)(sizeof pillars / sizeof *pillars); n++) {
    const int x = pillars[n][0], y = pillars[n][1];
    const int height = (int)high(x, y) - FASCIA;
    if (height <= 0) continue;
    for (int i = 0; i < PIER_W; i++)
      for (int d = -4; d <= 4; d += 8) {
        if (!built(x + d, y - 4 + i, 0, 0, 1, pier + i * PIER_H, height, 0, 0, 0) ||
            !built(x - 4 + i, y + d, 0, 1, 0, pier + (PIER_W + i) * PIER_H, height, 0, 0, 0)) return false;
      }
  }

  // The short amber rails are on the outside of the two high turns.
  static const int edges[][5] = {
    {800,64,1184,64,0}, {800,176,1104,176,0}, {1216,96,1216,704,0}, {1104,176,1104,784,0},
    {1216,704,1536,704,0}, {1136,816,1536,816,0}, {1680,1152,1680,LIP,0}, {1792,1152,1792,LIP,0},
    {1184,64,1216,96,0}, {1104,784,1136,816,0},
    {928,64,992,64,64}, {1120,64,1184,64,112}, {1184,64,1216,96,112}, {1216,96,1216,160,112},
    {1104,704,1104,784,112}, {1104,784,1136,816,112}, {1136,816,1232,816,112}
  };
  for (int n = 0; n < (int)(sizeof edges / sizeof *edges); n++) {
    const int *e = edges[n];
    const int dx = e[2] > e[0], dy = e[3] > e[1], length = dx ? e[2] - e[0] : e[3] - e[1];
    for (int i = 0; i < length; i++) {
      const int x = e[0] + i * dx, y = e[1] + i * dy;
      const float level = dx && dy ? VIADUCT : high(x - (x == 1216 || x == 1792), y - (y == 176 || y == 816));
      const int h = e[4] ? POST_H : KERB;
      if (!built(x, y, e[4] ? e[4] + KERB : level, dx, dy, (e[4] ? beam : kerb) + (i % PANEL_W) * h, h, 0, 0, 0)) return false;
    }
  }
  return true;
}

static bool city_bridge(void) {
  enum { SIDE = GIRDER + BRIDGE_KERB, PIER = 8 };
  u8 *side = keep(PANEL_W * SIDE + 2 * PIER * SOFFIT);
  if (!side) return false;
  u8 *pier = side + PANEL_W * SIDE;
  for (int i = 0; i < PANEL_W; i++) {
    for (int k = 0; k < GIRDER; k++) side[i * SIDE + k] = s_fascia[i][GIRDER - k - 1];
    for (int k = 0; k < BRIDGE_KERB; k++)
      side[i * SIDE + GIRDER + k] = k >= 6 ? 39 : i < 2 || !k ? 35 : 38;
  }
  // Two faces of the same steel post. Repeat the shaft down to the
  // pavement where its foot was hidden behind the lower road.
  for (int i = 0; i < PIER * 2; i++) {
    const int y = 1480 + i;
    for (int k = 0; k < SOFFIT; k++)
      pier[i * SOFFIT + k] = s_sunset ? standing(2336 + i, 1023 - (k & 31)) :
                             standing(1024 + y, LEVEL + ((y - 1024) >> 1) - 48 - (k & 31));
  }
  static const int snake_pillars[][2] = {
    {752,744}, {944,744}, {1032,864}, {1144,864}, {1032,1056}, {1144,1056},
    {1032,1248}, {1144,1248}, {1032,1440}, {1144,1440}, {1032,1632}, {1144,1632},
    {1032,1824}, {1144,1824}, {888,1896}, {1016,1896}
  };
  static const int sunset_pillars[][2] = {
    {496,232}, {560,232}, {624,232}, {688,232}, {816,232}, {904,320}, {1016,320}, {904,480}, {1016,480},
    {904,672}, {1016,672}, {904,864}, {1016,864}, {904,1056}, {1016,1056},
    {1136,1192}, {1240,1192}, {1328,1192}, {1328,1096},
    {1488,1096}, {1488,1192}, {1616,1192}, {1744,1192}, {1800,1280}, {1800,1440}, {1912,1440}
  };
  const int (*pillars)[2] = s_sunset ? sunset_pillars : snake_pillars;
  const size_t count = (s_sunset ? sizeof sunset_pillars : sizeof snake_pillars) / sizeof *pillars;
  for (size_t n = 0; n < count; n++) {
    const int x = pillars[n][0], y = pillars[n][1];
    const int height = s_sunset ? sunset_rise(x) / 2 - GIRDER : SOFFIT;
    contact_shadow(x, y, 14, 108);
    for (int base = 0; base < height; base += SOFFIT) {
      const int rows = height - base < SOFFIT ? height - base : SOFFIT;
      for (int i = 0; i < PIER; i++)
        for (int d = -4; d <= 4; d += 8)
          if (!built(x + d, y - 4 + i, base, 0, 1, pier + i * SOFFIT, rows, 0, 0, 0) ||
              !built(x - 4 + i, y + d, base, 1, 0, pier + (PIER + i) * SOFFIT, rows, s_sunset ? SIDE_SHADE : 0, 0, 0)) return false;
    }
  }

  // Run a continuous kerb around both ramps, clipping the outside
  // corners to the same diagonals as the deck. Carry the amber rail
  // around the high bends and along the short section by the lamps.
  static const int snake_edges[][4] = {
    {480,640,1120,640}, {480,752,1024,752}, {1120,640,1152,672},
    {1024,752,1024,1792}, {1152,672,1152,1856}, {1104,1904,1152,1856},
    {608,1792,1024,1792}, {608,1904,1104,1904}
  };
  static const int sunset_edges[][4] = {
    {416,128,976,128}, {976,128,1024,176}, {416,240,896,240},
    {896,240,896,1168}, {1024,176,1024,1088}, {896,1168,928,1200},
    {928,1200,1344,1200}, {1024,1088,1344,1088},
    {1472,1088,1904,1088}, {1904,1088,1920,1104}, {1472,1200,1792,1200},
    {1792,1200,1792,1472}, {1920,1104,1920,1472},
    {1344,1088,1344,1200}, {1472,1088,1472,1200}, {1792,1472,1920,1472}
  };
  const int (*edges)[4] = s_sunset ? sunset_edges : snake_edges;
  const size_t sections = (s_sunset ? sizeof sunset_edges : sizeof snake_edges) / sizeof *edges;
  for (size_t n = 0; n < sections; n++) {
    const int *e = edges[n];
    const int dx = e[2] > e[0], dy = (e[3] > e[1]) - (e[3] < e[1]);
    const int length = dx ? e[2] - e[0] : e[3] - e[1];
    for (int i = 0; i < length; i++) {
      const int x = e[0] + i * dx, y = e[1] + i * dy, col = i % PANEL_W;
      const float level = s_sunset ? sunset_rise(x) * 0.5f :
                          fminf(BRIDGE_HEIGHT, (x - (y < 1792 ? 480 : 608)) * 0.5f);
      const int below = level < GIRDER ? (int)level : GIRDER;
      // Broken kerbs expose the ends of the beams over the lower
      // street. Close the girder at the three lips but leave them flush.
      const bool lip = s_sunset && (x == 1344 || (x == 1472 && !dx) || y == 1472);
      const bool open = s_sunset && (x == 896 || x == 1024) && y >= 512 && y < 800;
      const int kerb = lip ? 0 : open ? (i % BAY < 4 ? 3 : 0) : BRIDGE_KERB;
      if (!built(x, y, level - below, dx, dy, side + col * SIDE + GIRDER - below, below + kerb, 0, 0, 0)) return false;
    }
  }
  if (s_sunset) {
    guardrail(832,128,144,0,9,1,BRIDGE_HEIGHT);
    guardrail(976,128,48,48,4,1,BRIDGE_HEIGHT);
    guardrail(1024,176,0,144,9,1,BRIDGE_HEIGHT);
    guardrail(1024,448,0,32,2,1,BRIDGE_HEIGHT);
    guardrail(1024,1024,0,64,4,1,BRIDGE_HEIGHT);
    guardrail(1024,1088,64,0,4,1,BRIDGE_HEIGHT);
    guardrail(1744,1088,160,0,10,1,BRIDGE_HEIGHT);
    guardrail(1904,1088,16,16,2,1,BRIDGE_HEIGHT);
    guardrail(1920,1104,0,144,9,1,BRIDGE_HEIGHT);
    guardrail(1920,1328,0,112,7,1,BRIDGE_HEIGHT);
    return true;
  }
  guardrail(1024,640,96,0,6,1,BRIDGE_HEIGHT);
  guardrail(1120,640,32,32,3,1,BRIDGE_HEIGHT);
  guardrail(1152,672,0,96,6,1,BRIDGE_HEIGHT);
  guardrail(1152,1184,0,64,4,1,BRIDGE_HEIGHT);
  guardrail(1152,1760,0,96,6,1,BRIDGE_HEIGHT);
  guardrail(1152,1856,-48,48,4,1,BRIDGE_HEIGHT);
  guardrail(1104,1904,-96,0,6,1,BRIDGE_HEIGHT);
  return true;
}

// ---- Crab Hill Island and Dr. Ino's Island ------------------------------------------------------
// The original drawing puts the cross braces in the lower layer
// and the planks across both layers. The small islands off Dr. Ino's
// headland have sand between two wooden slopes, all above the water.
enum { CRAB_RISE = 2 * BANK };
static u8 s_braces[2][CRAB_RISE][CRAB_RISE];

static int open_sea(int x, int y) {
  // A stretch of open sea for the holes behind the raised islands.
  const int a = (s_whirl ? 1792 : s_big_rock ? 1280 : s_creek ? 800 : 512) + (x & 255);
  const int b = (s_whirl ? 0 : s_big_rock ? 768 : s_creek ? 640 : 864) + (y & 255);
  return ground(a + b, LEVEL + ((b - a) >> 1));
}

static void island_frames(void) {
  // Two side frames per course. The shorter ramps on Dr. Ino's
  // and Creek Island rise to half the height of the main climb.
  for (int frame = 0; frame < 2; frame++)
    for (int i = 0; i < CRAB_RISE; i++) {
      const int x = s_big_rock ? (frame ? 128 : 768 + i) : s_creek ? (frame ? 1408 : 384 + i) :
                    s_ino ? (frame ? 1792 : 768 + i) : (frame ? 1600 + i : 447 - i);
      const int y = s_big_rock ? (frame ? 512 - i : 1792) : s_creek ? (frame ? 832 - i : 256) :
                    s_ino ? (frame ? 640 + i : 256) : (frame ? 448 : 1920);
      for (int k = 0; k < CRAB_RISE; k++) {
        const int u = x + y, v = LEVEL + ((y - x) >> 1) - k;
        int c = standing(u, v);
        if (!c) c = ground(u, v);
        s_braces[frame][i][k] = (c >= 49 && c <= 55) || (c >= 97 && c <= 103) ? c : 0;
      }
    }
  if (s_creek || s_big_rock) {
    // The full-height ramps have the same inset pile as the bridges.
    for (int i = 96; i < 112; i++)
      for (int k = 0; k < PATCH; k++) {
        s_braces[0][i][k] = s_pier_side[32 + (i & 15)][BANK - 1 - k];
        if (s_big_rock) s_braces[1][i][k] = s_braces[0][i][k];
      }
  }
}

static void island_shadows(void) {
  memset(s_column + WORLD * WORLD, 0, WORLD * WORLD);
  for (int n = 0; n < s_island_objects; n++) {
    const IslandObject *o = &s_island_object[n];
    contact_shadow(o->x, o->y, o->rows == 112 ? 16 : 8, 76);
  }
}

static void chain_ground(void) {
  if (!s_whirl) island_frames();
  for (int y = 0; y < WORLD; y++)
    for (int x = 0; x < WORLD; x++) {
      const int at = y * WORLD + x, patch = s_map[(y >> 4) * GRID + (x >> 4)], kind = patch & 15;
      // Neither a palm trunk nor the clear lane beside a jump is a step.
      if (kind < SLOPE && s_low[at] < 2 * BANK && !(s_ino && patch == 0x21)) s_low[at] = 0;
      if (s_big_rock && kind == SHALLOWS) s_low[at] = 0;
      // Only the two raised surfaces are above the water at Whirlpools.
      // Ignore the projected height of scenery on the shallow route.
      if (s_whirl && kind < SLOPE) s_low[at] = patch == 0x41 || patch == 0x44 ? 2 * BANK : 0;
      const int u = x + y, v = LEVEL + ((y - x - s_low[at]) >> 1);
      int c = ground(u, v);
      if ((s_creek && creek_deck(x, y)) || (s_big_rock && big_rock_deck(x, y)) ||
          (s_whirl && whirlpools_pier(x, y))) {
        // The near ends of the boards and their far ends are on
        // different layers. Stop at the deck before sampling the piles.
        // The jump can land one patch before the first painted board.
        const int board = s_whirl && y < 896 ? standing(u + PATCH, v + PATCH / 2) : standing(u, v);
        if (board >= 49 && board <= 55) c = board;
        else if (c < 49 || c > 55) c = 54;
      } else if (s_big_rock && big_rock_bend(x, y) && kind >= SLOPE) {
        // The large bank is sand all the way around the hairpin.
        // The upper picture has the grit, including at the two lips.
        c = standing(u, v);
        if (c < 49 || c > 55) {
          const int sx = 128 + (x & 127), sy = 576 + (y & 127);
          c = ground(sx + sy, LEVEL + ((sy - sx) >> 1));
        }
      } else if (kind >= SLOPE) {
        const int plank = standing(u, v);
        if (plank >= 97 && plank <= 103) c = plank;
        else if (c < 97 || c > 103) c = kind == 9 || kind == 10 ? 101 : 102;
      } else if (s_ino && patch == 0x21) {
        // The flats are half a bank high. The tops of the rocks and
        // the adjacent ramps would show through from the lower layer.
        const int sand = standing(u, v);
        c = sand >= 65 && sand <= 77 ? sand : 74;
      } else if (s_low[at]) {
        if ((c < 65 || c > 76) && (c < ROCK || c > 90) && c != 106) c = 74;
      } else {
        // The flats have little pools and sand bars much smaller than
        // a driving patch. Keep both sides of their painted waterline.
        // The pier braces share the sand palette, but use other tiles.
        const bool water = (c >= 41 && c <= 47) || (c >= 61 && c <= 63) || c == 92;
        const int tile = c >= 49 && c <= 54 ? tile_at(1, u / 8, v / 8) & 0x3ff : 0;
        const bool sand = tile >= 0xe0 && tile <= 0xfc;
        if (!sand && !water && kind == 1) {
          const int sx = (s_whirl ? 192 : s_ino ? 576 : 128) + (x & 127);
          const int sy = (s_whirl ? 640 : s_big_rock ? 576 : s_creek ? 320 : s_ino ? 1344 : 960) + (y & 63);
          c = ground(sx + sy, LEVEL + ((sy - sx) >> 1));
        } else if (!sand && !water) c = kind == SHALLOWS ? 45 : open_sea(x, y);
      }
      s_column[at] = (u8)c;
    }
  if (s_creek || s_big_rock || s_whirl) {
    // Two rows of checks span the sand strip at the original finish.
    // The starting straights on these islands run at right angles.
    enum { CHECK = 8, EDGE = 2 };
    for (int d = -CHECK - EDGE; d < CHECK + EDGE; d++)
      for (int across = 128; across < 256; across++) {
        const int x = s_big_rock ? 1466 + d : s_whirl ? 64 + across : across;
        const int y = s_big_rock ? across : s_whirl ? 646 + d : 518 + d;
        const bool border = d < -CHECK || d >= CHECK;
        const bool light = ((across / CHECK) & 1) != (d >= 0);
        s_column[y * WORLD + x] = border ? 81 : light ? 87 : 83;
      }
  }
  island_coast();
  island_shadows();
}

// The four huts on Dr. Ino's Island stand in the square gaps in the
// driving grid. Unproject the gable, log foundation and one complete
// pitch of thatch from the north-east hut. Share them between all four.
enum { HUT_W = 64, HUT_HALF = HUT_W / 2, RIDGE = 84, THATCH = 40, HUT_SIDE = RIDGE - 3 * HUT_HALF / 2 };
static u8 s_thatch[48][THATCH];

static bool ino_village(void) {
  for (int j = 0; j < 48; j++)
    for (int i = 0; i < THATCH; i++)
      s_thatch[j][i] = standing(1920 + j + i, 1392 + j / 2 - 2 * i);

  enum { TRIM = 3 };
  u8 *front = keep(HUT_W * (RIDGE + HUT_SIDE) + 2 * THATCH * TRIM);
  if (!front) return false;
  u8 *side = front + HUT_W * RIDGE;
  u8 *edge = side + HUT_W * HUT_SIDE;
  for (int i = 0; i < 2 * THATCH; i++) {
    edge[i * TRIM] = 97;
    edge[i * TRIM + 1] = 99;
    edge[i * TRIM + 2] = s_thatch[i % 48][0];
  }
  for (int i = 0; i < HUT_W; i++) {
    const int col = 16 + i * 48 / HUT_W;
    for (int h = 0; h < RIDGE; h++)
      front[i * RIDGE + h] = standing(1968 + col, 1439 - col / 2 - h);
  }
  for (int i = 0; i < HUT_W; i++)
    for (int h = 0; h < HUT_SIDE; h++) {
      // Repeat the plain boards between the torches around the sides.
      const int col = h < 17 ? i : 16 + i % 32;
      side[i * HUT_SIDE + h] = front[col * RIDGE + h];
    }

  for (int cy = 1368; cy <= 1624; cy += 256)
    for (int cx = 360; cx <= 616; cx += 256) {
      // The four walls and both slopes disappear together if the
      // camera swings through a hut on the way round the village.
      const int x = cx - HUT_HALF, y = cy - HUT_HALF;
      s_house[s_houses++] = (House){x, y, x + HUT_W, y + HUT_W, RIDGE, 0, false, true, 0, 0, 0, 256};
      // The eaves project beyond the walls. Give them a visible
      // thickness from below and close the two ends of the gable.
      for (int i = -THATCH; i < THATCH; i++) {
        const u8 *trim = edge + (i + THATCH) * TRIM;
        const float h = RIDGE - 1.5f * fabsf(i + 0.5f) - TRIM;
        const int low = RIDGE - 3 * THATCH / 2 - TRIM;
        for (int end = -THATCH; end <= THATCH; end += 2 * THATCH)
          if (!built(cx + i, cy + end, h, 1, 0, trim, TRIM, 0, s_houses, 0) ||
              !built(cx + end, cy + i, low, 0, 1, trim, TRIM, SIDE_SHADE, s_houses, 0)) return false;
      }
      for (int i = 0; i < HUT_W; i++) {
        const int distance = i < HUT_HALF ? HUT_HALF - 1 - i : i - HUT_HALF;
        const int rows = RIDGE - 3 * distance / 2;
        const u8 *gable = front + i * RIDGE, *wall = side + i * HUT_SIDE;
        if (!built(x + i, y, 0, 1, 0, gable, rows, 0, s_houses, 0) ||
            !built(x + i, y + HUT_W, 0, 1, 0, gable, rows, 0, s_houses, 0) ||
            !built(x, y + i, 0, 0, 1, wall, HUT_SIDE, SIDE_SHADE, s_houses, 0) ||
            !built(x + HUT_W, y + i, 0, 0, 1, wall, HUT_SIDE, SIDE_SHADE, s_houses, 0)) return false;
        if (i % 6 == 0) {
          contact_shadow(x + i, y, 12, 88);
          contact_shadow(x + i, y + HUT_W, 12, 88);
          contact_shadow(x, y + i, 12, 88);
          contact_shadow(x + HUT_W, y + i, 12, 88);
        }
      }
    }
  return true;
}

// Big Rock has the full wooden posts in the middle of the long pier.
// Retain the grain, and turn the two leaning posts about their actual
// feet along each row. Project the round shafts with the pickets below.
static bool island_stake(int tx, int j, int t, bool flip) {
  const bool tall = t == 0x1934 && j >= 5 && (tile_at(0, tx, j - 5) & 0x3fff) == 0x1929;
  const int height = tall ? TIMBER_H : t == 0x193a ? 40 : 32;
  const int tilt = t == 0x1934 ? 0 : t == 0x193a ? -8 : 8;
  const int u = tx * 8 + 4, v = j * 8 + 8;
  if (s_pickets == CIRCUIT_PICKETS) return false;
  const int x = u / 2 + LEVEL - v, y = u - x;
  const float lean = (float)tilt / height;
  s_picket[s_pickets++] = (Picket){x, y, height, 0, flip ? 0 : lean, flip ? lean : 0};
  contact_shadow(x, y, 7, 68);
  if (height != TIMBER_H) return true;
  // The cut ends sticking out of either side of the tall post are
  // one short board, parallel to the row even round the corner.
  enum { LENGTH = 30, THICK = 6 };
  u8 *tie = keep(LENGTH * THICK);
  if (!tie) return false;
  for (int i = 0; i < LENGTH; i++) {
    const int along = i - LENGTH / 2;
    for (int k = 0; k < THICK; k++) tie[k] = k == 5 ? 103 : k == 0 ? 98 : 100 + ((i + k) & 1);
    if (!built(x + (flip ? 0 : along), y + (flip ? along : 0), 22, !flip, flip, tie, THICK, 0, 0, 0)) return false;
    tie += THICK;
  }
  return true;
}

static bool stand_island(void) {
  if (!stand_island_objects()) return false;
  island_shadows();
  s_pickets = 0;
  for (int j = 0; j < PIC_H / 8; j++)
    for (int i = 0; i < PIC_W / 8; i++) {
      const int e = tile_at(0, i, j), t = e & 0x3fff;
      if ((t == 0x1934 || t == 0x192d || t == 0x193a) && !island_stake(i, j, t, (e & FLIPPED) != 0)) return false;
    }
  return true;
}

// The waterline gives the position of each individual stake, even
// where the two rows turn and run almost vertically in the picture.
// Keep the original lean about the foot rather than turning a whole
// stretch of fence towards the player.
static bool island_marker(int u, int v, int left, int bottom, int width, int rows, int foot, bool flip) {
  const int x = u / 2 + LEVEL - v, y = u - x;
  u8 *pixels = keep(width * rows);
  if (!pixels) return false;
  const bool rock = width >= 64;
  for (int i = 0; i < width; i++) {
    for (int k = 0; k < rows; k++) {
      // Only the middle tiles form the crown. The corners of the
      // bounding box can contain a horizontal strip of the cliff.
      int c = standing(left + i, bottom - 1 - k);
      if (rock && rows == 72 && k >= 64 && (i < 32 || i >= width - 32)) c = 0;
      if (!rock && width == 18 && i >= 14 && k >= 24) c = 0;
      pixels[k] = (rock ? c >= ROCK && c <= FOAM : c >= 97 && c <= 111) ? c : 0;
    }
    if (!built(x, y, 0, flip ? foot - 1 - i : i - foot, 0, pixels, rows, 0, 0, 0)) return false;
    s_run[s_runs - 1].turns = true;
    pixels += rows;
  }
  contact_shadow(x, y, rock ? width / 3 : 7, 68);
  return true;
}

// Build each trestle across the boards, leaving the water or sand
// under the platform visible from the side. Give the uprights four
// faces so they remain visible end-on.
static bool island_trestles(void) {
  enum { POST = 12, TIE = 8, PILE_H = BIG_SUMMIT + 32 };
  u8 *pile = keep(2 * POST * PILE_H + PANEL_W * TIE);
  if (!pile) return false;
  u8 *tie = pile + 2 * POST * PILE_H;
  for (int i = 0; i < 2 * POST; i++)
    for (int k = 0; k < PILE_H; k++) {
      // Both sides of the timber supporting the middle jump.
      const int c = s_whirl ? ground(1872 + (i & 15), 590 - (k & 31)) : standing(3056 + i, 647 - (k & 31));
      pile[i * PILE_H + k] = c >= 49 && c <= 55 ? c : 52;
    }
  for (int i = 0; i < PANEL_W; i++)
    for (int k = 0; k < TIE; k++) {
      // The leading plank of the narrow pier is on the upper layer.
      tie[i * TIE + k] = s_whirl ? standing(2304 + i, 704 + i / 2 + TIE - 1 - k) : s_pier_side[i][TIE - 1 - k];
    }

  static const int big_rock[][4] = {
    {1312,1728,128,1}, {1376,1728,128,1}, {1440,1728,128,1}, {1504,1728,128,1},
    {1792,1504,128,0}, {1856,1216,64,0}, {1856,960,64,0}
  };
  static const int whirlpools[][4] = {
    {688,128,128,1}, {1008,128,128,1}, {1344,544,128,0}, {1344,616,128,0},
    {1560,640,128,1}, {1632,640,128,1}, {1344,1248,64,0},
    {192,1168,128,0}, {192,1424,128,0},
    {1408,896,64,0}, {1408,960,64,0}, {1408,1024,64,0}, {1408,1072,64,0}
  };
  const int (*frames)[4] = s_whirl ? whirlpools : big_rock;
  const size_t count = (s_whirl ? sizeof whirlpools : sizeof big_rock) / sizeof *frames;
  for (size_t n = 0; n < count; n++) {
    const int *f = frames[n];
    const int dx = !f[3], dy = f[3], width = f[2];
    const int height = (int)high(f[0], f[1]) - DECK;
    for (int p = 8; p < width; p += width - 16) {
      const int x = f[0] + dx * p, y = f[1] + dy * p;
      for (int i = 0; i < POST; i++)
        for (int d = -POST / 2; d <= POST / 2; d += POST)
          if (!built(x + d, y - POST / 2 + i, 0, 0, 1, pile + i * PILE_H, height, 0, 0, 0) ||
              !built(x - POST / 2 + i, y + d, 0, 1, 0, pile + (POST + i) * PILE_H, height, SIDE_SHADE, 0, 0)) return false;
    }
    for (int z = height - TIE; z >= 0; z -= BANK)
      for (int i = 0; i < width; i++)
        if (!built(f[0] + dx * i, f[1] + dy * i, z, dx, dy, tie + (i % PANEL_W) * TIE, TIE, 0, 0, 0)) return false;
  }
  if (s_whirl) {
    // The stringers run between the piles along the sides of the
    // landing. The end facing the jump is open below the deck.
    for (int x = 1416; x <= 1464; x += 48)
      for (int y = 896; y < 1072; y++)
        if (!built(x, y, 28, 0, 1, tie + (y % PANEL_W) * TIE, TIE, 0, 0, 0)) return false;
  }
  return true;
}

// The twin rock at the first sand turn sits in four by four blocked
// patches. A single rotating sprite sweeps over the sand and palms.
// Put both crowns and their fringe of surf in the water's height map.
enum { PAIR_X = 336, PAIR_Y = 784, PAIR_HALF = 2 * PATCH };

static int rock_centre(int x, int y, int *i, int *j) {
  const int half = x + y < PAIR_X + PAIR_Y ? -1 : 1;
  *i = x - PAIR_X - half * 11;
  *j = y - PAIR_Y - half * 11;
  return half;
}

static void big_rock_pair(void) {
  for (int y = PAIR_Y - PAIR_HALF; y < PAIR_Y + PAIR_HALF; y++)
    for (int x = PAIR_X - PAIR_HALF; x < PAIR_X + PAIR_HALF; x++) {
      int i, j;
      const int half = rock_centre(x, y, &i, &j);
      const int a = abs(i), b = abs(j), edge = a > b ? a + b / 3 : b + a / 3;
      const int at = y * WORLD + x;
      if (edge > 21) continue;
      if (edge >= 19) {
        s_column[at] = edge == 21 ? SURF : edge == 20 ? SURF + 1 : FOAM;
        continue;
      }
      // Read the two caps from the island drawing. Bevel the last
      // few units so the lit tops break into the darker sides.
      const int c = standing(PAIR_X + PAIR_Y + half * 16 + i + j, 1224 + (j - i) / 2);
      const int rim = edge > 14 ? edge - 14 : 0;
      s_low[at] = 2 * (26 + half - rim * 2 + (c == 87));
      s_column[at] = rim > 1 ? 85 : c >= ROCK && c < SURF ? c : 86;
    }
}

static bool island_chain(void) {
  if (s_creek || s_big_rock) island_bridges();
  if (!island_objects() || !stand_island_objects()) return false;
  chain_ground();
  if (s_big_rock || s_whirl) {
    if (!island_trestles()) return false;
    s_pickets = 0;
    island_timber(s_whirl ? 2400 : 1504, s_whirl ? 591 : 527);
  }
  if (s_ino && !ino_village()) return false;
  // Four alternating stakes in one unobstructed stretch of each fence.
  const int post_u = s_creek ? 1504 : s_ino ? 2336 : 1696;
  const int post_v = s_creek ? 528 : s_ino ? 1712 : 464;
  for (int j = 0; j < PIC_H / 8; j++)
    for (int i = 0; i < PIC_W / 8; i++) {
      const int e = tile_at(0, i, j), t = e & 0x3fff;
      const int u = i * 8 + 4, v = j * 8 + 8;
      const bool flip = (e & 0x4000) != 0;
      if ((s_big_rock || s_whirl) && (t == 0x1934 || t == 0x192d || t == 0x193a)) {
        if (!island_stake(i, j, t, flip)) return false;
        continue;
      }
      if (t == 0x1934) {
        // The channel also turns end-on. Use an intact upright when
        // another stake covers its top in the original view.
        const bool tall = j >= 5 && (tile_at(0, i, j - 5) & 0x3fff) == 0x1929;
        if (!island_marker(u, v, post_u + (tall ? 0 : 32), post_v - (tall ? 0 : 16), 8, tall ? 48 : 32, 4, flip)) return false;
      } else if (t == 0x192d) {
        if (!island_marker(u, v, post_u + 16, post_v - 8, 16, 32, 5, flip)) return false;
      } else if (t == 0x193a) {
        if (!island_marker(u, v, post_u - 26, post_v + 8, 18, 40, 12, flip)) return false;
      } else if (e == 0x15be && i + 5 < PIC_W / 8) {
        // Small, large and paired rocks share the same shoulder tile.
        const bool small = tile_at(0, i + 1, j) == 0x15c3;
        const int width = small ? 64 : tile_at(0, i + 5, j) == 0x15bf ? 128 : 96;
        const int centre = i * 8 - 24 + width / 2, base = j * 8 + (small ? 56 : 64);
        if (s_big_rock && centre == PAIR_X + PAIR_Y && base == 1280) {
          big_rock_pair();
          continue;
        }
        // Here the near edge of the foam is in front of the rock's
        // footprint. Anchor the sprite at the centre of the shallows.
        const int inset = s_whirl ? (small ? 24 : 32) : 0;
        if (!island_marker(centre, base - inset, centre - width / 2, base, width, small ? 56 : 72, width / 2, false)) return false;
      }
    }
  return true;
}

// These short ramps end abruptly 32 units above the next surface.
// Clear the full width of the one just crossed on a slow landing.
enum { DROP_SOUTH, DROP_EAST, DROP_WEST, DROP_NORTH };
typedef struct { int x, y, width, depth, drop; } ShortJump;
static const ShortJump s_crab_jumps[] = {
  {128,640,128,64,DROP_SOUTH}, {128,896,64,64,DROP_SOUTH}, {192,1088,64,64,DROP_SOUTH},
  {768,1792,64,64,DROP_EAST}, {1280,1728,64,64,DROP_EAST}
};
static const ShortJump s_creek_jumps[] = {
  {1408,1152,64,64,DROP_NORTH}, {1472,960,64,64,DROP_NORTH}, {1408,768,64,64,DROP_NORTH}
};
static const ShortJump s_whirl_jumps[] = {
  {640,128,64,128,DROP_EAST}, {192,1152,128,64,DROP_NORTH}, {192,1408,128,64,DROP_NORTH}
};
static const ShortJump s_storm_jumps[] = {
  {1408,192,64,128,DROP_WEST}, {1056,192,96,64,DROP_WEST}, {864,256,96,64,DROP_WEST},
  {672,192,96,64,DROP_WEST}, {192,576,128,64,DROP_SOUTH}
};

static const ShortJump s_silent_jumps[] = {
  {1536,1408,128,320,DROP_NORTH}, {1792,576,128,64,DROP_SOUTH},
  {1536,1792,64,128,DROP_WEST}, {960,1792,64,128,DROP_WEST}, {512,1792,192,128,DROP_WEST},
  {128,832,128,64,DROP_NORTH}
};

static const ShortJump s_corner_jumps[] = {
  {192,1408,64,64,DROP_NORTH}, {128,1216,64,64,DROP_NORTH}
};
static const ShortJump s_twin_jumps[] = {{1216,1728,64,64,DROP_EAST}};

static const ShortJump *short_landing(float x, float y, float cx, float cy, float z) {
  if (s_big_rock) {
    static const ShortJump platforms[] = {
      {1792,1472,128,64,DROP_NORTH}, {1856,1184,64,64,DROP_NORTH}, {1856,928,64,64,DROP_NORTH}
    };
    for (size_t i = 0; i < sizeof platforms / sizeof *platforms; i++) {
      const ShortJump *r = platforms + i;
      if (x >= r->x && x < r->x + r->width && y < r->y && cy >= r->y && z < high(r->x, r->y)) return r;
    }
    return NULL;
  }
  if (z >= 32) return NULL;
  if (s_ino) {
    static const ShortJump pier = {1344,1664,64,128,DROP_WEST};
    return x < pier.x && cx >= pier.x && y >= pier.y && y < pier.y + pier.depth ? &pier : NULL;
  }
  const ShortJump *jumps = s_twin ? s_twin_jumps : s_corner ? s_corner_jumps :
                           s_storm ? s_storm_jumps : s_silent ? s_silent_jumps :
                           s_whirl ? s_whirl_jumps : s_creek ? s_creek_jumps : s_crab_jumps;
  const int count = (s_twin ? sizeof s_twin_jumps : s_corner ? sizeof s_corner_jumps : s_storm ? sizeof s_storm_jumps :
                     s_silent ? sizeof s_silent_jumps : s_whirl ? sizeof s_whirl_jumps :
                     s_creek ? sizeof s_creek_jumps : sizeof s_crab_jumps) / sizeof *jumps;
  for (int n = 0; n < count; n++) {
    const ShortJump *r = jumps + n;
    const int end_x = r->x + r->width, end_y = r->y + r->depth;
    if (r->drop == DROP_SOUTH || r->drop == DROP_NORTH) {
      if (x < r->x || x >= end_x) continue;
      if (r->drop == DROP_SOUTH ? cy < end_y && y >= end_y : cy >= r->y && y < r->y) return r;
    } else if (y >= r->y && y < end_y) {
      if (r->drop == DROP_EAST ? cx < end_x && x >= end_x : cx >= r->x && x < r->x) return r;
    }
  }
  return NULL;
}

// These streets alternate two timber panels. Several are behind a
// roof or a wall in the picture. Use a complete pair from the long
// fence and keep the original sequence, including the stepped corner.
static bool street_palings(void) {
  typedef struct { int x, y, dx, dy, panels, first; } Paling;
  static const Paling corner[] = {
    {120,672,0,1,13,0}, {560,592,1,0,1,1}, {1568,232,1,0,2,0},
    {1656,232,1,0,2,1}, {1720,232,0,1,2,0}, {1720,296,1,0,2,1}, {1784,296,0,1,2,0},
    {1936,176,0,1,1,0}, {1936,336,0,1,2,1}, {1784,512,0,1,1,1}, {1784,576,0,1,3,1},
    {1936,720,0,1,2,1}, {1784,768,0,1,2,1}, {1936,912,0,1,1,1}, {1936,976,0,1,1,1},
    {1656,1216,0,1,2,1}, {1024,1528,1,0,4,0}, {592,1680,1,0,2,0}
  };
  static const Paling twin[] = {
    {1784,640,0,1,1,0}, {1784,704,0,1,3,0}, {1784,832,0,1,3,0},
    {1928,640,0,1,1,0}, {1936,784,0,1,1,0}, {1928,832,0,1,4,0},
    {1936,1104,0,1,3,0}, {1936,1232,0,1,3,0}, {1928,1376,0,1,1,1},
    {656,496,1,0,1,0}, {512,504,1,0,3,1}, {384,504,1,0,3,1}, {256,504,1,0,3,1},
    {264,768,0,1,4,0}, {272,1040,0,1,1,0}, {264,1088,0,1,2,0}, {264,1184,0,1,3,1},
    {272,1424,0,1,1,0}, {592,1456,1,0,3,0},
    {1168,1136,1,0,1,0}, {1360,1136,1,0,1,0}, {1552,1136,1,0,1,0},
    {1232,1296,1,0,6,1}, {1488,1296,1,0,2,1}
  };
  static const Paling snake[] = {
    {1040,272,1,0,3,1}, {1168,272,1,0,3,1}, {1296,272,1,0,3,1}, {1424,272,1,0,1,0},
    {184,1472,0,1,3,0}, {184,1664,0,1,2,0}, {336,1488,0,1,1,0}, {416,1416,1,0,3,0},
    {400,1264,1,0,3,1}, {560,1264,1,0,2,0}, {1360,1264,1,0,3,1}, {1552,1264,1,0,1,1},
    {1808,208,0,1,5,0}, {1808,400,0,1,1,0}, {1808,592,0,1,3,0}, {1808,848,0,1,1,0}
  };
  static const Paling sunset[] = {
    {384,120,1,0,1,1}, {464,496,1,0,1,0}, {512,480,1,0,1,1}, {704,480,1,0,1,1}, {880,496,1,0,1,0},
    {1392,240,0,1,1,0}, {1392,432,0,1,2,0}, {1792,88,1,0,1,0},
    {1824,96,0,1,2,0}, {1808,336,0,1,3,1}, {1472,1216,0,1,4,0},
    {912,1392,1,0,3,1}, {1040,1392,1,0,3,1}, {912,1776,1,0,3,1}, {1040,1776,1,0,3,1},
    {1296,1776,1,0,1,0}, {1360,1776,1,0,1,0}, {1712,1744,1,0,1,0},
    {1968,1520,0,1,1,0}, {1968,1712,0,1,2,0}, {1808,1936,1,0,1,0},
    {1712,1936,1,0,2,0}, {1712,1936,0,1,1,1}, {1552,1936,1,0,2,0}
  };
  const Paling *fence = s_sunset ? sunset : s_snake ? snake : s_twin ? twin : corner;
  const size_t count = (s_sunset ? sizeof sunset : s_snake ? sizeof snake : s_twin ? sizeof twin : sizeof corner) / sizeof *fence;
  enum { PAIR = 2 * PANEL_W };
  u8 *face = keep(PAIR * PALING_H);
  if (!face) return false;
  const u32 at = (u32)(face - s_pixels_up);
  for (int i = 0; i < PAIR; i++)
    for (int h = 0; h < PALING_H; h++) {
      const int c = s_sunset ? standing(2688 + i, 897 + i / 2 - h) :
                    s_snake ? standing(2016 + i, 225 + i / 2 - h) :
                    s_twin ? standing(2496 + i, 481 + i / 2 - h) : standing(800 + i, 1297 + i / 2 - h);
      face[i * PALING_H + h] = c / 16 == 6 ? c : 0;
    }
  for (size_t n = 0; n < count; n++) {
    const int dx = fence[n].dx, dy = fence[n].dy, width = fence[n].panels * PANEL_W;
    u8 *edge = keep((width + 1) * PALING_H);
    if (!edge) return false;
    const u8 *previous = NULL;
    for (int i = 0; i <= width; i++) {
      const int x = fence[n].x + i * dx, y = fence[n].y + i * dy;
      const int col = ((fence[n].first * PANEL_W + i) % PAIR) ^ (dx ? PANEL_W - 1 : 0);
      const u8 *next = i == width ? NULL : s_pixels_up + at + col * PALING_H;
      if (next) {
        if (!built(x - dy, y - dx, 0, dx, dy, next, PALING_H, 0, 0, 0) ||
            !built(x + dy, y + dx, 0, dx, dy, next, PALING_H, 0, 0, 0)) return false;
        if (i % 4 == 2 && next[4]) contact_shadow(x, y, 5, 76);
      }
      // Close only the exposed edges, so a leaning or broken plank
      // has a shaded side even when seen almost end on.
      bool visible = false;
      for (int h = 0; h < PALING_H; h++) {
        const int a = previous ? previous[h] : 0, b = next ? next[h] : 0;
        edge[h] = a && b ? 0 : a + b;
        if (edge[h]) visible = true;
      }
      if (visible && !built(x - dy, y - dx, 0, 2 * dy, 2 * dx, edge, PALING_H, SIDE_SHADE, 0, 0)) return false;
      previous = next;
      edge += PALING_H;
    }
  }
  return true;
}

// Corner Corner and Twin Road City keep an intact street in the lower
// layer. The jumper can land on it or drive past in the other lane.
static void street_road(void) {
  memset(s_column + WORLD * WORLD, 0, WORLD * WORLD);
  memset(s_low, 0, WORLD * WORLD * sizeof *s_low);
  for (int y = 0; y < WORLD; y++)
    for (int x = 0; x < WORLD; x++)
      s_column[y * WORLD + x] = ground(x + y, LEVEL + ((y - x) >> 1));

  // Follow the visible stringer. The Twin Road jump rises to the east,
  // so its exposed edge runs the other way across the picture.
  for (int i = 0; i < 64; i++)
    for (int h = 0; h < 32; h++)
      s_street_side[i][h] = s_twin ? standing(3008 + i, 1312 - i + h) : standing(1344 + i, 1536 + i + h);
  const ShortJump *jumps = s_twin ? s_twin_jumps : s_corner_jumps;
  const size_t count = (s_twin ? sizeof s_twin_jumps : sizeof s_corner_jumps) / sizeof *jumps;
  for (size_t n = 0; n < count; n++) {
    const ShortJump *r = jumps + n;
    for (int y = r->y; y < r->y + r->depth; y++)
      for (int x = r->x; x < r->x + r->width; x++) {
        const int at = y * WORLD + x, h2 = r->drop == DROP_EAST ? x - r->x : r->y + r->depth - y;
        const int c = standing(x + y, LEVEL + ((y - x - h2) >> 1));
        s_low[at] = (s16)h2;
        s_column[at] = c ? c : 98; // fill the little gaps at the lip
      }
  }
}

static bool plot_runs(void) {
  for (int i = 0; i < s_runs; i++) { // what stands beyond the edge of the map is kept by the plot at the edge
    Run *r = &s_run[i];
    int px = r->x < 0 ? 0 : r->x >= WORLD ? PLOTS - 1 : (int)r->x / PLOT, py = r->y < 0 ? 0 : r->y >= WORLD ? PLOTS - 1 : (int)r->y / PLOT;
    r->plot = (u16)(py * PLOTS + px);
  }
  qsort(s_run, s_runs, sizeof *s_run, by_plot);
  for (int c = 0, i = 0; c <= PLOTS * PLOTS; c++) {
    while (i < s_runs && s_run[i].plot < c) i++;
    s_plot[c] = i;
  }
  return in_a_row();
}

// The first city uses the column buffer to recover its scenery. Once
// those pixels belong to the runs, reuse the back half for shadows.
static void city_shadows(void) {
  memset(s_column + WORLD * WORLD, 0, WORLD * WORLD);
  for (int i = 0; i < s_houses; i++) {
    const House *o = &s_house[i];
    for (int x = o->x0; x <= o->x1; x += 6) {
      contact_shadow(x, o->y0, 15, 88);
      contact_shadow(x, o->y1, 15, 88);
    }
    for (int y = o->y0; y <= o->y1; y += 6) {
      contact_shadow(o->x0, y, 15, 88);
      contact_shadow(o->x1, y, 15, 88);
    }
  }
  for (int i = 0; i < s_runs; i += 4) {
    const Run *r = &s_run[i];
    if (!r->of && !r->h && r->rows > 4)
      contact_shadow((int)r->x, (int)r->y, r->way ? 10 : 6, 76);
  }
}

static bool make(void) {
  size_t size = (size_t)PIC_W * PIC_H;
  if (!s_up) s_up = malloc(size), s_ground = malloc(size), s_seen = malloc(size), s_column = malloc(size), s_low = malloc((size_t)WORLD * WORLD * sizeof *s_low);
  s16 *over = calloc(size, sizeof *over); // where the picture shows raised ground: 0 none, else how near it is, s_in_front's way
  if (!s_up || !s_ground || !s_seen || !s_column || !s_low || !over) { free(over); return false; }
  s_high = s_low;
  const int style = ram16(COURSE) / PER_STYLE;
  s_mercury = ram16(COURSE) == MERCURY_BASE;
  s_venus = ram16(COURSE) == VENUS_BASE;
  s_jupiter = ram16(COURSE) == JUPITER_BASE;
  s_saturn = ram16(COURSE) == SATURN_BASE;
  s_mars = ram16(COURSE) == MARS_BASE;
  s_fans = s_mars ? k_mars_fans : s_saturn ? k_saturn_fans :
           s_venus ? k_venus_fans : s_mercury ? k_mercury_fans : NULL;
  s_base = ram16(COURSE) == MOON_BASE || s_fans || s_jupiter;
  s_wide_base = s_base && !s_mercury && !s_venus;
  s_overpass = ram16(COURSE) == BROKEN_OVERPASS;
  s_corner = ram16(COURSE) == CORNER_CORNER;
  s_twin = ram16(COURSE) == TWIN_ROAD;
  s_snake = ram16(COURSE) == SNAKE_CITY;
  s_sunset = ram16(COURSE) == SUNSET_CITY;
  s_city_bridge = s_snake || s_sunset;
  s_flat_city = s_corner || s_twin;
  s_streets = s_flat_city || s_overpass || s_city_bridge;
  s_hangs = style == FACTORY && !s_base;
  s_hollow = style == FORTRESS || s_hangs;
  paint(0, s_up);
  paint(1, s_ground);
  memcpy(s_map, g.wram + MAP, sizeof s_map);
  memset(s_pit, 0, sizeof s_pit);
  if (s_hangs) pits();
  memset(s_water, 0, sizeof s_water);
  s_sea = style == BEACH;
  s_island = ram16(COURSE) == FIRST_ISLAND;
  s_crab = ram16(COURSE) == CRAB_HILL;
  s_ino = ram16(COURSE) == INOS_ISLAND;
  s_creek = ram16(COURSE) == CREEK_ISLAND;
  s_big_rock = ram16(COURSE) == BIG_ROCK;
  s_whirl = ram16(COURSE) == WHIRLPOOLS;
  s_chain = s_crab || s_ino || s_creek || s_big_rock || s_whirl;
  if (s_big_rock) {
    // The totems and the outer plank are on the shoulder beyond
    // the rider's limit. The isolated slope by the palm is its trunk.
    for (int y = 1472 / PATCH; y < 1776 / PATCH; y++)
      s_map[y * GRID + 1904 / PATCH] = s_map[y * GRID + 1904 / PATCH - 1];
    s_map[(1536 / PATCH) * GRID + 272 / PATCH] = 0;
  }
  switch (ram16(COURSE)) {
    case THE_MAZE: s_sewer = &k_maze; break;
    case FLAME_HALL: s_sewer = &k_flame; break;
    case SEWER_TRAP: s_sewer = &k_trap; break;
    case BLACK_WALLS: s_sewer = &k_black; break;
    case ACROSS_THE_DRAIN: s_sewer = &k_across; break;
    case KINGS_LABYRINTH: s_sewer = &k_king; break;
    default: s_sewer = NULL;
  }
  s_across = s_sewer == &k_across;
  s_spike_walls = s_sewer == &k_trap || s_across;
  s_black = s_sewer == &k_black;
  s_king = s_sewer == &k_king;
  s_sewer_rise = s_sewer ? s_sewer->rise : 0;
  s_storm = ram16(COURSE) == DESERT_STORM;
  s_silent = ram16(COURSE) == SILENT_CIRCUIT;
  s_two_five = ram16(COURSE) == TWO_AND_FIVE;
  s_crown = ram16(COURSE) == CROWN_CIRCUIT;
  s_valley = ram16(COURSE) == DRAGONS_VALLEY;
  s_circuit = s_valley ? &k_valley : s_crown ? &k_crown : s_two_five ? &k_two_five :
              s_silent ? &k_silent : s_storm ? &k_storm : ram16(COURSE) == JUMPING_SQUARE ? &k_square : NULL;
  // The isolated west-facing slope behind the bales at the first
  // bend is bare desert in the picture. Flatten only the camera map.
  if (s_two_five)
    for (int i = 0; i < GRID * GRID; i++)
      if (s_map[i] == 0x2a) s_map[i] = 0;
  // The collision edge runs through the centre of the bike. Give the
  // raised back straight a shoulder on the camera's copy of the map,
  // so the kerb and the three banners stay outside the rider's path.
  if (s_silent)
    for (int x = 160 / PATCH; x < 1088 / PATCH; x++)
      s_map[(128 / PATCH - 1) * GRID + x] = s_map[(128 / PATCH) * GRID + x];
  if ((style == CITY || s_circuit || s_ino) && !s_house) {
    s_house = malloc((HOUSES + TABLE_RAILS) * sizeof *s_house);
    if (!s_house) { free(over); return false; }
  }
  if (s_sea) { // the colours of the sea: where the map has water all around, the deep and the shallows apart
    static u32 count[2][256];
    u32 all[2] = {0, 0};
    const u8 *map = s_map;
    memset(count, 0, sizeof count);
    for (int cy = 1; cy < GRID - 1; cy++)
      for (int cx = 1; cx < GRID - 1; cx++) {
        bool sea = true;
        for (int d = 0; d < 9 && sea; d++) {
          const int m = map[(cy + d / 3 - 1) * GRID + cx + d % 3 - 1];
          sea = !(m & 15) || (((m & 15) == SHALLOWS || (m & 15) == SEA) && !(m >> 4));
        }
        if (!sea || !(map[cy * GRID + cx] & 15)) continue; // not where the map has nothing: the picture may have a rock there
        const int which = (map[cy * GRID + cx] & 15) == SHALLOWS;
        for (int y = cy * PATCH; y < (cy + 1) * PATCH; y++)
          for (int x = cx * PATCH; x < (cx + 1) * PATCH; x++) count[which][s_ground[(((y - x) >> 1) + LEVEL) * PIC_W + x + y]]++, all[which]++;
      }
    s_deep = 0;
    for (int c = 1; c < 256; c++) {
      if (count[0][c] > count[0][s_deep]) s_deep = c;
      if (count[0][c] * OPEN_SEA > all[0] || count[1][c] * OPEN_SEA > all[1])
        for (int k = 1; k < 256; k++) s_water[k] |= (s_island || s_chain ? track_colour(k) == track_colour(c) : g.cgram[k] == g.cgram[c]);
    }
  }
  u8 *raised = survey();
  if (!raised) { free(over); return false; }
  if (s_circuit || s_base || s_chain || s_sewer_rise || s_spike_walls) {
    free(raised);
    free(over);
    s_open = s_edged = s_walled = false;
    s_kept = s_runs = s_houses = s_guards = s_wires = 0;
    if (s_sewer) {
      // Keep the upper layer intact for the lamps, arches and drains.
      s_hollow = false;
      s_skirt.h = 0;
      return sewer() && plot_runs();
    }
    return (s_chain ? island_chain() : s_base ? suspended_base() : dirt_circuit()) && plot_runs();
  }
  // On raised ground the upper layer is the ground itself, and nothing that stands.
  for (int y = 0; y < WORLD; y++)
    for (int x = 0; x < WORLD; x++) {
      for (int which = 1; which <= 2; which++) {
        if (!(raised[y * WORLD + x] & which)) continue;
        float h = (which == 1 ? s_low : s_upper)[y * WORLD + x] * 0.5f;
        for (int k = 0; k < 4; k++) {
          float px = x + (k & 1) * 0.5f, py = y + (k >> 1) * 0.5f;
          int u = (int)(px + py), v = (int)((py - px) * 0.5f + LEVEL - h);
          if (u < PIC_W && v >= 0 && v < PIC_H && over[v * PIC_W + u] < y - x + NEARNESS) over[v * PIC_W + u] = (s16)(y - x + NEARNESS);
        }
      }
    }
  free(raised);
#define WIDEN(a, b) if (over[a] < over[b]) over[a] = over[b]
  for (int v = PIC_H - 1; v > 0; v--) for (int u = 0; u < PIC_W; u++) WIDEN(v * PIC_W + u, (v - 1) * PIC_W + u);
  for (int v = 0; v < PIC_H - 1; v++) for (int u = 0; u < PIC_W; u++) WIDEN(v * PIC_W + u, (v + 1) * PIC_W + u);
  for (int v = 0; v < PIC_H; v++) for (int u = PIC_W - 1; u > 0; u--) WIDEN(v * PIC_W + u, v * PIC_W + u - 1);
#undef WIDEN
  s_kept = 0, s_houses = 0, s_in_front = over;
  s_guards = s_wires = 0;
  if (s_island) {
    island_scenery();
    if (!island_objects()) { free(over); return false; }
  }
  if ((ram16(COURSE) == 0 || s_streets) && !city_rails()) { free(over); return false; }
  if (s_overpass) overpass_road();
  if (s_snake) snake_road();
  if (s_sunset) sunset_road();
  if (s_flat_city) street_road();
  if (style == FACTORY && !(towers() && signs())) { free(over); return false; }
  const bool housed = style != CITY || houses(); // the houses first: one may stand in front of a raised road
  if (ram16(COURSE) == 0) jump_flank(), wooden_jumps();
  if (!s_flat_city && !s_city_bridge) {
    for (size_t i = 0; i < size; i++)
      if (s_up[i] && over[i]) s_ground[i] = s_up[i], s_up[i] = 0;
  }
  free(over);
  s_in_front = NULL;
  if (!housed) return false;
  if (s_streets) {
    s_open = s_edged = s_walled = false;
    s_runs = 0;
    if (!city_fronts() || !house_walls() || !stand_fences()) return false;
    if (s_city_bridge) return street_palings() && city_lights() && city_bridge() && plot_runs();
    if (s_flat_city) return street_palings() && city_lights() && (!s_twin || city_hydrants()) && plot_runs();
    return stand_palings() && overpass_bridge() && city_lights() && city_hydrants() && plot_runs();
  }
  if (s_island) island_ground();
  if (ram16(COURSE) == 0) {
    trim_jump();
    if (!city_fronts()) return false;
  }
  s_open = !s_hollow && style != CITY;
  s_wall.h = s_skirt.h = 0;
  if (s_sewer) return sewer() && plot_runs();
  if (s_hollow) hollow();
  else if (s_open) shows();
  s_walled = style == FORTRESS && piece(false, false, 0, false, &s_wall);
  s_edged = s_walled || (style == FACTORY && piece(false, true, RAIL_GAP, true, &s_wall));
  if (style == FACTORY && s_edged) piece(true, false, GAP, true, &s_skirt), walls(0, true);
  // What is left of the upper layer stands: its runs, column by column from the bottom.
  // But not what the picture has drawn on the side of a step of the ground, a cliff or the
  // flank of a pier: the ground has that side and shows it there.
  u8 *face = s_hollow ? NULL : calloc(size, 1);
  if (!s_hollow && !face) return false;
  for (int road = 0; face && road <= s_two; road++) { // 1: the ground; 2: the upper road, where there is one
    const s16 *field = road ? s_upper : s_low;
    for (int y = 1; y < WORLD; y++)
      for (int x = 1; x < WORLD; x++) {
        const int here = field[y * WORLD + x] / 2, w = ((y - x) >> 1) + LEVEL;
        for (int side = 0; side < 2; side++) { // the step down from the pixel before, towards the picture's side; and up from the pixel to the left
          const int above = side ? here : field[(y - 1) * WORLD + x] / 2, under = side ? field[y * WORLD + x - 1] / 2 : here;
          if (above - under <= DROP) continue;
          for (int v = w - above - FACE_RIM; v <= w - under + FACE_RIM; v++)
            if (v >= 0 && v < PIC_H) face[v * PIC_W + x + y] |= (u8)(1 << road);
          for (int v = w - above; s_open && !road && v <= w - under; v++)
            if (v >= 0 && v < PIC_H && s_seen[v * PIC_W + x + y] < 1 + above / 2) s_seen[v * PIC_W + x + y] = (u8)(1 + above / 2);
        }
      }
  }
  memset(s_plain, 0, sizeof s_plain);
  if (s_open) {
    // The picture has a thing a pixel wider than it is, here and there: so does this.
    for (int v = PIC_H - 1; v > 0; v--) for (int u = 0; u < PIC_W; u++) if (s_seen[v * PIC_W + u] < s_seen[(v - 1) * PIC_W + u]) s_seen[v * PIC_W + u] = s_seen[(v - 1) * PIC_W + u];
    for (int v = 0; v < PIC_H - 1; v++) for (int u = 0; u < PIC_W; u++) if (s_seen[v * PIC_W + u] < s_seen[(v + 1) * PIC_W + u]) s_seen[v * PIC_W + u] = s_seen[(v + 1) * PIC_W + u];
    for (int v = 0; v < PIC_H; v++) for (int u = PIC_W - 1; u > 0; u--) if (s_seen[v * PIC_W + u] < s_seen[v * PIC_W + u - 1]) s_seen[v * PIC_W + u] = s_seen[v * PIC_W + u - 1];
    for (int v = 0; v < PIC_H; v++) for (int u = 0; u < PIC_W - 1; u++) if (s_seen[v * PIC_W + u] < s_seen[v * PIC_W + u + 1]) s_seen[v * PIC_W + u] = s_seen[v * PIC_W + u + 1];
    static u32 count[16][256];
    memset(count, 0, sizeof count);
    for (int y = 0; y < WORLD; y += 2)
      for (int x = 0; x < WORLD; x += 2) {
        const int h = s_low[y * WORLD + x] / 2, at = (((y - x) >> 1) + LEVEL - h) * PIC_W + x + y;
        if (!s_seen[at] || abs((s_seen[at] - 1) * 2 - h) <= OTHER) count[s_map[(y >> 4) * GRID + (x >> 4)] & 15][s_ground[at]]++;
      }
    for (int kind = 0; kind < 16; kind++)
      for (int c = 1; c < 256; c++)
        if (count[kind][c] > count[kind][s_plain[kind]]) s_plain[kind] = (u8)c;
  }
  // Nor what is painted on the road in the open, a strip that speeds a rider up or slows one
  // down: the map has those patches as a kind of their own, and what the picture has all
  // within them lies flat.
  for (int y = 0; face && s_open && y < WORLD; y++)
    for (int x = 0; x < WORLD; x++) {
      const int kind = s_map[(y >> 4) * GRID + (x >> 4)] & 15;
      if (kind != PAD && kind != MIRE) continue;
      const int w = ((y - x) >> 1) + LEVEL - s_low[y * WORLD + x] / 2;
      for (int v = w - PAD_RIM; v <= w + PAD_RIM; v++)
        if (v >= 0 && v < PIC_H) face[v * PIC_W + x + y] |= PAINTED;
    }
  s_runs = 0;
  static int first[PIC_W + 1];
  for (int v0 = 0; v0 < PIC_H; v0 += 64)
    for (int u0 = 0; u0 < PIC_W; u0 += 64)
      for (int v = v0; v < v0 + 64; v++)
        for (int u = u0; u < u0 + 64; u++) s_column[u * PIC_H + v] = s_up[v * PIC_W + u];
  for (int u = 0; u < PIC_W; u++) {
    const u8 *column = s_column + u * PIC_H;
    first[u] = s_runs;
    for (int v = PIC_H - 1; v >= 0;) {
      if (!column[v]) { v--; continue; }
      int bottom = v, on_face = 0, on_deck = 0, on_pad = 0;
      while (v >= 0 && column[v]) on_face += face && face[v * PIC_W + u] & 1, on_deck += face && face[v * PIC_W + u] & 2, on_pad += face && face[v * PIC_W + u] & PAINTED, v--;
      if (on_pad == bottom - v) {
        for (int k = v + 1; k <= bottom; k++) s_ground[k * PIC_W + u] = s_up[k * PIC_W + u], s_up[k * PIC_W + u] = 0;
        continue;
      }
      if (on_face * 4 >= (bottom - v) * 3) continue;
      if (!add_run(u, bottom, bottom - v)) { free(face); return false; }
      s_run[s_runs - 1].deck = on_deck * 4 >= (bottom - v) * 3;
    }
  }
  free(face);
  first[PIC_W] = s_runs;
  if (!small_things(first)) return false;
  // In the fortress the near wall is built, and the picture has it cut away: what is left of
  // the cut, a rim along the near edge of the road, is no thing that stands there.
  for (int i = 0; s_walled && i < s_runs; i++) {
    const int x = (int)s_run[i].x, y = (int)s_run[i].y;
    if (s_run[i].turns && (!is_ground((x - AT_EDGE) / PATCH, y / PATCH) || !is_ground(x / PATCH, (y + AT_EDGE) / PATCH))) s_run[i].rows = 0;
  }
  // In the factory only the towers stand out on the nothing. What else does, far from all
  // ground, is a piece of what hangs under an edge that the tidying of the edge left: it
  // would stand there as a mast.
  for (int i = 0; s_hangs && i < s_runs; i++) {
    const int cx = (int)s_run[i].x / PATCH, cy = (int)s_run[i].y / PATCH;
    bool near = !s_run[i].turns;
    for (int k = 0; k < (2 * FAR_OUT + 1) * (2 * FAR_OUT + 1) && !near; k++) near = is_ground(cx + k % (2 * FAR_OUT + 1) - FAR_OUT, cy + k / (2 * FAR_OUT + 1) - FAR_OUT);
    if (!near) s_run[i].rows = 0;
  }
  if (s_hollow && !straighten(first)) return false;
  // A wall is as wide as its foot is long: from a run to the one beside it whose foot is the
  // next of the same line. One that has none to its right goes on the way it came.
  for (int u = 0; u + 1 < PIC_W; u++)
    for (int i = first[u]; i < first[u + 1]; i++) {
      int best = -1;
      if (s_run[i].turns) continue;
      for (int j = first[u + 1]; j < first[u + 2]; j++)
        if (abs(s_run[j].base - s_run[i].base) <= 2 && (best < 0 || abs(s_run[j].base - s_run[i].base) < abs(s_run[best].base - s_run[i].base))) best = j;
      if (best >= 0 && fabsf(s_run[best].x - s_run[i].x) + fabsf(s_run[best].y - s_run[i].y) < FAR_APART) s_run[i].dx = s_run[best].x - s_run[i].x, s_run[i].dy = s_run[best].y - s_run[i].y;
    }
  for (int u = PIC_W - 1; u > 0; u--)
    for (int i = first[u]; i < first[u + 1]; i++) {
      Run *r = &s_run[i];
      if (r->turns || r->dx != 0 || r->dy != 0) continue;
      r->dx = r->dy = 0.5f; // seen from the game's side, if nothing says more
      for (int j = first[u - 1]; j < first[u]; j++)
        if (!s_run[j].turns && abs(s_run[j].base - r->base) <= 2 && (s_run[j].dx != 0 || s_run[j].dy != 0)) r->dx = s_run[j].dx, r->dy = s_run[j].dy;
    }
  for (int i = 0; i < s_runs; i++) { // each run keeps its pixels, from the lowest up
    Run *r = &s_run[i];
    u8 *to = keep((u32)r->rows);
    if (!to) return false;
    r->at = (u32)(to - s_pixels_up);
    for (int k = 0; k < r->rows; k++) to[k] = s_column[r->column * PIC_H + r->foot - 1 - k];
  }
  if (style == FACTORY && s_edged) {
    if (!far_rails(first) || !rejoin(first)) return false;
  }
  if (style == FACTORY && !(stand_towers() && stand_signs())) return false;
  if (s_walled && !mend(first)) return false;
  int left = 0;
  for (int i = 0; i < s_runs; i++) // those that were given up
    if (s_run[i].rows) s_run[left++] = s_run[i];
  s_runs = left;
  for (int i = 0; s_walled && i < s_runs; i++)
    if (!s_run[i].turns && s_run[i].rows >= LOW_WALL) s_run[i].low = COPING;
  if (s_edged && !walls(s_walled ? COPING : 0, false)) return false;
  if (!house_walls() || !stand_fences()) return false;
  if (ram16(COURSE) == 0) {
    if (!stand_palings()) return false;
    city_shadows();
  }
  if (s_island && !stand_island()) return false;
  // The colour of the side of a step, for those sides nothing is known of: the one most of
  // the sides the picture shows have.
  static u32 sides[256];
  memset(sides, 0, sizeof sides);
  for (int y = PATCH; y < WORLD; y += PATCH)
    for (int x = 0; x < WORLD; x++) {
      const int above = s_high[(y - 1) * WORLD + x] / 2, under = s_high[y * WORLD + x] / 2;
      for (int down = 2; down < above - under - 1; down++) {
        const int u = x + y, v = ((y - x) >> 1) + LEVEL - above + down;
        if (v < 0 || v >= PIC_H) continue;
        const int c = s_up[v * PIC_W + u] ? s_up[v * PIC_W + u] : s_ground[v * PIC_W + u];
        sides[c]++;
      }
    }
  s_side = 0;
  for (int c = 1; c < 256; c++)
    if (sides[c] > sides[s_side]) s_side = c;
  if (s_open) faces();
  if (s_island) island_coast();
  if (s_walled) uncover();
  return plot_runs();
}

// What the track was made from. It does not change while a race runs.
static u64 signature(void) {
  u64 h = 0x9e3779b97f4a7c15ull ^ (u64)ram16(COURSE) ^ (u64)wide_track() << 20 ^ (u64)g.bgnba[0] << 24 ^ (u64)g.bgnba[1] << 28;
  const u8 *level = g.wram + MAP, *tiles = (const u8 *)g.vram;
  for (u32 i = 0; i < 0xec00; i += 8) { u64 v; memcpy(&v, level + i, 8); h = (h ^ v) * 0x100000001b3ull; h ^= h >> 29; }
  for (u32 i = ((g.bgnba[0] & 7) << 13); i < ((u32)(g.bgnba[0] & 7) << 13) + 0x6000 && i < sizeof g.vram; i += 8) { u64 v; memcpy(&v, tiles + i, 8); h = (h ^ v) * 0x100000001b3ull; h ^= h >> 29; }
  return h;
}

// ---- the riders ---------------------------------------------------------------------------------
// On the road with nothing around it: true if the picture shows other ground at this place
// than ground so high, so that the place itself is behind that and the picture has nothing of it.
static inline bool elsewhere(float u, float v, float h) {
  if (u < 0 || v < 0 || u >= PIC_W || v >= PIC_H) return false;
  const int seen = s_seen[(int)v * PIC_W + (int)u];
  return seen && fabsf((seen - 1) * 2 - h) > OTHER;
}

typedef struct { bool on, there; float x, y, z; int facing, speed, action; u16 pose; bool mirrored; } Rider; // on: to be drawn; there: in the race
// The game works on the next picture while the PPU draws this one, so the riders are read
// when it has finished: where they will be, where they are in this picture, and before it.
static PER_VIEW Rider s_next[RIDERS], s_now[RIDERS], s_before[RIDERS];
static PER_VIEW float s_back; // this picture lies so far back towards the previous frame, 0 to 1

// The drawings of a machine. The game names one by where its list of pieces is, at 7e:4000
// and up, one machine after the other: a count, a byte for each piece that says whether it is
// a big one, and at +$1800, +$3000 and +$4800 a word for each: where its middle is from the
// point of the road the machine stands on, to the right and down, and its tile, with the
// bits that mirror it. The lists of a machine lie one behind the other:
//   the three mice     the sixteen ways it looks, from the one seen from behind on; then for
//                      nine of them (from behind, and on round to the one seen from the front)
//                      eight more each: leaning left, right, reared half and full, in the
//                      air, and a second drawing of some. The other seven are mirrored.
//   the three others   rows of those nine ways, the one seen from the front first.
//                      Three, five and one of them: what comes after in a list is no way it looks
//                      but a thing that happens to it (it falls, it cheers, a whirlwind has it),
//                      and that is drawn as the game has it.
// The pixels are in the ROM. Bank $81 has a line for each drawing: its name, where its
// pixels are, a byte. They are rows of tiles, each with its length in front, bit 15 on the
// last: a sheet of 16 tiles a row that the pieces are cut from. A tile that the sheet does
// not have is one the game animates by itself; that is taken from where the game has it.
enum { MACHINES = 6, LISTS = 128, WAYS = 16, FROM_BEHIND = 14, FROM_FRONT = 6, NINE = 9, EACH = 8, LEANS = 4, OTHER_WAY = 2 };
enum { FIRST_LIST = 0x4000, LAST_LIST = 0x5800, PIECES = 12, DX = 0x1800, DY = 0x3000, TILE = 0x4800, SHEET_ROWS = 8 };
static const u16 k_machine[MACHINES + 1] = {0x4000, 0x448c, 0x492e, 0x4d76, 0x4e80, 0x5034, LAST_LIST};
static const u8 k_rows[MACHINES] = {0, 0, 0, 3, 5, 1}; // of the others: so many rows of nine ways
static u16 s_list[MACHINES][LISTS];
static int s_lists[MACHINES];
static u32 s_pixels[LAST_LIST - FIRST_LIST]; // where in the ROM the pixels of a drawing are, 0: nowhere
static const u8 *s_pixels_of;                // the ROM they were looked up in

static void find_pixels(void) {
  if (s_pixels_of == g_rom) return;
  s_pixels_of = g_rom;
  memset(s_pixels, 0, sizeof s_pixels);
  for (u32 i = 0x8000; i < 0xfffa; i++) {
    const u8 *p = g_rom + i;
    int name = p[0] | p[1] << 8, at = p[2] | p[3] << 8, bank = p[4];
    if (name < FIRST_LIST || name >= LAST_LIST || at < 0x8000 || bank < 0x95 || bank > 0x9f) continue; // $95 to $97 hold a few: a mouse in the air from behind is one
    u32 o = ((u32)(bank & 0x7f) << 15 | (at & 0x7fff)) & g_rom_mask;
    int length = (g_rom[o] | g_rom[(o + 1) & g_rom_mask] << 8) & 0x7fff;
    if (!length || length % 32 || length > 0x200) continue;
    if (!s_pixels[name - FIRST_LIST] || o < s_pixels[name - FIRST_LIST]) s_pixels[name - FIRST_LIST] = o;
  }
}

static void find_lists(void) {
  for (int m = 0; m < MACHINES; m++) {
    s_lists[m] = 0;
    for (int p = k_machine[m]; p < k_machine[m + 1] && s_lists[m] < LISTS;) {
      int n = g.wram[p];
      if (!n || n > PIECES) break;
      s_list[m][s_lists[m]++] = (u16)p;
      p += 2 * n;
    }
  }
}

static bool drawn(int m, int i) { return i >= 0 && i < s_lists[m] && s_pixels[s_list[m][i] - FIRST_LIST]; }

// The drawing that shows a machine so many sixteenths further round than this one does.
static u16 turned(u16 pose, bool *mirrored, int by) {
  if (pose < FIRST_LIST || pose >= LAST_LIST || !(by & (WAYS - 1))) return pose;
  int m = 0, i = 0;
  while (m + 1 < MACHINES && pose >= k_machine[m + 1]) m++;
  while (i < s_lists[m] && s_list[m][i] != pose) i++;
  if (i == s_lists[m]) return pose;
  const bool mice = m < 3;
  int kind, way; // way: which of the sixteen, kind: which drawing of that way; -1: the plain one of the mice
  if (mice && i < WAYS) kind = -1, way = (FROM_BEHIND + i) & (WAYS - 1);
  else if (mice) kind = (i - WAYS) % EACH, way = (FROM_BEHIND + (i - WAYS) / EACH) & (WAYS - 1);
  else kind = i / NINE, way = (FROM_FRONT - i % NINE) & (WAYS - 1);
  if (mice ? i >= WAYS + NINE * EACH : i >= k_rows[m] * NINE) return pose;
  if (*mirrored) { // what it shows is the other side of what the drawing is
    way = (FROM_BEHIND - 2 - way) & (WAYS - 1);
    if (mice && kind >= 0 && kind < LEANS) kind ^= OTHER_WAY;
  }
  way = (way + by) & (WAYS - 1);
  int to;
  bool flip = false;
  if (kind < 0) to = (way - FROM_BEHIND) & (WAYS - 1);
  else {
    int nth = mice ? (way - FROM_BEHIND) & (WAYS - 1) : (FROM_FRONT - way) & (WAYS - 1);
    if (nth >= NINE) {
      flip = true;
      way = (FROM_BEHIND - 2 - way) & (WAYS - 1);
      nth = mice ? (way - FROM_BEHIND) & (WAYS - 1) : (FROM_FRONT - way) & (WAYS - 1);
      if (mice && kind < LEANS) kind ^= OTHER_WAY;
    }
    to = mice ? WAYS + nth * EACH + kind : kind * NINE + nth;
  }
  if (!drawn(m, to)) return pose;
  *mirrored = flip;
  return s_list[m][to];
}

// A drawing, as places in the sprite palette of its rider, the point of the road at AX, AY.
enum { CAN_W = 96, CAN_H = 120, AX = 48, AY = 84, MIRROR = -2 };
static bool draw(u8 can[CAN_H][CAN_W], u16 pose, bool mirrored, int rider) {
  memset(can, 0, CAN_H * CAN_W);
  if (pose < FIRST_LIST || pose >= LAST_LIST || !s_pixels[pose - FIRST_LIST]) return false;
  u32 row_at[SHEET_ROWS];
  int row_tiles[SHEET_ROWS], rows = 0;
  for (u32 o = s_pixels[pose - FIRST_LIST]; rows < SHEET_ROWS;) {
    int length = g_rom[o & g_rom_mask] | g_rom[(o + 1) & g_rom_mask] << 8;
    row_at[rows] = o + 2, row_tiles[rows++] = (length & 0x7fff) / 32;
    if (length & 0x8000) break;
    o += 2 + (length & 0x7fff);
  }
  // where the game keeps the sheet of this rider, for the tiles it animates
  const u32 own = ((u32)(g.obsel & 7) << 13) + (u32)(((rider >> 1) << 6) + ((rider & 1) << 3)) * 16;
  int n = g.wram[pose];
  if (!n || n > PIECES) return false;
  for (int i = n - 1; i >= 0; i--) { // the first piece is in front
    const u8 *at = g.wram + pose + 2 * i;
    int size = at[1] ? 32 : 16, tile = at[TILE] | at[TILE + 1] << 8;
    int left = AX + word(at + DX) - size / 2, top = AY + word(at + DY) - size / 2;
    for (int y = 0; y < size; y++)
      for (int x = 0; x < size; x++) {
        int sx = tile & 0x4000 ? size - 1 - x : x, sy = tile & 0x8000 ? size - 1 - y : y;
        int t = (tile & 0x1ff) + (sy >> 3) * 16 + (sx >> 3), r = t >> 4, c = t & 15, bit = 7 - (sx & 7), v;
        if (r < rows && c < row_tiles[r]) {
          const u8 *p = g_rom + ((row_at[r] + c * 32) & g_rom_mask) + (sy & 7) * 2;
          v = (p[0] >> bit & 1) | (p[1] >> bit & 1) << 1 | (p[16] >> bit & 1) << 2 | (p[17] >> bit & 1) << 3;
        } else {
          u16 a = g.vram[(own + t * 16 + (sy & 7)) & 0x7fff], b = g.vram[(own + t * 16 + 8 + (sy & 7)) & 0x7fff];
          v = (a >> bit & 1) | (a >> (8 + bit) & 1) << 1 | (b >> bit & 1) << 2 | (b >> (8 + bit) & 1) << 3;
        }
        int px = mirrored ? AX + MIRROR - (left + x - AX) : left + x, py = top + y;
        if (v && px >= 0 && px < CAN_W && py >= 0 && py < CAN_H) can[py][px] = (u8)v;
      }
  }
  return true;
}

static bool sewer_recovery(int course) {
  return course == SEWER_TRAP || course == BLACK_WALLS || course == ACROSS_THE_DRAIN || course == KINGS_LABYRINTH;
}

static bool has_recovery(void) {
  int course = ram16(COURSE);
  return course == MERCURY_BASE || course == VENUS_BASE || course == SATURN_BASE || course == MARS_BASE || sewer_recovery(course);
}

static int bike_speed(int k) { return word(g.wram + BIKE + k * RECORD + SPEED); }

int chase_facing(int k) {
  const u8 *body = g.wram + BODY + k * RECORD;
  const int facing = body[FACING];
  // On the grid the game stores the start of the direction sector
  // (0, 64, 128 or 192). The first throttle input centres it, even
  // before the wheels move. Aim the camera and lamps there from the start.
  if (!(facing & 63) && word(body + ACT) == GROUND && !bike_speed(k)) return facing + AHEAD;
  return facing;
}

void chase_end_frame(void) {
  for (int k = 0; k < RIDERS; k++) {
    const u8 *body = g.wram + BODY + k * RECORD;
    Rider *r = &s_next[k];
    int act = word(body + ACT);
    r->action = act;
    r->speed = bike_speed(k);
    r->on = act != 0 && (act != SUNK || has_recovery());
    r->there = act != 0; // the camera follows the crane even when the game draws the rider in the foreground
    r->x = place(body + AT);
    r->y = place(body + AT + 4);
    r->pose = (u16)word(body + POSE);
    r->z = (float)word(body + HEIGHT) + (r->pose >= k_machine[FLOATS] && r->pose < k_machine[FLOATS + 1] ? (float)word(body + LIFT) : 0);
    r->facing = chase_facing(k);
    r->mirrored = body[POSE + 2] & MIRRORED;
    if (act == SUNK && (ram16(COURSE) == VENUS_BASE || ram16(COURSE) == SATURN_BASE || ram16(COURSE) == MARS_BASE ||
                        ram16(COURSE) == BLACK_WALLS || ram16(COURSE) == ACROSS_THE_DRAIN ||
                        ram16(COURSE) == KINGS_LABYRINTH)) {
      // The bike flashes on alternate frames. Keep it attached to the
      // claw until release, then resume the invincibility flash.
      if (!r->pose && s_now[k].on) {
        r->pose = s_now[k].pose;
        r->mirrored = s_now[k].mirrored;
      }
      // The crane starts its horizontal return at the height of the
      // pit. Keep the wheels outside the girder until they clear it.
      if (ram16(COURSE) == VENUS_BASE && r->z < VENUS_LOW && r->x >= VENUS_LEFT && r->x < VENUS_RIGHT)
        r->x = r->x < (VENUS_LEFT + VENUS_RIGHT) / 2 ? VENUS_LEFT - 1 : VENUS_RIGHT + 1;
      if (ram16(COURSE) == SATURN_BASE && r->z < 128 && r->x >= 1472 && r->x < 1552 && r->y >= 1024 && r->y < 1376)
        r->x = fminf(r->x, 1536 - BIKE_HALF);
      if (ram16(COURSE) == MARS_BASE && r->z < 160 && r->x >= 1728 && r->x < 1808 && r->y >= 1024 && r->y < 1504)
        r->x = fminf(r->x, 1792 - BIKE_HALF);
    }
  }
}

// ---- the camera ---------------------------------------------------------------------------------
// It stands behind the rider of its player and looks the way the machine does. Not at once:
// it turns after it, and when the machine spins or slides the camera keeps looking where it
// goes.
typedef struct {
  bool set;
  float x, y, h, a;
  float widen, bank, sprung, velocity;
  float aside_x, aside_y, turn, rail, rail_sample;
  u64 clearance_frame;
  int way, candidate; // relative rider directions in sixteenths of a turn
} Eye;
static PER_VIEW Eye s_eye[2], s_eye_before[2];
static const float k_follow = 0.22f, k_rise = 0.18f, k_astray = 1.2f, k_above = 8;

static float around(float a) { // an angle, between half a turn back and half a turn on
  while (a > TURN / 2) a -= TURN;
  while (a < -TURN / 2) a += TURN;
  return a;
}

// Whose the view of player p of this machine is: in a party every machine has one, of a player of its own.
static int own(int p) { return party_followed() ? party_followed() : p; }

static void follow(int p) {
  const Rider *r = &s_now[own(p)], *was = &s_before[own(p)];
  Eye *e = &s_eye[p];
  s_eye_before[p] = *e;
  if (!r->there) return;
  float to = (float)(r->facing - AHEAD) * (TURN / 256), dx = r->x - was->x, dy = r->y - was->y, pace = hypotf(dx, dy);
  if (!e->set || !was->there || pace >= JUMP) { // set down somewhere else
    *e = (Eye){.set = true, .x = r->x, .y = r->y, .h = r->z, .a = to, .sprung = r->z};
    s_eye_before[p] = *e;
    return;
  }
  // A rebound reverses travel, not the direction of the bike. Contact
  // can push the rider back one tick before the signed speed catches up.
  // Keep following genuine slides and spins, but never turn after the claw.
  const bool riding = r->action == GROUND || r->action == AIR;
  const int course = ram16(COURSE);
  if (pace > 1.5f && r->speed >= 0 && r->action != SUNK && ram16(BODY + own(p) * RECORD + ACT) != SUNK &&
      !(course == VENUS_BASE && r->z < VENUS_LOW)) {
    const float travel = atan2f(dy, dx), slip = fabsf(around(to - travel));
    if (slip > k_astray && (!riding || slip < TURN / 4)) to = travel;
  }
  e->x = r->x, e->y = r->y;
  e->h += (r->z - e->h) * k_rise;
  if (e->h > r->z + k_above) e->h = r->z + k_above; // down a drop no slower than that: the wheels stay in the picture
  // Cap the catch-up step if an impact abruptly changes the heading.
  const float yaw = fmaxf(-TURN / 36, fminf(TURN / 36, around(to - e->a) * k_follow));
  e->a = around(e->a + yaw);

  // Integrate once per game tick. Interpolated frames only sample this pair
  // of eyes, so refresh rate and the number of views don't change the ride.
  const float speed = riding ? fmaxf(0, r->speed) : 0;
  const float cruise = fminf(1, speed / 3000);
  const float boost = fminf(1, fmaxf(0, (speed - 3200) / 1100));
  const float target = 0.095f * cruise * cruise + 0.10f * boost;
  e->widen += (target - e->widen) * (target > e->widen ? 0.16f : 0.07f);
  // Ignore spins, collisions and the crane pulling the rider backwards.
  const float steer = fabsf(yaw) > 0.16f ? 0 : fminf(1, fmaxf(-1, yaw * 17));
  e->bank += (steer * cruise - e->bank) * 0.13f;
  // Damped vertical travel absorbs the bounce on touchdown. Bound the
  // lag on steep drops and discard momentum on recovery.
  e->velocity = 0.58f * e->velocity + 0.105f * (r->z - e->sprung);
  e->sprung += e->velocity;
  if (!riding || e->sprung > r->z + k_above || e->sprung < r->z - 18) {
    e->sprung = riding ? fmaxf(r->z - 18, fminf(r->z + k_above, e->sprung)) : e->h;
    e->velocity = 0;
  }
}

void chase_begin_frame(void) {
  static PER_VIEW u64 last;
  if (g.frame != last + 1) { // switched camera, rewound or loaded another save
    memset(s_eye, 0, sizeof s_eye);
    memset(s_next, 0, sizeof s_next);
  }
  last = g.frame;
  memcpy(s_before, s_now, sizeof s_now);
  memcpy(s_now, s_next, sizeof s_now);
  for (int p = 0; p < 2; p++) follow(p);
}

static PER_VIEW int s_ox[MAX_H], s_oy[MAX_H];
static PER_VIEW bool s_known[MAX_H];
void chase_line(int line) { s_known[line - 1] = wide_origin(0, line, &s_ox[line - 1], &s_oy[line - 1]); }

// ---- the picture --------------------------------------------------------------------------------
// How far behind its rider the camera stands and how high above it, how long its lens is in
// pixels, and on which row of its view the horizon lies: for a whole picture, and for one of
// the two halves two players have.
typedef struct { float back, up, focal; int horizon; } Lens;
static const Lens k_whole = {133, 76, 200, 70}, k_half = {120, 52, 130, 30};
static const float k_far = 1400, k_near = 6, k_close = 40, k_stride = 8, k_skip = 2;
// The sky above a track, and the haze things far away fade into: city, beach, fortress,
// desert, factory.
static const u32 k_sky[STYLES + 1][2] = {{0x34508c, 0xb4b4c4}, {0x2a70c8, 0xb8dcec}, {0x08080f, 0x2c2c40}, {0x4468b0, 0xe4c898}, {0x0c0c14, 0x3c3c4c}, {0x34508c, 0xb4b4c4}};
enum { SHADOW_ROUND = 9, SHADOW_LONG = 20, SHADOW = 96, BEHIND = 36, FLOOR_BACK = 3, UNLIT = 28, SIDE_ROWS = 8, FENCE = 64 }; // of 256: what a shadow takes, and the side of a wall the picture does not show
// What stands between the camera and its rider is left out, this far to both sides of the
// line between them and up to this far in front of the rider: a window to see the rider through.
// What stands right before the camera is a few pixels of a wall, each as big as a hand. It
// thins out towards the camera instead, through a mesh, and is gone before it gets there.
// Not the walls of the fortress: there is nothing behind them to be seen through them.
static const float k_full = 64, k_gone = 28;
static const float k_sign_full = 120, k_sign_gone = 64; // a sign hangs where the camera is, and is gone before it is all the camera sees
// What is drawn larger than this, in pixels of the screen to one of its own, has the steps
// of its slanting lines rounded: a corner of a pixel takes the colour of the two pixels it
// lies between, where those are of one colour and the two across from them are not.
static const float k_large = 1.7f;
static inline bool one_colour(u8 a, u8 b) { return a == b || (a && b && g.cgram[a] == g.cgram[b]); }
// The pixels of a run. The rail: the picture draws its posts as seen from one end of it. A
// PIECE of it that the camera sees from the other end is that piece as in a mirror.
static inline const u8 *pixels_of(const Run *r, float from_x, float from_y) {
  if (r->built && r->way) {
    const int middle = ((int)(r->way == 1 ? r->x : r->y) & -PIECE) + PIECE / 2;
    if (r->way == 1 ? middle < from_x : middle > from_y) return s_pixels_up + 2 * (size_t)s_wall.at + (size_t)(PIECE - 1) * s_wall.h - r->at;
  }
  return s_pixels_up + r->at;
}
static const u8 k_mesh[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
static const float k_window = 22, k_before = 8, k_below = 12, k_rider = 16, k_taper = 30, k_reach = 10, k_touch = 2;
enum { IN_FRONT = 6, BESIDE = 6 }; // a house is in the way from this far before the camera, and this near beside the line
enum { SHADOW_TILE = 266, SHADOW_PALETTE = 6, DRIFTER = 4, DRIFT_A = 0x1ec, DRIFT_B = 0x1ee, PANEL = 3, OWN_TILES = 0xc0 };

static bool drifter(int slot, int tile) {
  return (slot == DRIFTER || slot == DRIFTER + 1) && (tile == DRIFT_A || tile == DRIFT_B);
}

bool chase_drifter(int slot, int tile) {
  // During recovery the game raises the bike to the priority of
  // the counters. Draw it at the end of the crane instead.
  if (slot >= 64 && tile < OWN_TILES && has_recovery()) {
    // In the sewers the last foreground drawing survives one frame
    // after the claw starts to lower the bike.
    const int attr = g.oam[4 * slot + 3], k = attr >> 1 & 7;
    if (k < RIDERS && (ram16(BODY + k * RECORD + ACT) == SUNK ||
                       (sewer_recovery(ram16(COURSE)) && (attr >> 4 & 3) == PANEL))) return true;
  }
  return drifter(slot, tile) && (ram16(COURSE) / PER_STYLE == CITY || (ram16(COURSE) >= THE_MAZE && ram16(COURSE) <= KINGS_LABYRINTH) ||
                                  (ram16(COURSE) >= JUMPING_SQUARE && ram16(COURSE) <= DRAGONS_VALLEY) ||
                                  (ram16(COURSE) >= MOON_BASE && ram16(COURSE) <= MARS_BASE));
}

static PER_VIEW u32 (*p_view)[MAX_H][MAX_W];
#define s_view (*p_view)
// Once all surfaces and lights have been drawn the depth buffer is free
// to hold the banked view, without allocating an extra frame per rider.
static PER_VIEW union { float z[MAX_H][MAX_W]; u32 rolled[MAX_H][MAX_W]; } *p_depth;
#define s_depth (p_depth->z)
static PER_VIEW u16 (*p_surface)[MAX_H][MAX_W];
#define s_surface (*p_surface)
static PER_VIEW u32 s_rgb[256];

static inline u32 mix(u32 c, u32 to, int part) { // part of 256
  u32 rb = (((c & 0xff00ff) * (u32)(256 - part) + (to & 0xff00ff) * (u32)part) >> 8) & 0xff00ff;
  u32 gg = (((c & 0x00ff00) * (u32)(256 - part) + (to & 0x00ff00) * (u32)part) >> 8) & 0x00ff00;
  return rb | gg;
}
// The sky. The game has none: its picture is the track seen from above. Here there is a
// horizon, and above it was one colour running into another. Each kind of track has a sky
// of its own now, painted once, a ring around the track that turns as the camera turns:
// what is in it is far away, so it tells which way the road bends and nothing else. It is
// made of the few colours a sky of this game would have, in flat steps, not of pictures.
enum { SKY_W = 1280, SKY_H = 96 }; // all the way round, and from the horizon up: one pixel a pixel of the whole view
static u32 s_sky[SKY_H][SKY_W];
static int s_sky_of = -1;
static bool s_moon;
static inline u32 sky_hash(u32 n) {
  n ^= n >> 16, n *= 0x7feb352du, n ^= n >> 15, n *= 0x846ca68bu, n ^= n >> 16;
  return n;
}
static inline float sky_at(int x, int y, int round, u32 seed) { // one of a grid of chances, the same again after so many
  x %= round;
  if (x < 0) x += round;
  return (float)(sky_hash((u32)x * 0x9e3779b1u ^ (u32)(y + 4096) * 0x85ebca6bu ^ seed) & 0xffff) * (1.0f / 65535);
}
static float sky_noise(float x, float y, int round, u32 seed) {
  const int xi = (int)floorf(x), yi = (int)floorf(y);
  float fx = x - (float)xi, fy = y - (float)yi;
  fx = fx * fx * (3 - 2 * fx), fy = fy * fy * (3 - 2 * fy);
  const float a = sky_at(xi, yi, round, seed), b = sky_at(xi + 1, yi, round, seed), c = sky_at(xi, yi + 1, round, seed), d = sky_at(xi + 1, yi + 1, round, seed);
  return a + (b - a) * fx + (c - a + (a - b - c + d) * fx) * fy;
}
// Clouds: so many of them around the ring, each so many rows thick.
static float sky_cloud(int col, float row, int round, float thick, u32 seed) {
  float sum = 0, part = 0.5f;
  for (int k = 0; k < 4; k++, part *= 0.5f, round *= 2, thick *= 0.5f) sum += part * sky_noise((float)col * (float)round / SKY_W, row / (thick < 3 ? 3 : thick), round, seed + (u32)k * 977);
  return sum * (1 / 0.9375f);
}
static inline u32 sky_colour(u32 c) { return (c & 0xf8f8f8) | (c >> 5 & 0x070707); } // one the game could show
typedef struct {
  u32 top, cloud[3]; // the sky overhead; a cloud: lit from above, itself, in its own shade
  u8 clouds, from, to, thick, round, hazed; // streaks: how much of the sky they take, of 256; between which rows; how thick, how many around; how much the horizon takes of them
  u8 heaps, heap_at[3], heap_high[3]; // heaped clouds, flat below: how much of the ring, and the rows each row of them floats at, how high it heaps
  u32 light, far, near; // the sun or the moon, and what stands at the horizon, far and less far
  s16 light_at; // where around the ring
  u8 light_up, light_wide, stars;
} Sky;
static const Sky k_skies[STYLES + 1] = {
  {0x34508c, {0xf4f4fc, 0xd4d8ec, 0xa4acd0}, 70, 40, 78, 12, 7, 120, 110, {32, 24, 0}, {16, 9, 0}, 0xfffce8, 0x6c7498, 0x4c5478, 300, 54, 6, 0},   // city: a hazy day over roofs
  {0x2a70c8, {0xffffff, 0xe4f0fc, 0xa8c8ec}, 0, 0, 0, 1, 1, 110, 124, {32, 20, 11}, {22, 12, 6}, 0xfffad8, 0x6aa8b4, 0x3c8c80, 980, 50, 7, 0},      // beach: sun, heaped clouds, islands
  {0x08080f, {0x3c3c58, 0x2c2c44, 0x1c1c2c}, 70, 10, 60, 10, 6, 60, 0, {0, 0, 0}, {0, 0, 0}, 0xdcdcc4, 0x14141f, 0x08080e, 760, 40, 8, 255},        // fortress: night, a moon, crags
  {0x4468b0, {0xfff4dc, 0xf4dcc0, 0xd8b498}, 64, 26, 80, 8, 5, 90, 0, {0, 0, 0}, {0, 0, 0}, 0xfff4c8, 0xb88c70, 0x9c6c50, 200, 13, 10, 0},          // desert: a low sun, table rocks, thin cloud
  {0x0c0c14, {0x54506c, 0x403c54, 0x2a2838}, 120, 8, 64, 14, 6, 50, 0, {0, 0, 0}, {0, 0, 0}, 0xb05868, 0x22222c, 0x12121a, 520, 2, 40, 90},         // factory: smoke, a glow, chimneys
  {0x34508c, {0xf4f4fc, 0xd4d8ec, 0xa4acd0}, 70, 40, 78, 12, 7, 120, 110, {32, 24, 0}, {16, 9, 0}, 0xfffce8, 0x6c7498, 0x4c5478, 300, 54, 6, 0},
};
static void sky_paint(int style, bool night) {
  static s16 far[SKY_W], near[SKY_W], lamp[SKY_W]; // how high each column of the horizon stands; a light on top of it
  Sky sky = k_skies[style];
  const Sky *o = &sky;
  if (night && style != FORTRESS && style != FACTORY) {
    sky.top = 0x080c28;
    sky.cloud[0] = 0x545c88, sky.cloud[1] = 0x343e68, sky.cloud[2] = 0x252c54;
    sky.far = 0x242a50, sky.near = 0x101634;
    sky.stars = 240, sky.light = 0xfff4d0, sky.light_wide = 7, sky.light_up = 48;
    sky.heaps /= 2;
  }
  const u32 haze = night ? lights_horizon(k_sky[style][1]) : k_sky[style][1], seed = 0x5eed + (u32)style * 7919;
  memset(lamp, 0, sizeof lamp);
  for (int c = 0; c < SKY_W; c++) far[c] = near[c] = 0;
  switch (style) {
  case 1: // islands: low backs, here and there
    for (int c = 0; c < SKY_W; c++) {
      const float land = sky_noise((float)c * 7 / SKY_W, 0, 7, seed + 1), back = sky_noise((float)c * 40 / SKY_W, 0, 40, seed + 2);
      far[c] = land > 0.56f ? (s16)((land - 0.56f) * 60 * (0.6f + 0.4f * back) + 1) : 0;
      const float isle = sky_noise((float)c * 5 / SKY_W, 3, 5, seed + 3);
      near[c] = isle > 0.66f ? (s16)((isle - 0.66f) * 44 * (0.5f + 0.5f * sky_noise((float)c * 64 / SKY_W, 0, 64, seed + 4)) + 1) : 0;
    }
    break;
  case 2: // crags, and a wall with its towers before them
    for (int c = 0; c < SKY_W; c++) {
      const float ridge = sky_noise((float)c * 9 / SKY_W, 0, 9, seed + 1), teeth = sky_noise((float)c * 48 / SKY_W, 0, 48, seed + 2), fine = sky_noise((float)c * 160 / SKY_W, 0, 160, seed + 3);
      far[c] = (s16)(7 + ridge * 24 + fabsf(teeth - 0.5f) * 16 + fine * 3);
      near[c] = (s16)(3 + sky_noise((float)c * 6 / SKY_W, 5, 6, seed + 4) * 7);
    }
    for (int c = 0; c < SKY_W;) { // the wall: merlons, and a tower every so often
      const u32 h = sky_hash(seed + (u32)c);
      const int tower = h % 5 == 0, wide = tower ? 9 + (int)(h >> 8 & 3) * 2 : 40 + (int)(h >> 8 & 63), up = tower ? 9 + (int)(h >> 12 & 7) : 0;
      for (int k = 0; k < wide && c < SKY_W; k++, c++) near[c] = (s16)(near[c] + up + ((tower ? k % 4 < 2 : k % 6 < 3) ? 2 : 0));
    }
    break;
  case 3: // table rocks, stepped, and dunes before them
    for (int c = 0; c < SKY_W; c++) {
      far[c] = (s16)(1 + sky_noise((float)c * 9 / SKY_W, 0, 9, seed + 1) * 3);
      near[c] = (s16)(1 + sky_noise((float)c * 8 / SKY_W, 7, 8, seed + 3) * 6 + sky_noise((float)c * 30 / SKY_W, 7, 30, seed + 4) * 2);
    }
    for (int n = 0, c = 30; c < SKY_W - 200; n++) { // a table: steep sides, a ledge half way up one of them, a top that is nearly level
      const u32 h = sky_hash(seed + 5 + (u32)n * 613);
      const int butte = (h & 3) == 0, wide = butte ? 14 + (int)(h >> 2 & 15) : 70 + (int)(h >> 2 & 127), high = butte ? 12 + (int)(h >> 9 & 7) : 12 + (int)(h >> 9 & 15), ledge = 3 + (int)(h >> 13 & 7), ledge_at = high * (4 + (int)(h >> 16 & 3)) / 10;
      for (int k = 0; k < wide; k++) {
        const int in = k < wide - 1 - k ? k : wide - 1 - k, left = k < wide / 2;
        int up = in * 2 + 2; // two rows up with every column
        if (up > ledge_at && left == ((h >> 18 & 1) != 0)) up = in < ledge_at / 2 + ledge ? ledge_at : ledge_at + (in - ledge_at / 2 - ledge) * 3;
        if (up > high) up = high - (int)(sky_noise((float)(c + k) * 0.11f, 0, 4096, seed + 6) * 2.4f);
        if (far[(c + k) % SKY_W] < up) far[(c + k) % SKY_W] = (s16)up;
      }
      c += wide + 20 + (int)(h >> 19 & 255);
    }
    break;
  case 4: // sheds and tanks, and chimneys with a light on top
    for (int c = 0; c < SKY_W;) {
      const u32 h = sky_hash(seed + (u32)c * 31);
      const int wide = 14 + (int)(h & 31), up = 3 + (int)(h >> 5 & 7), round_top = (h >> 9 & 3) == 0;
      for (int k = 0; k < wide && c < SKY_W; k++, c++) {
        const int in = k < wide - 1 - k ? k : wide - 1 - k; // a tank has a round top
        far[c] = (s16)(up + (round_top ? (in < 4 ? in : 4) : (h >> 11 & 1) && k * 3 < wide ? 3 : 0));
      }
      c += (int)(h >> 14 & 15);
    }
    for (int c = 20; c < SKY_W - 8;) {
      const u32 h = sky_hash(seed + 99 + (u32)c * 17);
      const int wide = 3 + (int)(h & 1) * 2, up = 16 + (int)(h >> 2 & 15);
      for (int k = 0; k < wide; k++) near[c + k] = (s16)up;
      for (int k = -2; k < wide + 2; k++) // its foot
        if (near[c + k] < 5) near[c + k] = 5;
      lamp[c + wide / 2] = (s16)up;
      c += 30 + (int)(h >> 8 & 127);
    }
    break;
  default: // roofs: the town far off, and blocks before it
    for (int layer = 0; layer < 2; layer++)
      for (int c = 0; c < SKY_W;) {
        const u32 h = sky_hash(seed + (u32)layer * 4099 + (u32)c * 13);
        const float town = sky_noise((float)c * 6 / SKY_W, (float)layer * 9, 6, seed + 5); // where it is high, where low
        const int wide = (layer ? 12 : 7) + (int)(h & (layer ? 15 : 7)), up = (int)((layer ? 3 : 7) + town * town * (layer ? 13 : 30) * (0.35f + 0.65f * (float)(h >> 8 & 255) / 255));
        const int step = (h >> 16 & 3) == 0 ? 2 + (int)(h >> 18 & 3) : 0, mast = (h >> 20 & 7) == 0 && !layer;
        for (int k = 0; k < wide && c < SKY_W; k++, c++) {
          s16 *to = layer ? near : far;
          to[c] = (s16)(up + (step && k >= wide / 4 && k < wide - wide / 4 ? step : 0) + (mast && k == wide / 2 ? 5 : 0));
        }
        if (layer) c += (int)(h >> 24 & 7); // a street between two blocks
      }
    break;
  }
  for (int row = 0; row < SKY_H; row++) {
    const u32 air = mix(haze, o->top, row >= 70 ? 256 : row * 256 / 70);
    for (int c = 0; c < SKY_W; c++) {
      u32 colour = air;
      if (o->stars && row > 3) { // fewer, and fainter, towards the horizon
        const u32 h = sky_hash(seed + (u32)c * 7919 + (u32)row * 104729);
        if (h % 1000 < (u32)(o->stars * (row < 40 ? row : 40) / 2400 + (o->stars > 200)) ) colour = mix(air, 0xe8e8ff, 96 + (int)(h >> 12 & 127));
      }
      if (o->light_wide) {
        int dx = c - o->light_at;
        if (dx > SKY_W / 2) dx -= SKY_W;
        if (dx < -SKY_W / 2) dx += SKY_W;
        const int dy = row - o->light_up, far2 = dx * dx + dy * dy, wide = o->light_wide;
        if (style == 4) { // no sun: the glow of the works, low and wide
          const int f = dx * dx / 16 + dy * dy;
          if (f < wide * wide) colour = mix(colour, o->light, (wide * wide - f) * 150 / (wide * wide));
        } else if (far2 <= wide * wide) {
          const int bx = dx - wide / 2, by = dy - wide / 3; // the moon: less a disc beside it
          colour = style == 2 && bx * bx + by * by < wide * wide ? mix(colour, o->light, 22) : o->light;
        } else if (far2 <= (wide + 2) * (wide + 2)) colour = mix(colour, o->light, style == 2 ? 36 : 120);
        else if (far2 <= (wide + 7) * (wide + 7)) colour = mix(colour, o->light, style == 2 ? 14 : 52);
        else if (far2 <= (wide + 18) * (wide + 18)) colour = mix(colour, o->light, style == 2 ? 6 : 22);
      }
      if (o->clouds && row >= o->from && row < o->to) {
        const float edge = (float)(row - o->from < o->to - 1 - row ? row - o->from : o->to - 1 - row) / 8, in = edge > 1 ? 1 : edge;
        const float need = 1 - (float)o->clouds / 256 * (0.45f + 0.55f * in) * 0.9f;
#define CLOUD(r) (sky_cloud(c, (float)(r), o->round, (float)o->thick, seed + 11) > need)
        if (CLOUD(row)) {
          const u32 tone = o->cloud[!CLOUD(row + 2) ? 0 : !CLOUD(row - 2) || !CLOUD(row - 4) ? 2 : 1];
          colour = mix(tone, air, row * 3 < 70 ? o->hazed - o->hazed * row * 3 / 70 : 0);
        }
#undef CLOUD
      }
      for (int k = 0; k < 3 && o->heaps; k++) { // the lowest row of them last: it is the nearest
        if (!o->heap_high[k]) continue;
        const int round = 11 + k * 6, up = row - o->heap_at[k];
        const float there = sky_noise((float)c * (float)round / SKY_W, (float)k * 3, round, seed + 21), need = 1 - (float)o->heaps / 256;
        if (there <= need || up < 0) continue;
        const float much = (there - need) / (1 - need), body = much > 0.35f ? 1 : sqrtf(much / 0.35f); // it ends round
        const float puff = sky_noise((float)c * (float)(round * 4) / SKY_W, (float)k, round * 4, seed + 22), fine = sky_noise((float)c * (float)(round * 13) / SKY_W, (float)k, round * 13, seed + 23);
        const float high = (float)o->heap_high[k] * body * (0.2f + 0.6f * puff + 0.2f * fine), dark = high * (0.2f + 0.35f * sky_noise((float)c * (float)(round * 6) / SKY_W, (float)k + 7, round * 6, seed + 24));
        if ((float)up > high || high < 1.5f) continue;
        const u32 tone = o->cloud[(float)up > high - 2 && high > 4 ? 0 : (float)up < dark ? 2 : 1];
        colour = mix(tone, air, row < 40 ? o->hazed - o->hazed * row / 40 : 0);
      }
      const int mist = row < 4 ? (4 - row) * 44 : 0; // what stands at the horizon has its foot in the haze
      if (row < far[c]) colour = mix(mix(haze, o->far, style == 1 ? 110 : 130), haze, mist);
      if (row < near[c]) colour = mix(mix(haze, o->near, 180), haze, mist);
      if (lamp[c] && (row == lamp[c] || row == lamp[c] + 1)) colour = 0xf84848;
      if (style != 0 && style != 5) { s_sky[row][c] = sky_colour(colour); continue; }
      if (row < near[c] && row > 0 && row < near[c] - 1) { // windows, a few of them
        const u32 h = sky_hash(seed + 71 + (u32)(c / 2) * 131 + (u32)(row / 2) * 733);
        if (h % 23 == 0 && (c & 1) && (row & 1)) colour = mix(colour, night ? 0xffcb70 : 0x2c3458, 120);
      }
      s_sky[row][c] = sky_colour(colour);
    }
  }
  for (int c = 0; c < SKY_W && style == 4; c++) { // what a chimney sends up, leaning one way in the wind
    if (!lamp[c] || sky_hash(seed + 301 + (u32)c) % 3 == 0) continue;
    for (int up = 0; up < 30; up++) {
      const int row = lamp[c] + 3 + up, at = c + up * up / 14, wide = 1 + up / 4;
      for (int k = -wide; k <= wide && row < SKY_H; k++) {
        const int x = (at + k + SKY_W) % SKY_W;
        if (row < far[x] || row < near[x] || sky_noise((float)x * 0.21f, (float)row * 0.3f, 4096, seed + 302) * 30 < (float)up) continue;
        s_sky[row][x] = sky_colour(mix(s_sky[row][x], k_skies[4].cloud[abs(k) * 2 > wide ? 2 : 1], 200 - up * 5));
      }
    }
  }
  s_sky_of = style;
  s_moon = night;
}

static inline int hazy(float z) { // how much of something so far away is haze, of 256
  float f = (z - k_far * 0.35f) / (k_far * 0.65f);
  return f <= 0 ? 0 : f >= 1 ? 256 : (int)(f * f * 256);
}

typedef struct {
  float x, y, h, fx, fy, rx, ry, focal, half, back, up, lean; // lean: how far to the right of its middle the camera has its rider
  int top, bottom, width, horizon;
  u32 haze;
  const u32 *palette;
  const s16 *heights;
  bool first_city;
} View;

// Intersect the view rays with the two sloping planes. The ridge
// runs along y, three units above the eaves for each two across.
static void draw_thatch(const View *v, const House *o) {
  const float x = v->x - (o->x0 + HUT_HALF), y = v->y - (o->y0 + HUT_HALF);
  const float ahead = -x * v->fx - y * v->fy;
  if (ahead < k_near - 2 * THATCH || ahead > k_far + 2 * THATCH) return;
  for (int col = 0; col < v->width; col++) {
    const float side = (col + 0.5f - v->half) / v->focal;
    const float dx = v->fx + side * v->rx, dy = v->fy + side * v->ry;
    float enter = k_near, leave = k_far;
    for (int axis = 0; axis < 2; axis++) {
      const float origin = axis ? y : x, way = axis ? dy : dx;
      if (fabsf(way) < 1e-6f) {
        if (fabsf(origin) >= THATCH) leave = -1;
        continue;
      }
      const float a = (-THATCH - origin) / way, b = (THATCH - origin) / way;
      enter = fmaxf(enter, fminf(a, b));
      leave = fminf(leave, fmaxf(a, b));
    }
    if (enter >= leave) continue;
    for (int pitch = -1; pitch <= 1; pitch += 2) {
      if (pitch * (x + dx * enter) < 0 && pitch * (x + dx * leave) < 0) continue;
      const float slope = 1.5f * pitch;
      const float height = v->h - RIDGE + slope * x;
      // Only scan rows covered by this pitch in the current column.
      const float a = v->horizon + v->focal * (height / enter + slope * dx);
      const float b = v->horizon + v->focal * (height / leave + slope * dx);
      const int top = (int)fmaxf(v->top, floorf(fminf(a, b)));
      const int bottom = (int)fminf(v->bottom, ceilf(fmaxf(a, b)));
      for (int row = top; row < bottom; row++) {
        const float fall = (row + 0.5f - v->horizon) / v->focal - slope * dx;
        if (fabsf(fall) < 1e-6f) continue;
        const float z = height / fall;
        if (z < enter || z > leave || z >= s_depth[row][col]) continue;
        const float across = pitch * (x + dx * z), along = y + dy * z + THATCH;
        if (across < 0 || across >= THATCH || along < 0 || along >= 2 * THATCH) continue;
        const int i = THATCH - 1 - (int)across, j = (int)along * 48 / (2 * THATCH);
        u32 colour = s_rgb[s_thatch[j][i]];
        if (pitch > 0 || height < 0) colour = mix(colour, 0, SIDE_SHADE);
        s_view[row][col] = mix(colour, v->haze, hazy(z));
        s_depth[row][col] = z;
        if (g_opt.lights) s_surface[row][col] = 0;
      }
    }
  }
}

// Each ray through a beam meets its front face, the inside of the
// curved opening, or nothing. The opening is convex, so checking both
// ends suffices to tell whether the road beyond it is visible.
static inline bool in_arch(float side, float h) {
  // The posts must sit outside the whole rideable width, even on a
  // line tight against one wall. Spring the curve above the rider.
  const float across = side * (2.0f * ARCH_RISE / ARCH_W);
  const float up = fmaxf(0, h - ARCH_SPRING);
  return across * across + up * up < ARCH_RISE * ARCH_RISE;
}

static void draw_arch(const View *v, const Arch *arch) {
  const float eye = v->h - high(arch->x, arch->y);
  const float ox = v->x - arch->x, oy = v->y - arch->y;
  const float t = arch->along_x ? ox : oy, s = arch->along_x ? oy : ox;
  const float extent = ARCH_W / 2 + SEWER_MARGIN;
  for (int i = 0; i < v->width; i++) {
    const float dir = (i + 0.5f - v->half) / v->focal;
    const float dx = v->fx + v->rx * dir, dy = v->fy + v->ry * dir;
    float dt = arch->along_x ? dx : dy, ds = arch->along_x ? dy : dx;
    if (fabsf(dt) < 1e-6f) dt = 1e-6f;
    if (fabsf(ds) < 1e-6f) ds = 1e-6f;
    const float a = -t / dt, b = (ARCH_DEPTH - t) / dt;
    const float c = (-extent - s) / ds, d = (extent - s) / ds;
    const float front = fmaxf(fminf(a, b), fminf(c, d));
    const float near = fmaxf(k_near, front), far = fminf(k_far, fminf(fmaxf(a, b), fmaxf(c, d)));
    if (near >= far) continue;
    const float left = s + ds * near, right = s + ds * far;
    for (int y = v->top; y < v->bottom; y++) {
      const float rise = (v->horizon - y - 0.5f) / v->focal;
      const float h = eye + rise * near;
      if (h < 0) break;
      if (h >= ARCH_H || near >= s_depth[y][i]) continue;
      float z = near;
      int colour, shade = 0;
      if (!in_arch(left, h)) {
        if (front < k_near) continue;
        const int col = (int)(fabsf(left) * (ARCH_W / 2) / extent);
        colour = s_arch_face[col < ARCH_W / 2 ? col : ARCH_W / 2 - 1][(int)h];
      } else {
        if (in_arch(right, eye + rise * far)) continue;
        // Locate the exit from the opening to within one stone texel.
        float out = far;
        while (out - z > 0.5f) {
          const float mid = (out + z) * 0.5f;
          if (in_arch(s + ds * mid, eye + rise * mid)) z = mid;
          else out = mid;
        }
        if (z >= s_depth[y][i] || eye + rise * z < 0) continue;
        const int along = (int)(t + dt * z);
        colour = s_arch_face[32 + (along & 31)][64];
        shade = 58 + 3 * (16 - abs(along - 16));
      }
      s_view[y][i] = mix(mix(s_rgb[colour], 0, shade), v->haze, hazy(z));
      s_depth[y][i] = z;
      if (g_opt.lights) s_surface[y][i] = 0;
    }
  }
}

// The roof meets the tops of the arches. Keep its courses fixed to
// the track, so the mortar lines turn and recede with the brickwork.
static u32 ceiling_brick(const View *v, int x, int y, float z, float step, int haze) {
  const bool joint = !(y & 15) || !((x + (y & 16)) & 31);
  // Fade the joints once a course of bricks is less than a row tall.
  const int strength = joint ? (int)fminf(224, 24000 / (z * step)) : 0;
  const u32 c = mix(v->palette[50], v->palette[49], strength);
  return mix(mix(c, 0, 84), v->haze, haze);
}

static void sewer_ceiling(const View *v, int row) {
  const float z = (ARCH_H - v->h) * v->focal / (v->horizon - row - 0.5f);
  const float step = z / v->focal;
  const int haze = hazy(z);
  for (int i = 0; i < v->width; i++) {
    const float side = (i + 0.5f - v->half) * step;
    const int x = (int)(v->x + z * v->fx + side * v->rx), y = (int)(v->y + z * v->fy + side * v->ry);
    s_view[row][i] = ceiling_brick(v, x, y, z, step, haze);
    s_depth[row][i] = z;
    if (g_opt.lights) s_surface[row][i] = 0;
  }
}

// Clip the ray to one end of the pipe, including a mitred end.
static inline void pipe_end(float room, float rate, float *in, float *out) {
  if (rate > 0) *out = fminf(*out, room / rate);
  else if (rate < 0) *in = fmaxf(*in, room / rate);
  else if (room < 0) *out = 0;
}

// The cap and broad face carry the original plate and bolt patterns.
// The end visible down the straight is in shadow beneath the lip.
static int pipe_bracket(const Pipe *p, float along, float across, float h, float cap, bool end) {
  const u8 *bay = s_pixels_up + s_wall.at;
  if (h > cap) {
    if (fabsf(along) > 3 || fabsf(across) > 8) return 38;
    const int u = 14 + (int)(across + 8);
    const int colour = bay[u * s_wall.h + 36 + (int)along];
    return p->post == 20 && colour == 38 ? 38 : 39;
  }
  if (end) {
    const float edge = fabsf(across);
    if (h >= cap - 2) return 37;
    if (h < 4) return 33;
    if (h < 6 || (h >= cap - 5 && h < cap - 4)) return 36;
    if (h >= 7 && h < 10 && edge > 4 && edge < 7) return h > 8 ? 37 : 33;
    return edge > 7 || (h >= 13 && h < 15) ? 35 : 34;
  }
  const float s = fmaxf(-4, fminf(3.99f, along));
  const int u = p->post == 20 ? 23 + (int)floorf(2 * s) : 52 + (int)floorf(s);
  const int colour = bay[u * s_wall.h + (int)fmaxf(0, h)];
  return colour < 33 || colour > 39 ? 36 : colour;
}

// Look along each length of pipe. In these coordinates the viewing
// ray crosses a circle, or the rectangular socket that holds it.
static void draw_base_pipes(const View *v) {
  const float radius = 7, centre = 23;
  for (int n = 0; n < s_pipes; n++) {
    const Pipe *p = &s_pipe[n];
    const float x = p->x - v->x, y = p->y - v->y;
    const float z0 = x * v->fx + y * v->fy, side = x * v->rx + y * v->ry;
    const float extent = p->post ? 9 : radius, pad = p->half + extent + 2;
    if (z0 + pad < k_near || z0 - pad > k_far || fabsf(side) > pad + (z0 + pad) * v->half / v->focal) continue;
    const float foot = side - v->lean * z0 / v->back;
    // Jupiter has a continuous pipe even at the hairpins. The lens
    // moves inward there so the rail can stay intact beside the bike.
    if (!s_jupiter && z0 < v->back - k_before && fabsf(foot) < k_window && foot * v->lean <= 0) continue;
    const float along = -x * p->dx - y * p->dy, across = x * p->dy - y * p->dx;
    const float forward = v->fx * p->dx + v->fy * p->dy, right = v->rx * p->dx + v->ry * p->dy;
    const float level = v->h - p->h - p->slope * along;
    const float cap = p->post == 20 ? 35 : 32;
    const float unit = 1 / sqrtf(1 + p->slope * p->slope);
    const float near = fmaxf(k_near, z0 - pad);
    const float left = (side - pad) / (side < pad ? near : z0 + pad);
    const float end = (side + pad) / (side > -pad ? near : z0 + pad);
    const int first = (int)fmaxf(0, v->half + left * v->focal);
    const int last = (int)fminf(v->width, ceilf(v->half + end * v->focal));
    for (int col = first; col < last; col++) {
      const float angle = (col + 0.5f - v->half) / v->focal;
      const float ds = forward + right * angle;
      const float dt = forward * angle - right;
      float in = k_near, out = k_far;
      pipe_end(extent + across, -dt, &in, &out);
      pipe_end(extent - across, dt, &in, &out);
      const float face = in;
      pipe_end(p->half + along - p->start * across, -ds + p->start * dt, &in, &out);
      pipe_end(p->half - along - p->end * across, ds + p->end * dt, &in, &out);
      if (in >= out) continue;
      const float upper = level - (p->post ? cap : centre + radius / unit);
      const float lower = level - (p->post ? -2 : centre - radius / unit);
      const float grade = p->slope * ds;
      const int top = (int)fmaxf(v->top, v->horizon + (upper / (upper < 0 ? in : out) - grade) * v->focal);
      const int bottom = (int)fminf(v->bottom, ceilf(v->horizon + (lower / (lower > 0 ? in : out) - grade) * v->focal));
      for (int row = top; row < bottom; row++) {
        if (in >= s_depth[row][col]) continue;
        const float fall = (row + 0.5f - v->horizon) / v->focal + grade;
        float z = in;
        int colour;
        if (p->post) {
          const float h = level - z * fall;
          if (h < -2) continue;
          if (h > cap) {
            if (fall <= 0) continue;
            z = upper / fall;
            if (z > out) continue;
          }
          colour = pipe_bracket(p, along + ds * z, across + dt * z, h, cap, in > face);
        } else {
          // Remove the grade before intersecting the circular section.
          // The surface normal places the highlight around the tube.
          const float t = (level - centre) * unit, dh = fall * unit;
          const float len = dt * dt + dh * dh, cross = across * dh + t * dt;
          const float det = radius * radius * len - cross * cross;
          if (det < 0) continue;
          const float mid = t * dh - across * dt, chord = sqrtf(det);
          if (mid + chord < in * len || mid - chord > out * len) continue;
          if (mid - chord < in * len || len == 0) {
            const float u = across + dt * in, w = t - dh * in;
            if (u * u + w * w > radius * radius) continue;
            colour = u * u + w * w > 30 ? 45 : 44;
          } else {
            z = (mid - chord) / len;
            const float up = (t - dh * z) / radius;
            colour = up < -0.82f ? 33 : up < -0.52f ? 44 : up < -0.1f ? 45 :
                     up < 0.52f ? 46 : up < 0.68f ? 47 : up < 0.78f ? 39 : up < 0.96f ? 46 : 45;
          }
        }
        if (z >= s_depth[row][col]) continue;
        s_view[row][col] = mix(s_rgb[colour], v->haze, hazy(z));
        s_depth[row][col] = z;
        if (g_opt.lights) s_surface[row][col] = 0;
      }
    }
  }
}

// The striped pickets and timber stakes are round. Project both ends,
// then intersect just the rays in that rectangle with the shaft and
// its flat cap. All the posts stand at ground level.
static void draw_pickets(const View *v) {
  const bool timber = s_island || s_big_rock || s_whirl;
  const float radius = timber ? TIMBER_W * 0.5f : 1.6f;
  // When the shaft is only a pixel wide, sample the stripe as a whole
  // so its outline and highlight don't flash as the camera moves.
  const u32 distant[2] = {mix(s_rgb[72], s_rgb[79], 154), mix(s_rgb[69], s_rgb[71], 154)};
  for (int n = 0; n < s_pickets; n++) {
    const Picket *p = &s_picket[n];
    const float x = p->x - v->x, y = p->y - v->y;
    const float z0 = x * v->fx + y * v->fy, s0 = x * v->rx + y * v->ry;
    const float dz = p->dx * v->fx + p->dy * v->fy, ds = p->dx * v->rx + p->dy * v->ry;
    const float z1 = z0 + dz * p->height, s1 = s0 + ds * p->height;
    if (fmaxf(z0, z1) + radius < k_gone || fminf(z0, z1) - radius > k_far) continue;
    if (z0 < v->back - k_before && fabsf(s0 - v->lean * z0 / v->back) < k_window) continue;
    const float a = s0 / z0, b = s1 / z1;
    const float pad = radius * (1 + fmaxf(fabsf(a), fabsf(b))) / (fminf(z0, z1) - radius);
    const int left = (int)fmaxf(0, v->half + (fminf(a, b) - pad) * v->focal);
    const int right = (int)fminf(v->width, ceilf(v->half + (fmaxf(a, b) + pad) * v->focal));
    if (left >= right) continue;
    const float drop = v->h - p->height;
    const int top = (int)fmaxf(v->top, v->horizon + drop * v->focal / (z1 + radius));
    const int bottom = (int)fminf(v->bottom, ceilf(v->horizon + v->h * v->focal / (z0 - radius)));
    const int blend = (int)(256 * fminf(1, fmaxf(0, z0 / v->focal - 1.2f)));
    // Subtract the lean at the ray's height. In these coordinates the
    // circle is fixed, and the ray moves by (u,w) per unit of depth.
    const float cz = z0 + dz * v->h, cs = s0 + ds * v->h;
    for (int row = top; row < bottom; row++) {
      const float fall = (row + 0.5f - v->horizon) / v->focal;
      const float cap = drop / fall, u = 1 + dz * fall;
      for (int col = left; col < right; col++) {
        const float w = (col + 0.5f - v->half) / v->focal + ds * fall;
        const float len = u * u + w * w, cross = u * cs - w * cz;
        const float det = radius * radius * len - cross * cross;
        if (det < 0) continue;
        const float mid = u * cz + w * cs, chord = sqrtf(det);
        if (mid + chord < cap * len) continue;
        const float enter = (mid - chord) / len, z = fmaxf(enter, cap);
        const float height = v->h - z * fall;
        if (height < 0 || z < k_gone || z > k_far || z >= s_depth[row][col]) continue;
        const bool lid = cap > enter;
        const int h = lid ? p->height - 1 : (int)height;
        if (timber) {
          const float side = cross / (radius * sqrtf(len));
          int col_in_post = (int)((1 + side) * (TIMBER_W * 0.5f));
          if (col_in_post < 0) col_in_post = 0;
          if (col_in_post >= TIMBER_W) col_in_post = TIMBER_W - 1;
          const int ink = lid ? (fabsf(side) < 0.72f ? 103 : 100) :
                          s_timber[h < TIMBER_H ? h : TIMBER_H - 1][col_in_post];
          s_view[row][col] = mix(s_rgb[ink], v->haze, hazy(z));
          s_depth[row][col] = z;
          if (g_opt.lights) s_surface[row][col] = 0;
          continue;
        }
        const bool green = ((h + 8 - p->band) & 8) != 0;
        // Use the two inks of each stripe and its original dark edge.
        const bool rim = det < 0.64f * radius * radius * len;
        const int ink = rim ? (green ? 69 : 72) : cross >= 0 ? (green ? 71 : 78) : (green ? 70 : 79);
        u32 colour = s_rgb[ink];
        if (lid && !rim) colour = green ? mix(s_rgb[71], 0xffffff, 96) : s_rgb[76];
        else if (!rim && cross < -0.45f) colour = mix(colour, 0, 36);
        if (blend) colour = mix(colour, distant[green], blend);
        s_view[row][col] = mix(colour, v->haze, hazy(z));
        s_depth[row][col] = z;
        if (g_opt.lights) s_surface[row][col] = 0;
      }
    }
  }
}

// A beam and its posts have a top and two ends. Intersect each viewing ray
// with their footprints in coordinates along the rail and towards the road.
// The near edge gives the vertical face, the interval behind it the top.
static void rail_box(const View *v, int col, float along, float across, float ds, float dt,
                     float start, float end, float left, float right, bool post, int base) {
  const float a = (start - along) / ds, b = (end - along) / ds;
  const float c = (left - across) / dt, d = (right - across) / dt;
  const float side = fminf(a, b), face = fminf(c, d);
  const float in = fmaxf(side, face), out = fminf(fmaxf(a, b), fmaxf(c, d));
  if (out <= in || out < k_near || in > k_far) return;
  const int high = post ? POST_H : BEAM_TOP, low = post ? 0 : BEAM_TOP - BEAM_H;
  const float eye = v->h - base - (base ? BRIDGE_KERB : 0);
  const float drop = (eye - high) * v->focal, foot = (eye - low) * v->focal;
  if (drop > out * (v->bottom - v->horizon)) return;
  const float near = fmaxf(in, k_near), edge = v->horizon + drop / near;
  const int top = (int)fmaxf(v->top, ceilf(v->horizon + drop / (drop < 0 ? near : out) - 0.5f));
  const int bottom = (int)fminf(v->bottom, ceilf(v->horizon + foot / (foot < 0 ? out : near) - 0.5f));
  const bool end_on = side > face;
  const float offset = end_on ? across + dt * in - left : along + ds * in - start;
  const int u = (int)fmaxf(0, offset);
  for (int y = top; y < bottom; y++) {
    const bool cap = y + 0.5f < edge;
    const bool underside = foot < 0 && y + 0.5f > v->horizon + foot / near;
    const float z = cap ? drop / (y + 0.5f - v->horizon) : underside ? foot / (y + 0.5f - v->horizon) : in;
    if (z < k_near || z > k_far || z >= s_depth[y][col]) continue;
    int colour;
    if (underside) colour = 35;
    else if (cap) colour = post ? s_post[1][1] : base ? 46 : s_beam[1][0][0];
    else {
      int row = (int)((y + 0.5f - edge) * in / v->focal);
      if (post) colour = s_post[row < POST_H ? row : POST_H - 1][u < 4 ? u : 3];
      else if (end_on) colour = s_post[4][3];
      else if (base) colour = s_amber[row < BEAM_H ? row : BEAM_H - 1][u % BAY];
      else colour = s_beam[dt < 0][row < BEAM_H ? row : BEAM_H - 1][u % BAY];
    }
    if (!colour) continue;
    s_view[y][col] = mix(s_rgb[colour], v->haze, hazy(z));
    s_depth[y][col] = z;
    if (g_opt.lights) s_surface[y][col] = 0;
  }
}

// The launch ramp is open below, alongside the lower road. Intersect
// the upward rays with the inclined underside, which rises one unit
// for every two east. Stop at the lip so the gap stays open.
static void sunset_ramp_ceiling(const View *v) {
  const float height = SOFFIT + 0.5f * (v->x - 1248) - v->h;
  if (height <= 0 || v->h >= SOFFIT + 48) return;
  for (int col = 0; col < v->width; col++) {
    const float side = (col + 0.5f - v->half) / v->focal;
    const float dx = v->fx + v->rx * side, dy = v->fy + v->ry * side;
    for (int row = v->top; row + 0.5f < v->horizon; row++) {
      const float rise = (v->horizon - row - 0.5f) / v->focal - 0.5f * dx;
      if (rise * k_far <= height) break;
      const float z = height / rise;
      if (z < k_near || z >= s_depth[row][col]) continue;
      const int x = (int)(v->x + z * dx), y = (int)(v->y + z * dy);
      if (x < 1248 || x >= 1344 || y < 1088 || y >= 1200) continue;
      const int c = s_fascia[y & (PANEL_W - 1)][(x & 15) + 8];
      s_view[row][col] = mix(mix(s_rgb[c], 0, 88), v->haze, hazy(z));
      s_depth[row][col] = z;
      if (g_opt.lights) s_surface[row][col] = 0;
    }
  }
}

// From below, the underside is a horizontal plane above the horizon.
// Write its true depth so the nearer girder, posts and riders win.
static void bridge_ceiling(const View *v) {
  if (v->h >= SOFFIT) return;
  for (int row = v->top; row + 0.5f < v->horizon; row++) {
    const float z = (SOFFIT - v->h) * v->focal / (v->horizon - row - 0.5f);
    if (z >= k_far) break;
    if (z < k_near) continue;
    const float x = v->x + z * v->fx, y = v->y + z * v->fy;
    for (int col = 0; col < v->width; col++) {
      if (z >= s_depth[row][col]) continue;
      const float offset = (col + 0.5f - v->half) * z / v->focal;
      const int px = (int)(x + v->rx * offset), py = (int)(y + v->ry * offset);
      if (s_sunset) {
        if (!sunset_deck(px, py) || sunset_rise(px) != 2 * BRIDGE_HEIGHT) continue;
      } else if (!bridge_span(px, py)) continue;
      const int c = s_fascia[py & (PANEL_W - 1)][(px & 15) + 8];
      s_view[row][col] = mix(mix(s_rgb[c], 0, 88), v->haze, hazy(z));
      s_depth[row][col] = z;
      if (g_opt.lights) s_surface[row][col] = 0;
    }
  }
}

static void draw_guardrails(const View *v) {
  for (int i = 0; i < s_guards; i++) {
    const Guardrail *r = &s_guard[i];
    const float x = v->x - r->x, y = v->y - r->y;
    const float along = x * r->dx + y * r->dy, across = (y * r->dx - x * r->dy) * r->road + rail_offset(r->base);
    const float forward = v->fx * r->dx + v->fy * r->dy, right = v->rx * r->dx + v->ry * r->dy;
    const float z = -x * v->fx - y * v->fy, last = z + r->length * forward;
    if (fmaxf(z, last) + BAY < k_near || fminf(z, last) - BAY > k_far) continue;
    if (r->end <= r->start) continue;
    const float spacing = (r->end - r->start) / r->bays;
    for (int col = 0; col < v->width; col++) {
      const float angle = (col + 0.5f - v->half) / v->focal;
      float ds = forward + right * angle, dt = (forward * angle - right) * r->road;
      if (fabsf(ds) < 1e-6f) ds = 1e-6f;
      if (fabsf(dt) < 1e-6f) dt = 1e-6f;
      // Discard rays that miss even the widest part of the assembly.
      const float a = (-8 - across) / dt, b = (4 - across) / dt;
      const float from = fmaxf(k_near, fminf(a, b)), to = fminf(k_far, fmaxf(a, b));
      if (from > to) continue;
      const float s = along + ds * from, t = along + ds * to;
      const float lo = fminf(s, t) - 2, hi = fmaxf(s, t) + 2;
      if (lo > r->end || hi < r->start) continue;
      // Contact shade under the beam and at the base of each post. Only
      // shade the street, never another rail or a raised part of the track.
      const float drop = (v->h - r->base) * v->focal;
      const int y0 = (int)fmaxf(v->horizon + 1, ceilf(v->horizon + drop / to - 0.5f));
      const int y1 = (int)fminf(v->bottom, v->horizon + drop / from + 0.5f);
      for (int y = y0; y < y1; y++) {
        const float depth = drop / (y + 0.5f - v->horizon);
        if (fabsf(depth + FLOOR_BACK - s_depth[y][col]) > 2) continue;
        const float pos = along + ds * depth, off = across + dt * depth;
        if (pos < r->start - 2 || pos > r->end + 2) continue;
        const float gap = pos - r->start - spacing * roundf((pos - r->start) / spacing);
        const float shade = fmaxf(32 - 6 * fabsf(off + 1), 88 - 4 * (gap * gap + (off + 3) * (off + 3)));
        if (shade > 0) s_view[y][col] = mix(s_view[y][col], 0, (int)shade);
      }
      rail_box(v, col, along, across, ds, dt, r->start - 0.5f, r->end + 0.5f, -2, 1, false, r->base);
      for (int k = 0; k <= r->bays; k++) {
        const float at = r->start + spacing * k;
        if (at >= lo && at <= hi) rail_box(v, col, along, across, ds, dt, at - 2, at + 2, -5, -1, true, r->base);
      }
    }
  }
}

// Something flat that stands on the track and faces the camera: a drawing of w by h pixels,
// each a place in the palette and 0 nothing, whose pixel ax, ay is at a point of the track.
// reach: it is in front of what is no more than so much nearer, a wall that it stands at:
// the drawing is as wide as the thing is long, and would stand half in the wall.
static void billboard(const View *v, const u8 *pixels, int stride, int w, int h, int ax, int ay, float wx, float wy, float wz, float reach, bool dull) {
  float dx = wx - v->x, dy = wy - v->y, z = dx * v->fx + dy * v->fy;
  if (z < k_close || z > k_far) return; // not one right at the lens: it would fill the picture
  float scale = v->focal / z, bx = v->half + (dx * v->rx + dy * v->ry) * scale, by = v->horizon + (v->h - wz) * scale;
  int x0 = (int)floorf(bx - ax * scale), x1 = (int)ceilf(bx + (w - ax) * scale), y0 = (int)floorf(by - ay * scale), y1 = (int)ceilf(by + (h - ay) * scale);
  if (x0 < 0) x0 = 0;
  if (y0 < v->top) y0 = v->top;
  if (x1 > v->width) x1 = v->width;
  if (y1 > v->bottom) y1 = v->bottom;
  const int part = hazy(z);
  for (int y = y0; y < y1; y++) {
    int sy = (int)floorf((y + 0.5f - by) / scale) + ay;
    if (sy < 0 || sy >= h) continue;
    // The rider's anchor is between the wheels. Below it the drawing comes
    // towards the eye on the road, or the road cuts off the rear tyre. Stop
    // at a bike length so the wheel cannot reach through a nearer obstacle.
    float front = z - reach;
    if (reach > 0 && y + 0.5f > by && v->h > wz) {
      const float contact = (v->h - wz) * v->focal / (y + 0.5f - v->horizon);
      if (contact < front) front = fmaxf(contact, z - 2 * SHADOW_LONG);
    }
    for (int x = x0; x < x1; x++) {
      int sx = (int)floorf((x + 0.5f - bx) / scale) + ax;
      if (sx < 0 || sx >= w || !pixels[sy * stride + sx] || front >= s_depth[y][x]) continue;
      s_view[y][x] = mix(s_rgb[pixels[sy * stride + sx]], v->haze, part);
      if (g_opt.lights) s_surface[y][x] = LIGHT_OBJ << 8 | pixels[sy * stride + sx] | (dull ? LIGHT_DULL : 0);
      if (z < s_depth[y][x]) s_depth[y][x] = z;
    }
  }
}

static Rider between(int k) { // where a rider is in this picture
  Rider r = s_now[k];
  const Rider *was = &s_before[k];
  float dx = r.x - was->x, dy = r.y - was->y;
  if (was->there && dx * dx + dy * dy < JUMP * JUMP) r.x -= dx * s_back, r.y -= dy * s_back, r.z -= (r.z - was->z) * s_back;
  // On Saturn and Mars the bike can run right along the edge
  // of the elevated deck. Keep the tyres and shadow
  // inside the sockets, without moving the bike across an open pit.
  if (r.on && ((s_saturn && r.z >= 128 && r.z <= 160) || (s_mars && r.z == 160))) {
    const int cx = (int)r.x / PATCH, cy = (int)r.y / PATCH;
    if (is_ground(cx, cy)) {
      if (nothing(cx - 1, cy)) r.x = fmaxf(r.x, cx * PATCH + BIKE_HALF);
      if (nothing(cx + 1, cy)) r.x = fminf(r.x, (cx + 1) * PATCH - BIKE_HALF);
      if (nothing(cx, cy - 1)) r.y = fmaxf(r.y, cy * PATCH + BIKE_HALF);
      if (nothing(cx, cy + 1)) r.y = fminf(r.y, (cy + 1) * PATCH - BIKE_HALF);
    }
  }
  return r;
}

// The sprites that are neither a rider nor the panel: one after the other, those that touch
// together. They stand where the lowest of them touches the ground in the game's picture.
static const u8 k_obj_size[8][2][2] = {{{8, 8}, {16, 16}}, {{8, 8}, {32, 32}}, {{8, 8}, {64, 64}}, {{16, 16}, {32, 32}},
                                       {{16, 16}, {64, 64}}, {{32, 32}, {64, 64}}, {{16, 32}, {32, 64}}, {{16, 32}, {32, 32}}};
typedef struct { s16 x, y, w, h; u16 tile; u8 attr, group; } Thing;

static void sprite(u8 *can, int stride, int w, int h, int first, int attr) { // as places in the palette
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      int sx = attr & 0x40 ? w - 1 - x : x, sy = attr & 0x80 ? h - 1 - y : y, bit = 7 - (sx & 7);
      int tile = ((first + (sy >> 3 << 4)) & 0xf0) | ((first + (sx >> 3)) & 0xf);
      u32 at = ((u32)(g.obsel & 7) << 13) + (tile << 4) + (sy & 7);
      if (first & 0x100) at += ((g.obsel >> 3 & 3) + 1) << 12;
      u16 p = g.vram[at & 0x7fff], q = g.vram[(at + 8) & 0x7fff];
      int c = (p >> bit & 1) | (p >> (8 + bit) & 1) << 1 | (q >> bit & 1) << 2 | (q >> (8 + bit) & 1) << 3;
      can[y * stride + x] = c ? (u8)(128 + (attr >> 1 & 7) * 16 + c) : 0;
    }
}

// The hand that shows before the start who is who: over the rider it points at, whether or
// not the game's picture has got to it by then. It goes up and down as the game moves it.
enum { HAND_KIND = 0x30, HAND_1 = 0x5278, HAND_2 = 0x527c, HAND_TILE = 0xc0, SIGN_1 = 0xc4, SIGN_2 = 0xe4, HAND_ATTR = 0x0c,
       OBJECT_AT = 0xac0, OBJECTS_TO = 0x1790, HAND_RISE = 31, HAND_W = 32, HAND_H = 48, PANEL_ROWS = 22 };
static u32 hand(int i) { // the i-th of them, or 0
  for (u32 o = OBJECT_AT; o < OBJECTS_TO; o += RECORD)
    if (ram16(o + 0x22) == HAND_KIND && (ram16(o) == HAND_1 || ram16(o) == HAND_2) && !i--) return o;
  return 0;
}
static void hands(const View *v, const Rider *rider, const int *tall) {
  static PER_VIEW u8 can[HAND_H * HAND_W];
  u32 o;
  for (int i = 0; (o = hand(i)) != 0; i++) {
    const int k = (int)(ram16(o + 0x16) - BODY) / RECORD, second = ram16(o) == HAND_2;
    if (k < 0 || k >= RIDERS || !rider[k].on || !tall[k] || !ram16(o + 0xa)) continue; // the last: not placed yet
    memset(can, 0, sizeof can);
    sprite(can + 16 * HAND_W, HAND_W, 32, 32, HAND_TILE, HAND_ATTR | (second ? 0x40 : 0));
    sprite(can + (second ? 4 : 12), HAND_W, 16, 16, second ? SIGN_2 : SIGN_1, HAND_ATTR);
    const float bob = (float)(s16)(ram16(o + HEIGHT) - ram16(ram16(o + 0x16) + HEIGHT)) - HAND_RISE;
    float wz = rider[k].z + (float)tall[k] + bob;
    const float z = (rider[k].x - v->x) * v->fx + (rider[k].y - v->y) * v->fy;
    const float most = v->h - HAND_H - (v->top + PANEL_ROWS - v->horizon) * z / v->focal; // below the panel, in the low view of one of two
    if (wz > most + bob) wz = most + bob;
    billboard(v, can, HAND_W, HAND_W, HAND_H, HAND_W / 2, HAND_H, rider[k].x, rider[k].y, wz, k_reach, false);
  }
}

// The turn signal is a panel sprite, separate from the hands naming the
// riders. Its tile is also used for REVERSE. Only the glove uses shades
// 1 to 7, and its fingertip is at the upper or lower left before flipping.
static void turn_signal(const View *v, int p, u32 picture[][MAX_W]) {
  const u8 *o = g.oam + 8 * p;
  if (o[2] != HAND_TILE + 4 * p || (o[3] & 0x3f) != 0x3c || o[1] < v->top || o[1] + 32 > v->bottom) return;
  u8 icon[32][32];
  sprite(icon[0], 32, 32, 32, o[2], HAND_ATTR);
  bool upper = false, glove = false;
  for (int y = 0; y < 32; y++)
    for (int x = 0; x < 32; x++) {
      const int ink = icon[y][x] & 15;
      if (ink >= 8) return;
      if (ink && x < 6) glove = true, upper |= y < 10;
    }
  if (!glove) return;
  // Undo the isometric view. Up-right points along +x, down-right along
  // +y. Project that exit into this player's actual camera, including a
  // skid or an interpolated view between frames.
  const bool right = (o[3] & 0x40) != 0;
  const int dx = upper ? (right ? 1 : 0) : (right ? 0 : -1);
  const int dy = upper ? (right ? 0 : -1) : (right ? 1 : 0);
  const float side = dx * v->rx + dy * v->ry, ahead = dx * v->fx + dy * v->fy;
  const float turn = atan2f(-ahead * 0.65f, -fabsf(side)) - (upper ? -2.67f : 2.79f);
  const float cs = cosf(turn), sn = sinf(turn);
  const int cx = o[0] + g_opt.extra + 16, cy = o[1] + 16;
  for (int y = -22; y < 22; y++)
    for (int x = -22; x < 22; x++) {
      const int i = cx + x, j = cy + y;
      if (i < 0 || i >= v->width || j < v->top || j >= v->bottom) continue;
      const u16 tag = g_light_tag[j][i];
      if (x >= -16 && x < 16 && y >= -16 && y < 16 && (tag & 0x7f8) == (LIGHT_PANEL << 8 | 224))
        g_light_tag[j][i] = LIGHT_NONE;
      const float u = (x + 0.5f) * (side > 0 ? -1 : 1), w = y + 0.5f;
      const int sx = (int)floorf(16 + cs * u + sn * w), sy = (int)floorf(16 - sn * u + cs * w);
      if ((unsigned)sx < 32 && (unsigned)sy < 32 && icon[sy][sx]) picture[j][i] = s_rgb[icon[sy][sx]];
    }
}

// The original bat has a wing pose but no world position. Give it
// a circuit over each of the two wide rooms, using the race clock so
// both players see the same flight and the arches can hide it.
static void sewer_bats(const View *v) {
  const u8 *o = g.oam + DRIFTER * 4;
  const int tile = o[2] | (o[3] & 1) << 8;
  if (!drifter(DRIFTER, tile)) return;
  const float phase = (ram16(0x88) & 255) * (TURN / 256);
  for (int room = 0; room < 2; room++) {
    const float a = phase + room * TURN / 3;
    const float x = s_sewer->bat_x[room] + 72 * cosf(a);
    const float span = s_spike_walls || s_black || s_king ? 64 : 92;
    const float y = s_sewer->bat_y[room] + span * sinf(a);
    if ((s_sewer_rise || s_spike_walls) && (x - v->x) * v->fx + (y - v->y) * v->fy < v->back) continue;
    const bool right = -72 * sinf(a) * v->rx + span * cosf(a) * v->ry > 0;
    u8 bat[16][16];
    sprite(bat[0], 16, 16, 16, tile, (o[3] & ~0x40) | (right ? 0x40 : 0));
    const float floor = s_king ? DRAIN_RISE : s_black && room ? FALL_H : 0;
    billboard(v, bat[0], 16, 16, 16, 8, 8, x, y, floor + 72 + 9 * sinf(2 * a), 0, false);
  }
}

// The recovery claw shares the start hand's tiles. Its cable and
// attached rider can be on opposite sides of the deck edge, so the
// foot of their combined sprite gives the wrong height for both.
enum { CRANE_KIND = 0x16, CRANE_POSE = 0x5194, CABLE = 0x12a, CUFF = 0xca };
static bool recovery_cranes(const View *v, const Rider *rider) {
  bool active = false;
  for (int o = OBJECT_AT; o < OBJECTS_TO; o += RECORD) {
    if (ram16(o + 0x22) != CRANE_KIND || ram16(o) != CRANE_POSE) continue;
    const int body = ram16(o + 0x16), k = (body - BODY) / RECORD;
    if (k < 0 || k >= RIDERS || body != BODY + k * RECORD || !rider[k].there) continue;
    active = true;
    const float h = rider[k].z + (s16)(ram16(o + HEIGHT) - ram16(body + HEIGHT));
    u8 claw[32 * 32], link[16 * 16];
    sprite(link, 16, 16, 16, CABLE, HAND_ATTR);
    for (int i = 0; i < 12; i++)
      billboard(v, link, 16, 16, 16, 8, 16, rider[k].x, rider[k].y, h + 15 + i * 16, k_reach, false);
    sprite(claw, 32, 32, 32, HAND_TILE, HAND_ATTR);
    billboard(v, claw, 32, 32, 32, 16, 16, rider[k].x, rider[k].y, h, k_reach, false);
    sprite(link, 16, 16, 16, CUFF, HAND_ATTR);
    billboard(v, link, 16, 16, 16, 8, 8, rider[k].x, rider[k].y, h + 16, k_reach, false);
  }
  return active;
}

static void things(const View *v, bool crane) {
  static PER_VIEW Thing th[128];
  const bool pointing = hand(0) != 0;
  int n = 0;
  for (int i = 0; i < 128; i++) {
    const u8 *o = g.oam + i * 4;
    u8 hi = g.oam[512 + (i >> 2)] >> (i & 3) * 2;
    const u8 *size = k_obj_size[g.obsel >> 5][hi >> 1 & 1];
    int x = o[0] | (hi & 1) << 8, y = o[1], tile = o[2] | (o[3] & 1) << 8;
    if (x >= 256 + g_opt.extra) x -= 512;
    if (y >= 240) y -= 256;
    if (x <= -g_opt.extra - size[0] || x >= 256 + g_opt.extra || y + size[1] <= v->top || y >= v->bottom) continue;
    int foot_row = y + size[1] - 1 < v->top ? v->top : y + size[1] - 1 >= v->bottom ? v->bottom - 1 : y + size[1] - 1;
    if ((y + size[1] / 2 < v->top) || (y + size[1] / 2 >= v->bottom) || !s_known[foot_row]) continue; // the other player's
    if ((o[3] >> 4 & 3) == PANEL || tile < OWN_TILES) continue;
    if (tile == SHADOW_TILE && (o[3] >> 1 & 7) == SHADOW_PALETTE) continue;
    if (pointing && (tile == HAND_TILE || tile == SIGN_1 || tile == SIGN_2)) continue;
    if (crane && (tile == HAND_TILE || tile == CABLE || tile == CUFF)) continue;
    if (drifter(i, tile)) continue;
    th[n] = (Thing){(s16)x, (s16)y, size[0], size[1], (u16)tile, o[3], (u8)n};
    n++;
  }
  for (bool again = true; again;) { // those that touch are one thing
    again = false;
    for (int a = 0; a < n; a++)
      for (int b = a + 1; b < n; b++)
        if (th[a].group != th[b].group && th[a].x <= th[b].x + th[b].w && th[b].x <= th[a].x + th[a].w && th[a].y <= th[b].y + th[b].h && th[b].y <= th[a].y + th[a].h) {
          u8 to = th[a].group < th[b].group ? th[a].group : th[b].group;
          th[a].group = th[b].group = to;
          again = true;
        }
  }
  for (int a = n - 1; a >= 0; a--) { // the first sprite is in front
    int left = 1 << 20, right = -(1 << 20), bottom = -(1 << 20);
    for (int b = 0; b < n; b++)
      if (th[b].group == th[a].group) {
        if (th[b].x < left) left = th[b].x;
        if (th[b].x + th[b].w > right) right = th[b].x + th[b].w;
        if (th[b].y + th[b].h > bottom) bottom = th[b].y + th[b].h;
      }
    int row = bottom < v->top + 1 ? v->top : bottom > v->bottom ? v->bottom - 1 : bottom - 1;
    float wx, wy, wh, mid = (left + right) * 0.5f;
    foot(mid + s_ox[row], (float)(s_oy[row] + bottom - row), &wx, &wy, &wh);
    static PER_VIEW u8 can[64 * 64];
    const Thing *t = &th[a];
    sprite(can, 64, t->w, t->h, t->tile, t->attr);
    billboard(v, can, 64, t->w, t->h, (int)(mid - t->x), bottom - t->y, wx, wy, wh, 0,
              g_opt.lights && lights_dull(t->tile, t->attr >> 1 & 7));
  }
}

// Between the walls of the fortress the camera keeps clear of them: where it would stand
// in a wall or behind one, it goes to the nearest place on the road from where nothing but
// road lies between it and its rider, and gently, so that it slides along a wall and round
// a corner. Where there is none near, it comes up closer behind the rider, but not close.
enum { CLEAR_OF_WALL = 36, CLEAR_AT_LEAST = 18, CLEAR_LAST = 6, CAMERA_REACH = 64, CAMERA_STEP = 4, SIGHT_STEP = 8 }; // as clear as that; on a narrow road, as this; and with its rider right at a wall, as the last
static const float k_closest = 0.55f; // of the way it keeps
static const float k_slide = 0.2f, k_hurry = 0.5f, k_round = TURN / 24;
enum { ROUND_MOST = 9 };
// Where the camera may be: over the ground, but not in the spikes of a fortress wall, which
// the map has as ground of a kind of its own although they are in the wall.
static bool room(int px, int py) {
  if (px < 0 || py < 0 || !is_ground(px / PATCH, py / PATCH)) return false;
  // The recessed traps on the north straight use the same material
  // as the drops, but have clear space above them for the camera.
  return !s_walled || (s_king && py < 384) || (s_map[py / PATCH * GRID + px / PATCH] & 15) != SPIKES;
}
static bool roomy(float x, float y, int clear) {
  for (int k = 0; k < 9; k++)
    if (!room((int)(x + (k % 3 - 1) * clear), (int)(y + (k / 3 - 1) * clear))) return false;
  return true;
}
static bool in_sight(float x, float y, float rx, float ry) { // nothing but ground between
  const float far = hypotf(rx - x, ry - y);
  // At impact the bike can be half a patch into the teeth. The
  // camera still belongs in the channel in front of the plate.
  const bool hit = (s_spike_walls || s_black || s_king) && rx >= 0 && ry >= 0 && rx < WORLD && ry < WORLD &&
                   (s_map[(int)ry / PATCH * GRID + (int)rx / PATCH] & 15) == SPIKES;
  for (float d = 0; d < far - (hit ? PATCH : 0); d += SIGHT_STEP)
    if (!room((int)(x + (rx - x) * d / far), (int)(y + (ry - y) * d / far))) return false;
  return true;
}
// The side of a step that the picture does not show is given what its other side shows: the
// far end of the same block of ground, which does look the picture's way. From a place just
// inside the block, on along x or y until the ground drops; where that is, how high the
// block is there and how high what lies below it. False: no end near, or no drop.
static bool other_side(const View *v, float px, float py, bool along_y, float *qx, float *qy, float *crest, float *below) {
  for (int k = 1; k <= BLOCK; k++) { // at each edge of a patch: a slope is no drop
    const float edge = along_y ? (float)(((int)py >> 4) + k) * PATCH : (float)(((int)px >> 4) - k + 1) * PATCH;
    const float x = along_y ? px : edge + 0.5f, y = along_y ? edge - 0.5f : py; // the last of the block
    if (x < 1 || y >= WORLD - 1) return false;
    const float inside = height_at(v->heights, x, y), outside = along_y ? height_at(v->heights, x, y + 1) : height_at(v->heights, x - 1, y);
    if (outside < inside - DROP) {
      *qx = x, *qy = y, *crest = inside, *below = outside;
      return true;
    }
  }
  return false;
}

// The colour of the ground at a point of the track. In the open, one that the picture does
// not show takes that of ground as high as itself that it does show: the nearest to its
// left or right in the picture, and from there on as in a mirror, so that a shore goes on
// behind a pier as it came. The sea goes on there, where the picture has the pier. And
// beside the track of the beach there is the sea and nothing else: the picture has rock
// there that the map knows nothing of, and that would lie flat on the water.
enum { ASIDE_MOST = 160 };
static inline bool known(float x, float y, float u, float w, float h, int *colour) {
  *colour = ground(u, w);
  if (elsewhere(u, w, h)) return false;
  return !s_sea || *colour <= 0 || s_water[*colour] || (x >= 0 && y >= 0 && x < WORLD && y < WORLD && (s_map[((int)y >> 4) * GRID + ((int)x >> 4)] & 15));
}
// On the island, use an unobstructed stretch of planks for each grade.
// The original picture puts beams, posts and sometimes water into the
// same columns as the planks. Only the deck belongs on the riding surface.
static int pier_floor(const Pier *p, int x, int y) {
  const int across = y - p->y, kind = s_map[(y >> 4) * GRID + (x >> 4)] & 15;
  if (kind == 8 || kind == 10) {
    const int along = x - (kind == 8 && p->x0 < 640 ? 640 : p->x0);
    const int u = (kind == 8 ? 832 : 3072) + along + across;
    const int v = (kind == 8 ? 736 - along : 1024) + across / 2;
    const int c = ground(u, v);
    return c / 16 == 6 ? c : kind == 8 ? 102 : 101;
  }
  const int sx = 512 + (x & 63), sy = 192 + across;
  const int c = ground(sx + sy, LEVEL + ((sy - sx) >> 1) - 64);
  return c >= 49 && c <= 55 ? c : 54;
}

static int labyrinth_floor(const View *v, int x, int y, float h) {
  const int kind = s_map[(y / PATCH) * GRID + x / PATCH] & 15;
  if (x >= 762 && x < 774 && y >= 1788 && y < 1924 && (y - 1788) % 35 < 31)
    return x == 762 || x == 773 ? 38 : 39;
  if (y >= 1472 && kind == SPIKES) {
    if (!labyrinth_spill(x, y)) return 33;
    const int lip = y & ~(PATCH - 1);
    return ground(x + lip, LEVEL + (lip - x) / 2 - (int)height_at(v->heights, x, y));
  }
  if (y < 384 && (kind == SPIKES || kind == 2)) {
    // The projected ramp and the near wall cover part of the pit.
    // Copy an intact pair of plates from the lane beside the current.
    const int sx = 1312 + ((x & 127) - 64), sy = 960 + ((y & 63) - 32);
    if (abs(sx - 1312) <= 17 && abs(sy - 960) <= 17)
      return ground(sx + sy, LEVEL + ((sy - sx) >> 1) - DRAIN_RISE);
    return 36;
  }
  if (y < 384 && kind == 8) {
    // Both boosted ramps are painted exclusively on the upper layer.
    const int c = standing(x + y, LEVEL + ((y - x - (x & 63)) >> 1) - DRAIN_RISE);
    return c >= 34 && c <= 39 ? c : 37;
  }
  const int c = ground(x + y, LEVEL + ((y - x) >> 1) - h);
  if (kind == PAD && c >= 120 && c <= 125) return c;
  if (kind == MIRE && c >= 97 && c <= 111) return c;
  if (c >= 34 && c <= 42) return c;
  if (c == 33 && kind == 2) return c;
  return 36;
}

// On the first city course the jump after the first bend rises over five
// blocks. The picture fits the asphalt into four. Beyond that are the ends
// of the beams and the house behind them. Sample the deck along its slope,
// independently of any height cut away to keep the camera clear.
static int floor_at(const View *v, float x, float y, float h) {
  if (s_chain) {
    if (x < 0 || x >= WORLD || y < 0 || y >= WORLD) return open_sea((int)x, (int)y);
    const int c = coast_colour((int)x, (int)y);
    return c ? c : s_column[(int)y * WORLD + (int)x];
  }
  if (s_streets) {
    if (x < 0 || x >= WORLD || y < 0 || y >= WORLD) {
      if (s_city_bridge) return bridge_pavement((int)x, (int)y);
      if (s_flat_city) return s_column[(896 + ((int)y & 255)) * WORLD + 384 + ((int)x & 255)];
      return overpass_pavement((int)x, (int)y);
    }
    if (s_city_bridge && !h && bridge_span((int)x, (int)y)) return bridge_below((int)x, (int)y);
    return s_column[(int)y * WORLD + (int)x];
  }
  if (s_base) {
    // At a jump the last terrain sample can fall just inside the
    // landing. Keep the red edge paint off the floor far below it.
    if ((s_saturn || s_mars) && h <= BASE_FLOOR) return s_void;
    if (x < 0 || x >= WORLD || y < 0 || y >= WORLD) return s_void;
    return s_column[(int)y * WORLD + (int)x];
  }
  if (s_circuit) {
    if (x >= 0 && x < WORLD && y >= 0 && y < WORLD) return s_column[(int)y * WORLD + (int)x];
    // Continue a clean patch of sand beyond the collision grid.
    return s_column[(s_circuit->sand_y + ((int)y & 255)) * WORLD + s_circuit->sand_x + ((int)x & 255)];
  }
  if (s_sewer) {
    if (s_king && x >= 0 && y >= 0 && x < WORLD && y < WORLD) return labyrinth_floor(v, (int)x, (int)y, h);
    if (s_sewer == &k_maze && x >= 1274 && x < 1286 && y >= 1788 && y < 1924 && ((int)y - 1788) % 35 < 31)
      return x < 1275 || x >= 1285 ? 38 : 39;
    if (s_black || s_across) {
      // The four yellow dashes are only four units deep in plan.
      // Broaden them along the road and carry them to both shoulders.
      const int stripe = s_across ? 1216 : 640;
      if (y >= stripe - 6 && y < stripe + 6 && x >= 124 && x < 260 && ((int)x - 124) % 35 < 31)
        return y < stripe - 5 || y >= stripe + 5 ? 38 : 39;
      if (s_black && black_shaft(x, y)) return 33;
    }
    if (s_across && x >= 0 && y >= 0 && x < WORLD && y < WORLD) {
      const int px = (int)x, py = (int)y;
      const int kind = s_map[(py / PATCH) * GRID + px / PATCH] & 15;
      if (kind == 8) {
        // The launches cross the full channel. The upper picture
        // contains the arrow and the far half of the concrete slope.
        const int c = standing(px + py, LEVEL + ((py - px - (px & 63)) >> 1));
        return c >= 34 && c <= 39 ? c : 37;
      }
      if (kind == MIRE || kind == SPIKES) {
        // Read a clear repeat of the flowing water. The drawing of
        // each launch covers the leading edge of the first current.
        const int u = 896 + (px & 63), v = 160 + (py & 31);
        return ground(u + v, LEVEL + ((v - u) >> 1));
      }
      if (kind == PAD) {
        const int c = ground(px + py, LEVEL + ((py - px) >> 1));
        if (c >= 120 && c <= 125) return c;
      }
    }
    // The lower layer has the floor even under the arches. Keep the
    // start stripe, cracks and trap plates, but no brickwork or cutaway.
    // Continue the moving water under the points to the base of
    // the trap. The drawing at this depth contains the spike wall.
    if (s_sewer == &k_trap && x >= 0 && y >= 0 && x < WORLD && y < WORLD &&
        (s_map[((int)y >> 4) * GRID + ((int)x >> 4)] & 15) == SPIKES) x -= PIECE;
    const int c = ground(x + y, LEVEL + (y - x) * 0.5f - h);
    if ((s_sewer_rise || s_spike_walls) && c >= 97 && c <= 111) return c; // boost arrows, currents and their borders
    if (c == 33 && x >= 0 && y >= 0 && x < WORLD && y < WORLD && (s_map[((int)y >> 4) * GRID + ((int)x >> 4)] & 15) == 2) return c;
    return c >= 34 && c <= 42 ? c : 36;
  }
  if (s_island) {
    // The thin checks on the upper layer stop short of both shores.
    if (y >= 444 && y < 464 && x >= 64 && x < 192)
      return y < 446 || y >= 462 ? 81 : (((int)x / 8) & 1) != (y >= 454) ? 87 : 83;
    const Pier *pier = pier_at(x, y);
    if (pier) return h > 0 ? pier_floor(pier, (int)x, (int)y) : 45;
    if (x >= GRASS && y >= GRASS_START && y < GRASS_END && x < s_grass_end[(int)y]) {
      const float sx = x < PALMS ? x : PALMS + (x - PALMS) * GRASS_SCALE;
      const int c = ground(sx + y, LEVEL + (y - sx) * 0.5f - BANK);
      return c >= 65 && c <= 74 ? c : 68;
    }
    if (x >= 0 && x < WORLD && y >= 0 && y < WORLD) {
      const int c = coast_colour((int)x, (int)y);
      if (c) return c;
    }
    if (x >= 1792 && x < 1920 && y >= 384 && y < 1408) {
      // The four rises along the palm trees cast strips of timber onto
      // the flat sand on either side in the isometric image.
      const int kind = s_map[((int)y >> 4) * GRID + ((int)x >> 4)] & 15;
      const int c = ground(x + y, LEVEL + (y - x) * 0.5f - h);
      if (kind == 9 || kind == 11) return c / 16 == 6 ? c : kind == 9 ? 101 : 102;
      if (c / 16 == 6 || (c >= 49 && c <= 55)) {
        const int sy = 832 + ((int)y & 63);
        return ground(x + sy, LEVEL + (sy - x) * 0.5f - 64);
      }
    }
  }
  if (v->first_city) {
    // Match the black and white paint between the two yellow edge lines.
    if (x >= 962 && x < 978 && y >= 150 && y < 238) {
      const int row = (int)x - 962;
      return !row || row == 15 || ((((int)y - 150) ^ row) & 8) ? 33 : 39;
    }
    const int ramp = city_jump(x, y);
    if (ramp == WOOD_JUMP) return s_boards[(int)board_row(y)][(int)x - BOARD_X];
    if (h > 0 && (ramp == BEND_JUMP || ramp == RETURN_JUMP) && city_parapet(ramp, x, y)) {
      const int along = (int)(ramp == BEND_JUMP ? y : x);
      const int across = (int)(ramp == BEND_JUMP ? x : y) & 7;
      return !(along & 15) ? 34 : !across || across == 7 ? 36 : 38;
    }
    if (ramp == BEND_JUMP && h > 0) {
      const float along = (y - RAMP_Y) * (RAMP_PAINT - RAMP_RIM) / RAMP_LENGTH;
      // The visible asphalt starts one panel in, past the concrete
      // parapet. Centre its paint on the physical middle of the jump.
      const float across = RAMP_X + PANEL_W + (x - RAMP_X) * 88 / RAMP_WIDTH;
      return ground(across + RAMP_Y + along, (RAMP_Y - across) * 0.5f + LEVEL);
    }
    if (ramp == RETURN_JUMP && h > 0) return ground(x + y, (y - x) * 0.5f + LEVEL - (x - RETURN_X) * 0.5f);
    // Both concrete ramps and pieces of the buildings behind them are
    // also in the lower layer. On the flat, use intact street and paving
    // from the same straight, and the dirt of the landing where indicated.
    if (x >= 416 && x < 684 && y >= 0 && y < 256) {
      if ((s_map[((int)y >> 4) * GRID + ((int)x >> 4)] & 15) == 2) {
        x = 672 + ((int)x & 15);
        y = 144 + ((int)y & 31);
      } else x = 1088 + ((int)x & 63);
    } else if (ramp == BEND_JUMP || (x >= RAMP_X + RAMP_WIDTH && x < 1912 && y >= 648 && y < 912)) {
      y = 608 + ((int)y & 63);
    }
  }
  const float u = x + y, w = (y - x) * 0.5f + LEVEL - h;
  if (s_sea && (u < 0 || w < 0 || u >= PIC_W || w >= PIC_H)) { // beyond the picture the sea goes on: as the picture has it at its other end, where that is the sea
    const int c = ground(u - floorf(u / PIC_W) * PIC_W, w - floorf(w / PIC_H) * PIC_H);
    return c > 0 && s_water[c] ? c : s_deep;
  }
  int c = ground(u, w), further;
  // The nothing a factory stands in is drawn where the picture has the road that is beside
  // it and above it: no second road down there.
  if (s_hangs && h < OTHER && elsewhere(u, w, h)) return s_void;
  if (!s_open || known(x, y, u, w, h, &c)) return c;
  for (int d = 1; d <= ASIDE_MOST; d++)
    for (int side = -1; side <= 1; side += 2) {
      const float by = (float)(side * d);
      if (fabsf(height_at(v->heights, x + by * 0.5f, y + by * 0.5f) - h) > 1 || !known(x + by * 0.5f, y + by * 0.5f, u + by, w, h, &c)) continue;
      return fabsf(height_at(v->heights, x + by, y + by) - h) <= 1 && known(x + by, y + by, u + 2 * by, w, h, &further) ? further : c;
    }
  return s_plain[(x < 0 || y < 0 || x >= WORLD || y >= WORLD ? 0 : s_map[((int)y >> 4) * GRID + ((int)x >> 4)]) & 15];
}

// What is seen through a gap in the side of a pier. The line of sight goes on under the
// deck: up into its planks, down into the water below it, which lies in its shade, or out
// at the other side and on to whatever comes next; and there may be another pier. It is
// followed from so far away, where it came in over ground this high; fall: how much lower
// it is for each step further. False: it ends in the sky.
static bool through(const View *v, float dx, float dy, float z, float fall, float base, int water, u32 *colour, float *depth) {
  bool under = true;
  float before = base;
  int last_x = 0, last_y = 0;
  float was = z;
  for (float at = z + 1, next; at < k_far; was = at, at = next) {
    const float px = v->x + at * dx, py = v->y + at * dy, up = v->h - fall * at, h = height_at(v->heights, px, py);
    next = at + (under ? 2 : 4 + at * 0.02f);
    const int patch_x = (int)(px + WORLD) >> 4, patch_y = (int)(py + WORLD) >> 4;
    const bool hidden = patch_x != last_x && patch_y == last_y ? dx < 0 : patch_y != last_y && patch_x == last_x ? dy > 0 : dx < 0 || dy > 0;
    last_x = patch_x, last_y = patch_y;
    if (px < -k_far || py < -k_far || px > WORLD + k_far || py > WORLD + k_far || (fall <= 0 && up > 16 * PATCH)) return false;
    if (up > h) { under = false, before = h; continue; }
    const float u = px + py, w = (py - px) * 0.5f + LEVEL;
    int c;
    if (under) {
      if (up < h - DECK && up > base) continue;
      c = up > base ? (s_creek || s_big_rock || s_whirl ? 50 : s_ino ? 98 : ground(u, w - h)) : water;
      *colour = mix(c > 0 ? v->palette[c] : v->haze, 0, SHADE);
    } else {
      bool gap = false;
      const bool side = up < h - 1.5f && h > before + 1.5f;
      if (side) { // the side of what comes next: as the picture has it, if it looks the picture's way
        c = hidden ? 0 : standing(u, w - up);
        if (c <= 0 && !hidden) c = ground(u, w - up), gap = c > 0 && s_water[c];
        if (c <= 0) c = s_side;
      } else { // the ground: where the line of sight comes down on it, which is before here
        if (fall > 0 && h <= before + 1.5f && (at = (v->h - h) / fall) < was) at = was;
        c = floor_at(v, v->x + at * dx, v->y + at * dy, h);
      }
      if (gap) { under = true, base = before, water = c; continue; }
      *colour = c > 0 ? v->palette[c] : v->haze;
      if (hidden && side) *colour = mix(*colour, 0, BEHIND);
    }
    *colour = mix(*colour, v->haze, hazy(at));
    *depth = at;
    return true;
  }
  return false;
}

// The light lands under the end of the arm, even if the bulb has
// already gone above the picture. The first city has its lamps cut
// straight out of the picture, with a different foot on each column.
static LightPoint s_posts[32];
static int s_lamps;
static void find_posts(int style) {
  s_lamps = 0;
  if (style != CITY) return;
  for (int i = 0; i < s_runs; i++) {
    const Run *r = &s_run[i];
    if (!r->turns || !r->way || fabsf(r->dx) < 19 || fabsf(r->dx) >= 20) continue;
    const float h = s_streets ? r->h : 0;
    LightPoint p = {r->x + (r->way == 1 ? r->dx : 0), r->y + (r->way == 2 ? r->dx : 0), h};
    int j = 0;
    while (j < s_lamps && (s_posts[j].x != p.x || s_posts[j].y != p.y)) j++;
    if (j == s_lamps && s_lamps < (int)(sizeof s_posts / sizeof *s_posts)) s_posts[s_lamps++] = p;
  }
}

// Rebuilt walls can repeat or mirror the same column, so the original
// screen coordinates no longer tell a window from a door. A door runs
// down to the sill. Only the hut facade can carry its torch colours.
static inline u16 wall_light(int style, const Run *r, int up, const u8 *column, u8 ink) {
  if (style == CITY) {
    if (r->turns && r->way && fabsf(r->dx) >= 12 && ink >= 86 && ink <= 87) {
      const int y = up + (s_streets ? 0 : (int)r->h);
      if (y >= 65 && y <= 69) return LIGHT_BULB;
    }
    if (r->of && (ink == 63 || ink == 79 || ink == 95) && (up >= 36 || (r->rows > 4 && column[4] != ink)))
      return LIGHT_GLASS | ink;
  }
  if (style == BEACH && r->of && (ink == 106 || ink == 107)) return LIGHT_GLASS | ink;
  return ink;
}

// Each ray writes just one column. The track is held for reading by
// the calling view, which also supplies its own palette, deck and buffers.
typedef struct {
  const View *view;
  const Rider *bike;
  const ShortJump *landed;
  const LightWaves *waves;
  bool high_base, past_grate, falling;
  u32 (*picture)[MAX_W];
  float (*depth)[MAX_W];
  u16 (*surface)[MAX_W];
} GroundPass;

static void draw_ground(const void *context, int first, int end) {
  const GroundPass *job = context;
  const View v = *job->view;
  const Rider *bike = job->bike;
  const int top = v.top, bottom = v.bottom;
  const bool high_base = job->high_base;
  // The ground: every column of the picture looks along one line over the track. Followed
  // away from the camera, the ground under it fills the column from the bottom up, each
  // piece above what nearer ground has left free.
  const bool behind = v.fx - v.fy < 0; // looking down the picture: the steps met are those it hides
  const bool first_city = v.first_city;
  // Once a wheel has cleared a lip and dropped below it, the camera
  // may still be on the pier. Cut that deck away as one piece.
  const Pier *cleared = NULL;
  const ShortJump *landed = job->landed;
  if (s_island)
    for (int n = 0; n < PIERS; n++) {
      const Pier *p = &s_piers[n];
      if (bike->y < p->y || bike->y >= p->y + 128 || bike->z >= abs(p->lip)) continue;
      if (p->lip > 0 ? v.x < p->x1 && bike->x >= p->x1 : v.x >= p->x0 && bike->x < p->x0) cleared = p;
    }
  const int on_jump = first_city ? city_jump(bike->x, bike->y) : STREET;
  const bool climbing = on_jump == BEND_JUMP ? v.fy > 0 : on_jump == RETURN_JUMP ? v.fx > 0 :
                        on_jump == WOOD_JUMP && (board_row(bike->y) < 64 ? v.fy > 0 : v.fy < 0);
  // When looking out from under a lip after landing, cut away the whole
  // obstruction behind the bike instead of digging a trench through it.
  const bool past_return = first_city && bike->x >= RETURN_X + RAMP_LENGTH && v.x < RETURN_X + RAMP_LENGTH &&
                           bike->y >= RETURN_Y && bike->y < RETURN_Y + RETURN_WIDTH && bike->z < RAMP_LENGTH / 2;
  const bool past_bend = first_city && bike->y >= RAMP_Y + RAMP_LENGTH && v.y < RAMP_Y + RAMP_LENGTH &&
                         bike->x >= RAMP_X && bike->x < RAMP_X + RAMP_WIDTH && bike->z < RAMP_LENGTH / 2;
  // Jumping Square has two one-way drops. A slow landing can leave the
  // camera above the launch ramp even after the bike reaches the dirt.
  const bool past_first = s_circuit == &k_square && bike->z < 64 && bike->x < 896 && v.x >= 896 &&
                          bike->y >= 128 && bike->y < 256;
  const bool past_boost = s_circuit == &k_square && bike->z < 64 && bike->y < 1472 && v.y >= 1472 &&
                          bike->x >= 1536 && bike->x < 1728;
  const bool past_lip = s_overpass && bike->z < LIP_H && bike->y >= LIP && v.y < LIP &&
                        bike->x >= 1680 && bike->x < 1792;
  const bool past_grate = job->past_grate;
  // Keep the side of the deck intact as the bike drops below it.
  const bool falling = job->falling;
  const u32 nothing = v.palette[0];
  // Valley's kerbs have an outer face halfway through a ground patch.
  const bool bank = s_valley || s_circuit == &k_square;
  const int edge_shift = bank || first_city ? 3 : 4;
  for (int i = first; i < end; i++) {
    const float side = (i - v.half + 0.5f) / v.focal, dx = v.fx + side * v.rx, dy = v.fy + side * v.ry;
    int roof = top, low = bottom, last_x = 0, last_y = 0;
    float last_h = height_at(v.heights, v.x, v.y), last_z = 0, last_roof = s_across ? drain_roof(v.x, v.y) :
                      s_king ? labyrinth_roof(v.x, v.y, last_h) : last_h;
    for (float z = k_near; z < k_far && low > roof;) {
      const float px = v.x + z * dx, py = v.y + z * dy;
      const int ramp = first_city ? city_jump(px, py) : STREET;
      const Pier *pier = s_island ? pier_at(px, py) : NULL;
      float h;
      if (ramp == BEND_JUMP || ramp == RETURN_JUMP) {
        // Both long ramps have low concrete parapets. Keep the caps
        // parallel to the grade and clear them with the deck on landing.
        const bool bend = ramp == BEND_JUMP;
        const float rise = (bend ? py - RAMP_Y : px - RETURN_X) * 0.5f;
        h = (bend ? past_bend : past_return) ? 0 : rise + (city_parapet(ramp, px, py) ? 6 : 0);
      } else if (ramp == WOOD_JUMP) h = 32 - fabsf(64 - board_row(py)) * 0.5f;
      else h = height_at(v.heights, px, py);
      if (pier && pier == cleared) h = 0;
      const bool cut = (past_first && px >= 896 && py >= 128 && py < 256) ||
                       (past_grate && px >= 576 && px < 768 && py >= 128 && py < 256) ||
                       (past_boost && py >= 1472 && px >= 1536 && px < 1728) ||
                       (landed && px >= landed->x && px < landed->x + landed->width && py >= landed->y && py < landed->y + landed->depth) ||
                       (past_lip && py < LIP && px >= 1680 && px < 1792);
      if (cut) h = 0;
      if (s_sewer_rise) {
        // The roof follows both grades. Fill down from above as the floor
        // fills up from below, even when the roof dips below the horizon.
        const float lid = s_across ? drain_roof(px, py) : s_king ? labyrinth_roof(px, py, h) :
                          s_black && black_shaft(px, py) ? FALL_H : h;
        const float end = v.horizon + (v.h - lid - ARCH_H) * v.focal / z;
        if (roof + 0.5f < end) {
          const float grade = (lid - last_roof) / (z - last_z);
          const float height = lid + ARCH_H - v.h - grade * z;
          while (roof < low && roof + 0.5f < end) {
            const float rise = (v.horizon - roof - 0.5f) / v.focal;
            const float at = fmaxf(last_z, fminf(z, height / (rise - grade)));
            const int x = (int)(v.x + dx * at), y = (int)(v.y + dy * at);
            job->picture[roof][i] = ceiling_brick(&v, x, y, at, at / v.focal, hazy(at));
            job->depth[roof++][i] = at;
          }
        }
        last_z = z;
        last_roof = lid;
      } else if (!s_storm && !s_silent && !s_crown && !s_flat_city && !falling && !(climbing && ramp == on_jump) && z < v.back - k_before && (s_crab || fabsf(z * side - v.lean * z / v.back) < k_window)) {
        // On the steep descent the lens can be inside the hill. Clear
        // the entire slope behind the rider, including both shoulders.
        // The short jumps clear their entire lip above. A
        // narrow cut here would gouge the ramp beside the rider.
        const float line = v.h - v.up * z / v.back - k_below;
        const bool limit = s_island || s_chain || s_circuit || s_base || s_overpass || s_city_bridge;
        float minimum = limit ? fmaxf(0, bike->z) : 0;
        // The bank rises half a unit per unit east. Deepen the cut
        // on the uphill side only, fading it out as the bike lines
        // up with the climb or descent.
        if (s_big_rock && big_rock_bend((int)px, (int)py))
          minimum = fmaxf(0, minimum - fmaxf(0, px - bike->x) * 0.5f * v.fy * v.fy);
        if (h > line && h > minimum) h = fmaxf(minimum, line);
      }
      const float edge = v.horizon + (v.h - h) * v.focal / z;
      const int patch_x = (int)(px + WORLD) >> edge_shift, patch_y = (int)(py + WORLD) >> edge_shift;
      const int row = edge <= roof ? roof : (int)ceilf(edge);
      if (row < low) {
        const float u = px + py, w = (py - px) * 0.5f + LEVEL;
        const int part = hazy(z);
        const int island_grade = s_chain && h > 0 ? s_map[((int)py >> 4) * GRID + ((int)px >> 4)] & 15 : 0;
        const bool bridge = h > 0 && ((s_creek && creek_deck((int)px, (int)py)) ||
                                      (s_big_rock && big_rock_deck((int)px, (int)py)) ||
                                      (s_whirl && whirlpools_pier((int)px, (int)py)));
        int top_colour;
        if (cut && s_flat_city) {
          top_colour = ground(u, w);
        } else if (cut && landed && s_silent) {
          // Repeat the dirt immediately beyond the lip into the cleared
          // area, keeping the ridges in phase on all three rough landings.
          const int sx = landed->drop == DROP_WEST ? landed->x - 32 + ((int)px & 31) : (int)px;
          const int sy = landed->drop == DROP_NORTH ? landed->y - 32 + ((int)py & 31) :
                         landed->drop == DROP_SOUTH ? landed->y + landed->depth + ((int)py & 31) : (int)py;
          top_colour = s_column[sy * WORLD + sx];
        } else if (cut && landed && s_storm) {
          // Extend the landing back over the cleared lip. The three
          // staggered pads lead onto dirt, the two full jumps onto gravel.
          const int sx = landed->drop == DROP_WEST ? landed->x - 1 : (int)px;
          const int sy = landed->drop == DROP_SOUTH ? landed->y + landed->depth : (int)py;
          top_colour = (s_map[(sy / PATCH) * GRID + sx / PATCH] & 15) == 2 ? storm_gravel((int)px, (int)py) : 100;
        } else if (cut && landed) {
          // The half-width jumps land on sand. Only the full-width
          // jump ends over the channel.
          const int sx = 128 + ((int)px & 127), sy = 960 + ((int)py & 63);
          top_colour = s_ino || s_creek || s_big_rock || s_whirl || landed->width == 128 ? 45 : ground(sx + sy, LEVEL + ((sy - sx) >> 1));
        } else if (cut) top_colour = s_mercury ? 68 : s_overpass ? 37 : 100;
        else top_colour = s_hollow && elsewhere(u, w - h, h) ? s_void : floor_at(&v, px, py, h);
        // The side of a step is in the picture if it looks the picture's way: to the left
        // of the track or down it. The line of sight came in through that side.
        const bool hidden = patch_x != last_x && patch_y == last_y ? dx < 0 : patch_y != last_y && patch_x == last_x ? dy > 0 : behind;
        bool looked = false, other = false, tiled = false;
        float ou = 0, ow = 0, crest = 0, below = 0;
        for (int y = row; y < low; y++) {
          const float up = v.h - (y + 0.5f - v.horizon) * z / v.focal; // how high this row looks at what is so far away
          int c = top_colour, far = part;
          float at = z;
          bool dark = false;
          const bool step_up = up < h - 1.5f && up > last_h && h > last_h + 1.5f;
          if (s_flat_city && step_up) {
            // Both sides taper. The high end has a level crossbeam
            // with a support at either end and one in the centre.
            const int along = (s_twin ? (int)py : (int)px) & 31;
            const int post = along < 16 ? along : 31 - along;
            const bool flank = s_twin ? patch_y != last_y : patch_x != last_x;
            const int col = flank ? (s_twin ? (int)px : (int)py) & 63 : post;
            c = s_street_side[col][(int)(h - up) & 31];
            if (!c) c = 104;
            dark = hidden;
          } else if ((s_overpass || s_city_bridge) && step_up) {
            const int down = (int)(h - up);
            if (s_overpass && py >= 1728 && py < 1856 && px >= 448 && px < 1088) {
              c = down < 4 ? 98 : 35;
            } else if (down < (s_city_bridge ? GIRDER : FASCIA)) {
              const int along = (int)(patch_x != last_x ? py : px);
              c = s_fascia[along & (PANEL_W - 1)][down];
              dark = hidden;
            } else {
              if (y + 0.5f <= v.horizon) continue;
              at = v.h * v.focal / (y + 0.5f - v.horizon);
              if (at >= k_far) continue;
              c = s_city_bridge ? bridge_below((int)(v.x + at * dx), (int)(v.y + at * dy)) :
                            overpass_pavement((int)(v.x + at * dx), (int)(v.y + at * dy));
              far = hazy(at);
              dark = true;
            }
          } else if (s_base && step_up) {
            const bool along_y = patch_x != last_x;
            const int below_deck = (int)(h - up);
            const u8 *panel = NULL;
            if (s_saturn && along_y) {
              const int i = (int)py & (BASE_SPAN - 1);
              if (saturn_ramp((int)px, (int)py) && px >= 760 && px < 1160) panel = s_base_side[BASE_LIP][i];
              if (px >= 1536 && px < 1544 && py >= 1024 && py < 1344) panel = s_base_side[BASE_BUFFER][i];
            }
            if (s_mars && along_y) {
              const int i = (int)py & (BASE_SPAN - 1);
              const bool crossing = (px >= 1472 && px < 1480) || (px >= 1144 && px < 1152);
              if ((crossing && py >= 512 && py < 640) || (px >= 1024 && px < 1032 && py >= 832 && py < 960))
                panel = s_base_side[BASE_LIP][i];
              if (px >= 1792 && px < 1800 && py >= 1024 && py < 1472) panel = s_base_side[BASE_BUFFER][i];
            }
            if (panel && below_deck < BASE_SPAN && panel[below_deck]) {
              c = panel[below_deck];
              dark = true;
            } else if (high_base && (panel || below_deck >= 64)) {
              // Below one bay of steel there is open space. Put the
              // depth plane at the floor so distant towers show through.
              if (y + 0.5f <= v.horizon) continue;
              at = (v.h - BASE_FLOOR) * v.focal / (y + 0.5f - v.horizon);
              if (at >= k_far) continue;
              far = hazy(at);
              c = s_void;
            } else if (s_venus && !along_y && px >= VENUS_LEFT && px < VENUS_RIGHT && py >= 440 && py < 448 && up >= VENUS_LOW)
              c = s_base_lift[(int)px & 63][(int)up & 63];
            else if (!high_base && along_y && px >= 1216 && px < 1224 && py >= 1536 && py < 1664 && up >= 0)
              c = s_base_lift[(int)py & 63][(int)up & 63];
            else {
              const int along = (int)(along_y ? py : px);
              c = s_base_truss[along & (PIECE - 1)][(int)(h - up) & 63];
              dark = along_y;
            }
          } else if (s_circuit && step_up) {
            const bool along_y = patch_x != last_x;
            const int along = (int)(along_y ? py : px);
            const bool dirt = s_circuit != &k_square && (s_map[((int)py >> 4) * GRID + ((int)px >> 4)] & 15) >= 12;
            // Both levels use the same strip of pale coping.
            const bool rim = bank && top_colour >= 83 && top_colour <= 87 && h - up <= KERB_RIM;
            const int layer = rim ? KERB_BANK + KERB_RIM - (int)ceilf(h - up) :
                            s_silent ? (int)up % 96 : (int)up & 63;
            c = dirt ? 99 : s_jump_side[along & 31][layer];
            dark = !along_y;
          } else if (s_big_rock && step_up && abs((int)px - PAIR_X) < PAIR_HALF && abs((int)py - PAIR_Y) < PAIR_HALF) {
            // Wrap the two visible faces in the drawing around each rock.
            int a, b;
            rock_centre((int)px, (int)py, &a, &b);
            const bool face_x = abs(a) > abs(b);
            const int across = face_x ? b : a;
            c = standing((face_x ? 1088 : 1120) + across, 1256 + (face_x ? across : -across) / 2 - (int)up);
            if (c < ROCK || c >= SURF) c = 84;
            dark = face_x;
          } else if (s_big_rock && step_up && big_rock_bend((int)px, (int)py)) {
            // The inner wall of the bank is rock. Follow the local
            // slope all the way to its sandy edge, including the notch.
            const int along = (int)(patch_x != last_x ? py : px);
            c = s_rock[along & (COAST_PERIOD - 1)][(int)up];
            // Shade the inside of the cut below its sunlit lip.
            if (z < v.back && last_h > 0 && up < h - 4)
              c = up < last_h + 2 ? 81 : c < 85 ? 82 : 83;
            dark = hidden;
          } else if (step_up && (pier || bridge || island_grade >= SLOPE)) {
            if (s_whirl && bridge) {
              // Its piles and beams are separate from the thin deck.
              c = h - up < DECK ? 49 : 0;
            } else if (pier || bridge) {
              // Repeat one bay of the pier along the sides and across the
              // exposed ends. Continue its piles down to the waterline.
              const int along = (int)(patch_x != last_x ? py : px) & (BAY_W - 1);
              int down = (int)(h - up);
              if (!bridge && down >= 40) down = 32 + down % 8;
              if (down >= BAY_W) down = BAY_W - 1;
              c = s_pier_side[along][down];
            } else if (s_big_rock || s_whirl) {
              // The climbs and jumps have independent
              // trestles. Leave the space below their planks open.
              const bool frame = island_grade == 11;
              c = h - up >= DECK ? 0 : h - up >= DECK - 1 ? 97 : 99;
              if (!c && s_big_rock && h <= BANK && (frame ? py < 768 : px < 896))
                c = s_braces[frame][(int)(h * 2) & (CRAB_RISE - 1)][(int)up];
            } else {
              // On either side of the ramp its height tells us how
              // far along the triangular frame this column stands.
              const bool small = (s_ino && py >= 640) || (s_creek && island_grade == 11);
              const bool steep = island_grade >= 12;
              int along = (int)(h * (steep ? 1 : 2));
              if (small && along >= 64) along = 63;
              if (along >= CRAB_RISE) along = CRAB_RISE - 1;
              if (s_creek && small && patch_y != last_y) {
                // Seen from the bridge, the high end has a level beam
                // and two upright piles. Keep the water visible between them.
                const int across = (int)px & 63;
                const int down = (int)(h - up);
                if (down < 8) c = s_pier_side[across & 15][16 + down];
                else if (across < 16 || across >= 48) c = s_pier_side[32 + (across & 15)][BANK - 1 - (int)up];
                else c = 0;
              } else if (s_ino && island_grade == 10 && patch_x != last_x) {
                // Looking back at the launch pier, the two piles
                // are inset from the ends of its level crossbeam.
                const int post = ((int)py - 8) & 31;
                const bool near_end = py < 1696 || py >= 1760;
                c = h - up < 8 ? 99 : near_end && post < 16 ? s_braces[1][48 + post][(int)up] : 0;
              } else c = h - up < DECK ? 99 : s_braces[small || steep][along][(int)up];
            }
            if (!c) {
              u32 seen;
              float away;
              if (through(&v, dx, dy, z, (y + 0.5f - v.horizon) / v.focal, last_h, 45, &seen, &away)) {
                job->picture[y][i] = seen;
                job->depth[y][i] = away + FLOOR_BACK;
                if (g_opt.lights) job->surface[y][i] = LIGHT_ROAD;
              }
              continue;
            }
            dark = hidden;
          } else if ((s_island || s_chain) && step_up && h >= (s_ino ? BANK / 2 : BANK) && last_h == 0) {
            // The lip can be met in the middle of a patch. Its bearing
            // belongs to the shore, independent of the camera's heading.
            const int sides = s_coast[((int)py >> 4) * GRID + ((int)px >> 4)];
            const bool along_y = sides ? (sides & 3) != 0 : patch_x != last_x;
            const int along = (int)(along_y ? py : px);
            const int level = (int)(s_crab && h >= CRAB_RISE ? up * 0.5f : s_ino && h < BANK ? up * 2 : up);
            const int rows = s_big_rock && h >= BIG_SUMMIT ? BIG_SUMMIT : BANK;
            c = s_rock[along % COAST_PERIOD][level >= rows ? rows - 1 : level];
            dark = c < SURF && (along_y ? dx < 0 : dy > 0);
          } else if (s_king && step_up && h - last_h > PATCH) {
            // A vertical face at the far end of each sunken trap.
            const int across = (int)(patch_x != last_x ? py : px) & 63;
            if (patch_y != last_y)
              c = ground(832 + across, 736 - ((across + 1) >> 1) - 1 - ((int)up & 31));
            else c = ground(896 + across, 704 + across / 2 - 1 - ((int)up & 31));
            dark = hidden;
          } else if (s_black && step_up && h - last_h > PATCH) {
            // The cutaway shows only the front of the waterfall. Use
            // dry masonry for the opposite side and ends of the shaft.
            const int along = (int)(patch_x != last_x ? py : px) & (PIECE - 1);
            c = fall_face(FALL_LEFT + along, (int)up);
            dark = true;
          } else if (ramp && step_up) {
            const int across = (int)(patch_x != last_x ? py : px);
            const int down = (int)(h - up);
            if (ramp == WOOD_JUMP) {
              const int row = (int)board_row(py);
              const int col = patch_x != last_x ? (row < 64 ? row : 127 - row) : across & 63;
              c = s_street_side[col][down & 31];
              if (!c) c = 104;
            } else {
              c = s_concrete[across % PANEL_W][down % PANEL_H];
            }
            dark = hidden;
          } else if (step_up) { // the side of a step
            bool stands = true;
            c = hidden ? 0 : standing(u, w - up);
            if (c <= 0 && !hidden) c = ground(u, w - up), stands = false;
            if (hidden && !s_hollow && !looked) {
              float qx, qy;
              const bool along_y = patch_y != last_y && (patch_x == last_x || dy > 0);
              looked = true;
              other = other_side(&v, px, py, along_y, &qx, &qy, &crest, &below);
              if (!other || h - last_h > 2 * (crest - below - 1)) { // none, or one far too low to tell: the cliff of this track
                const Face *f = NULL;
                for (int n = 0, fit = 0; n < s_faces && fit < 2 && top_colour > 0; n++) // one that looks the way this side would, if there is one
                  if (s_face[n].top[top_colour] && 1 + (s_face[n].along_x == along_y) > fit) f = &s_face[n], fit = 1 + (s_face[n].along_x == along_y);
                other = tiled = f != NULL;
                if (other) {
                  const float t = fmodf(along_y ? px : py, (float)f->length);
                  qx = f->along_x ? f->x + t : f->x, qy = f->along_x ? f->y : f->y + t, crest = f->crest, below = f->below;
                }
              }
              ou = qx + qy, ow = (qy - qx) * 0.5f + LEVEL;
            }
            if (c <= 0 && other) { // as far below the crest there as here; further down, its last rows once more
              float down = h - up;
              const float deep = crest - below - 1, all = h - last_h;
              if (tiled && all > deep + 1) down = all - down < FOOT_ROWS ? deep - (all - down) : (deep - FOOT_ROWS) - fabsf(fmodf(down, 2 * (deep - FOOT_ROWS)) - (deep - FOOT_ROWS)); // its foot at the foot; the rest down and up again, so that it has no seams
              else if (all > deep + 1 && all <= 2 * deep) down *= deep / all; // not as high there: stretched, if that is not far
              else if (down > deep) down = deep > SIDE_ROWS ? deep - fmodf(down - deep, SIDE_ROWS) : deep;
              c = standing(ou, ow - crest + down);
              stands = c > 0;
              if (c <= 0) c = ground(ou, ow - crest + down);
              dark = c > 0;
            }
            if (c <= 0 && hidden && !s_hollow) { // no other side near, as on a ramp: what lies on top of it just inside, again and again
              c = ground(u, w - h + 1 + fmodf(h - up, PATCH));
              if (c > 0 && s_water[c]) c = 0;
              dark = true;
            }
            if (c <= 0) c = s_hollow ? s_void : s_side, dark = true, stands = true;
            if (!stands && s_water[c]) { // a gap between the posts of a pier
              u32 seen;
              float away;
              if (through(&v, dx, dy, z, (y + 0.5f - v.horizon) / v.focal, last_h, c, &seen, &away)) {
                job->picture[y][i] = seen;
                job->depth[y][i] = away + FLOOR_BACK;
                if (g_opt.lights) job->surface[y][i] = LIGHT_ROAD;
              }
              continue;
            }
          } else if ((ramp || ((s_big_rock || s_whirl) && island_grade >= SLOPE)) && fabsf(h - last_h) <= 1.5f) {
            // This ray already hit the grade. Extrapolating the last
            // height as a flat plane near the horizon samples the street
            // or sea well in front of the climb.
            c = top_colour;
          } else if (up < h - 1.5f && v.h > last_h + 1) { // ground this side of here, as high as it was before
            at = (v.h - last_h) * v.focal / (y + 0.5f - v.horizon);
            if (at > z) at = z;
            const float qx = v.x + at * dx, qy = v.y + at * dy;
            c = floor_at(&v, qx, qy, last_h);
            far = hazy(at);
          }
          u32 colour = c < 0 ? v.haze : c ? v.palette[c] : nothing;
          if (job->waves && !step_up && c > 0 && s_water[c] && at < k_far * 0.55f) {
            const float wx = v.x + at * dx, wy = v.y + at * dy;
            float sx, sy;
            const int gleam = lights_wave(job->waves, c, (int)(wx + wy), (int)(LEVEL + (wy - wx) * 0.5f), &sx, &sy);
            const int sample = floor_at(&v, wx + sx, wy + sy, last_h);
            if (sample > 0 && s_water[sample]) colour = v.palette[sample];
            if (gleam) colour = mix(colour, v.palette[FOAM], gleam);
          }
          if (s_city_bridge && !h && (s_sunset ? sunset_deck((int)px, (int)py) : bridge_span((int)px, (int)py)))
            colour = mix(colour, 0, 88);
          const bool shaded = (s_circuit || s_base || s_streets || s_island || s_chain || (first_city && !ramp)) && !step_up && !(s_city_bridge && h > 0);
          if ((s_sewer || shaded) && px >= 0 && py >= 0 && px < WORLD && py < WORLD)
            colour = mix(colour, 0, s_column[(s_sewer ? 0 : WORLD * WORLD) + (int)py * WORLD + (int)px]);
          if (dark) colour = s_hollow ? mix(colour, 0x808090, UNLIT) : mix(colour, 0, BEHIND);
          job->picture[y][i] = mix(colour, v.haze, c < 0 ? 256 : far);
          job->depth[y][i] = at + FLOOR_BACK;
          if (g_opt.lights) job->surface[y][i] = step_up ? LIGHT_STEP : LIGHT_ROAD;
        }
        low = row;
      }
      last_x = patch_x, last_y = patch_y, last_h = h;
      // On to where the ground is a row further up, if it is flat; faster where it is still
      // below the picture, and never more than half a patch.
      const float step = z * z / ((v.h - h < 8 ? 8 : v.h - h) * v.focal);
      // Sample the climb finely enough that it never looks like a succession
      // of vertical steps when seen from the foot of the ramp.
      const float stride = ramp || pier || ((s_circuit || s_streets || s_chain) && h > 0) || (s_sewer_rise && h > 0 && h < s_sewer_rise) || (s_base && h >= 0) ||
                           (s_island && px >= 1792 && px < 1920 && py >= 416 && py < 1376) ? 1.0f : k_stride;
      z += step > stride ? stride : row > bottom ? k_skip : step < 0.25f ? 0.25f : step;
    }
  }
}

// Roll the world around the optical centre. Nearest-neighbour sampling
// keeps the palette intact. Fit the inverse rectangle inside this player's
// viewport so no edge ever reads sky or road from the other half.
typedef struct { float cosine, sine, scale; } Roll;

static Roll roll_for(float angle, int width, int height) {
  if (fabsf(angle) * width < 1) return (Roll){1, 0, 1};
  float c = cosf(angle), s = sinf(angle);
  float scale = c + fabsf(s) * fmaxf((float)width / height, (float)height / width);
  return (Roll){c / scale, s / scale, scale};
}

static void bank_view(Roll roll, int width, int top, int bottom) {
  // Round the magnitudes towards zero to stay within the fitted rectangle.
  const int c = (int)(roll.cosine * 65536), s = (int)(roll.sine * 65536);
  const int height = bottom - top;
  for (int y = top; y < bottom; y++) {
    const int dy = 2 * (y - top) + 1 - height;
    int u = width * 65536 + (1 - width) * c - dy * s;
    int v = height * 65536 + (1 - width) * s + dy * c;
    for (int x = 0; x < width; x++, u += 2 * c, v += 2 * s)
      p_depth->rolled[y][x] = s_view[top + (v >> 17)][u >> 17];
  }
}

static float sample_eye(float now, float was) { return now - (now - was) * s_back; }

// Seen along the line from this eye to the bike, including any sideways
// movement to clear a wall. Zero means the rider is facing straight away.
static float relative_heading(const View *v, const Rider *r) {
  return (r->facing - AHEAD) * (TURN / 256) - atan2f(r->y - v->y, r->x - v->x);
}

static void view(int p, int width, int top, int bottom, bool half, int style) {
  const int me = own(p);
  const Lens base = half ? k_half : k_whole;
  Eye *now = &s_eye[p];
  const Eye *was = &s_eye_before[p];
  if (!now->set) return;
  const float motion = g_opt.camera_motion * 0.01f;
  const float bank = motion * sample_eye(now->bank, was->bank);
  const Roll roll = roll_for(bank * (half ? 0.018f : 0.034f), width, bottom - top);
  const float widen = motion * sample_eye(now->widen, was->widen);
  Lens adjusted = base;
  adjusted.back *= 1 + g_opt.camera_distance * 0.01f;
  adjusted.up *= 1 + g_opt.camera_height * 0.01f;
  adjusted.focal /= (1 + g_opt.camera_fov * 0.01f) * (1 + widen);
  // Keep the wheels at the same height as the lens changes, leaving room
  // for suspension travel. Widen before rolling to avoid zooming in on bends.
  const float offset = base.up * base.focal / base.back - adjusted.up * adjusted.focal / adjusted.back;
  const float centre = (bottom - top) * 0.5f;
  adjusted.horizon = (int)roundf(fmaxf(8, centre + (base.horizon + offset - centre) / roll.scale));
  adjusted.focal /= roll.scale;
  const Lens *lens = &adjusted;
  float a = now->a - around(now->a - was->a) * s_back;
  View v = {0};
  v.fx = cosf(a), v.fy = sinf(a), v.rx = -v.fy, v.ry = v.fx;
  v.x = now->x - (now->x - was->x) * s_back - lens->back * v.fx;
  v.y = now->y - (now->y - was->y) * s_back - lens->back * v.fy;
  const float follow_h = sample_eye(now->h, was->h);
  v.h = follow_h + motion * (sample_eye(now->sprung, was->sprung) - follow_h) + lens->up;
  v.back = lens->back, v.up = lens->up, v.focal = lens->focal, v.half = width * 0.5f, v.top = top, v.bottom = bottom, v.width = width, v.horizon = top + lens->horizon;
  v.haze = k_sky[style][1];
  float to_x = 0, to_y = 0;
  const float at_x = v.x + lens->back * v.fx, at_y = v.y + lens->back * v.fy; // its rider
  static const int k_clear[] = {CLEAR_OF_WALL, CLEAR_AT_LEAST, CLEAR_LAST};
  int best = -1;
  // Clearance advances on game ticks too. Sampling a display frame must
  // not move the camera a second time or affect the next rider drawing.
  const bool continuous = was->clearance_frame + 1 == g.frame;
  bool clear_behind = !s_walled || s_back != 0;
  float turn = 0;
  for (int n = 0; !clear_behind && best < 0 && n < 3; n++) {
    const int clear = k_clear[n];
    // No place behind its rider but right at a wall: it stands in a corner, or backs into
    // one. Round the rider first, as little as it takes, and to the side the camera is on
    // already if that will do: a wall that close fills half the picture.
    for (int room = 0; n == 2 && room < 2 && turn == 0; room++) // with all the room there is, if that can be had
      for (int k = 1; k <= ROUND_MOST && turn == 0; k++)
        for (int m = 0; m < 2 && turn == 0; m++) {
          const float by = ((was->turn < 0) == (m == 0) ? -k : k) * k_round, x = at_x - lens->back * cosf(a + by), y = at_y - lens->back * sinf(a + by);
          if (roomy(x, y, k_clear[room]) && in_sight(x, y, at_x, at_y)) turn = by;
        }
    if (turn != 0) break;
    if (roomy(v.x, v.y, clear) && in_sight(v.x, v.y, at_x, at_y)) { clear_behind = true; break; }
    for (int dy = -CAMERA_REACH; dy <= CAMERA_REACH; dy += CAMERA_STEP)
      for (int dx = -CAMERA_REACH; dx <= CAMERA_REACH; dx += CAMERA_STEP) {
        const float x = v.x + dx, y = v.y + dy;
        if ((best >= 0 && dx * dx + dy * dy >= best) || (x - at_x) * v.fx + (y - at_y) * v.fy > -lens->back * k_closest) continue;
        if (roomy(x, y, clear) && in_sight(x, y, at_x, at_y)) best = dx * dx + dy * dy, to_x = (float)dx, to_y = (float)dy;
      }
    for (float nearer = CAMERA_STEP; best < 0 && nearer <= lens->back * (1 - k_closest); nearer += CAMERA_STEP)
      if (roomy(v.x + nearer * v.fx, v.y + nearer * v.fy, clear) && in_sight(v.x + nearer * v.fx, v.y + nearer * v.fy, at_x, at_y)) best = 0, to_x = nearer * v.fx, to_y = nearer * v.fy;
  }
  if (s_back == 0) {
    now->clearance_frame = g.frame;
    now->turn = turn;
    now->aside_x = to_x;
    now->aside_y = to_y;
    if (continuous && s_walled) {
      now->turn = was->turn + (turn - was->turn) * k_slide;
      if (fabsf(to_x - was->aside_x) + fabsf(to_y - was->aside_y) <= 2 * CAMERA_REACH) {
        const float slide = roomy(v.x + was->aside_x, v.y + was->aside_y, CLEAR_AT_LEAST) ? k_slide : k_hurry;
        now->aside_x = was->aside_x + (to_x - was->aside_x) * slide;
        now->aside_y = was->aside_y + (to_y - was->aside_y) * slide;
      }
    }
  }
  const Eye *prev = continuous ? was : now;
  const float offset_angle = sample_eye(now->turn, prev->turn);
  if (fabsf(offset_angle) > 0.001f) {
    a += offset_angle;
    v.fx = cosf(a), v.fy = sinf(a), v.rx = -v.fy, v.ry = v.fx;
    v.x = at_x - lens->back * v.fx, v.y = at_y - lens->back * v.fy;
  }
  const float aside_x = sample_eye(now->aside_x, prev->aside_x), aside_y = sample_eye(now->aside_y, prev->aside_y);
  v.x += aside_x, v.y += aside_y;
  v.back -= aside_x * v.fx + aside_y * v.fy;
  v.lean = -(aside_x * v.rx + aside_y * v.ry);
  // The elbow before the first current is only six patches wide.
  // When the easing arc clips the inside wall, shorten this frame's
  // sightline just enough to clear it without snapping to a new angle.
  if ((s_spike_walls || s_black || s_king) && !roomy(v.x, v.y, CLEAR_LAST)) {
    const float dx = (at_x - v.x) / 32, dy = (at_y - v.y) / 32;
    for (int i = 0; i < 16 && v.back > k_close + CAMERA_STEP; i++) {
      v.x += dx, v.y += dy;
      v.back -= dx * v.fx + dy * v.fy;
      v.lean -= dx * v.rx + dy * v.ry;
      if (roomy(v.x, v.y, CLEAR_LAST)) break;
    }
  }
  const bool high_base = s_fans || s_jupiter;
  if (high_base) {
    // Sample both sides to ease the lens away from the rail.
    // Allow extra clearance for the long descent on Jupiter.
    if (s_back == 0) {
      const int span = s_wide_base ? 48 : 32;
      float rail = 0;
      for (int d = 1; d <= span; d++) {
        rail += room((int)(v.x - d * v.rx), (int)(v.y - d * v.ry));
        rail -= room((int)(v.x + d * v.rx), (int)(v.y + d * v.ry));
      }
      // Crossing one corner of the height grid can briefly put an entire
      // rail on the other side. Only move as far as both samples support.
      const float low = fminf(rail, was->rail_sample), high_side = fmaxf(rail, was->rail_sample);
      now->rail_sample = rail;
      now->rail = continuous ? fmaxf(low, fminf(was->rail, high_side)) : rail;
    }
    v.lean += sample_eye(now->rail, prev->rail);
    // Follow a fall from the open side of the gap, clear of the girder.
    const int lip = s_mars ? 160 : s_saturn ? 128 : s_venus ? VENUS_LOW : 96;
    if (s_fans && high(at_x, at_y) < 0) v.lean *= fmaxf(-1, fminf(1, (v.h - v.up - lip + 16) / 16));
    v.x -= v.lean * v.rx;
    v.y -= v.lean * v.ry;
  }
  if (s_sewer || (high_base && v.lean != 0)) {
    // In a tight elbow the camera can be forced sideways and forward
    // together. Aim back towards the rider and widen the field of view
    // in proportion to the lost distance, keeping both wheels in frame.
    a += atan2f(v.lean, v.back) * 0.75f;
    v.fx = cosf(a), v.fy = sinf(a), v.rx = -v.fy, v.ry = v.fx;
    v.back = (at_x - v.x) * v.fx + (at_y - v.y) * v.fy;
    v.lean = (at_x - v.x) * v.rx + (at_y - v.y) * v.ry;
    v.focal *= fminf(1, v.back / lens->back);
  }
  if (s_sewer) {
    // Across the Drain has a higher vault over the jumps, but the
    // water stays level. Keep the landing and the bike's shadow in view.
    if (s_king) {
      const float floor = high(v.x, v.y);
      v.h = fminf(v.h, labyrinth_roof(v.x, v.y, floor) + ARCH_H - 8);
      v.h = fmaxf(v.h, floor + 8);
    } else if (s_sewer_rise && !s_across) {
      // The bike gets airborne on the descent. Follow the grade down
      // so the low roof doesn't fill the view, and keep the shorter
      // split-screen camera clear of the crest behind the bike.
      const float floor = high(v.x, v.y);
      // Stay above the lip while the bike drops and the claw descends.
      // Following the bike below the ledge puts the lens inside the floor.
      if (s_black && black_shaft(at_x, at_y + PATCH)) v.h = fmaxf(v.h, FALL_H + lens->up - 12);
      else v.h = fminf(v.h, high(at_x, at_y) + lens->up + 4);
      v.h = fmaxf(floor + 8, fminf(v.h, floor + ARCH_H - 8));
    } else v.h = fminf(v.h, ARCH_H - 8);
  }
  Rider rider[RIDERS];
  for (int k = 0; k < RIDERS; k++) rider[k] = between(k);
  // The bike pose belongs to the game tick. Choosing a new drawing for
  // each interpolated eye angle can alternate two silhouettes every frame.
  // Keep the last direction until two heading units past a sector boundary.
  if (s_back == 0) {
    const float relative = relative_heading(&v, &rider[me]);
    const float error = fabsf(around(relative - was->way * (TURN / WAYS)));
    now->candidate = error > 10 * (TURN / 256) ? (int)roundf(relative * (WAYS / TURN)) & (WAYS - 1) : was->way;
    // Both clearance corrections and skids can cross a drawing boundary
    // and come straight back. Confirm small changes for one tick, never delay a spin.
    const bool confirm = continuous && error < 1.5f * (TURN / WAYS) &&
                         (rider[me].action == GROUND || rider[me].action == AIR);
    now->way = confirm && now->candidate != was->candidate ? was->way : now->candidate;
  }
  if (rider[me].z > s_between + CLEAR) s_above[p] = true;
  if (rider[me].z < s_between - CLEAR) s_above[p] = false;
  // Camera easing and deck changes must also run on the undisplayed tick.
  if (g_opt.defer_chase) return;
  s_high = s_two && s_above[p] ? s_upper : s_low;
  v.heights = s_high;
  v.palette = s_rgb;
  v.first_city = ram16(COURSE) == 0;

  // The sky is as far as can be: each column of the view has the column of the ring it
  // looks at, each row the row as high over the horizon as it is in a whole view.
  static PER_VIEW u16 round[MAX_W];
  for (int x = 0; x < width; x++) {
    const float at = (a + atanf((x + 0.5f - v.half) / v.focal)) * (SKY_W / TURN);
    round[x] = (u16)(((int)floorf(at) % SKY_W + SKY_W) % SKY_W);
  }
  const u32 horizon = s_moon ? lights_horizon(v.haze) : v.haze;
  for (int y = top; y < bottom; y++) {
    if (g_opt.lights) memset(s_surface[y], 0, width * sizeof(u16));
    if (s_sewer && !s_sewer_rise && y < v.horizon) {
      sewer_ceiling(&v, y);
      continue;
    }
    const int up = y >= v.horizon ? -1 : (int)((float)(v.horizon - 1 - y) * k_whole.focal / v.focal);
    const u32 *sky = up < 0 || s_sewer_rise ? NULL : s_sky[up < SKY_H ? up : SKY_H - 1];
    for (int x = 0; x < width; x++) s_view[y][x] = sky ? sky[round[x]] : horizon, s_depth[y][x] = 1e9f;
  }
  const bool first_city = v.first_city;
  const ShortJump *landed = (s_chain || s_storm || s_silent || s_flat_city) ?
                            short_landing(rider[me].x, rider[me].y, v.x, v.y, rider[me].z) : NULL;
  const bool past_grate = s_mercury && rider[me].z < 64 && rider[me].x >= 768 && v.x < 768 &&
                          rider[me].y >= 128 && rider[me].y < 256;
  const GroundPass pass = {
    &v, &rider[me], landed, g_opt.lights && s_sea ? lights_swell() : NULL,
    high_base, past_grate, s_fans && high(at_x, at_y) < 0, s_view, s_depth, s_surface
  };
  crew_split(width, 16, draw_ground, &pass);

  // The shadow of each rider on the ground below it.
  for (int k = 0; k < RIDERS; k++) {
    if (!rider[k].on) continue;
    const float dx = rider[k].x - v.x, dy = rider[k].y - v.y, z = dx * v.fx + dy * v.fy, h = high(rider[k].x, rider[k].y);
    if (z < k_close || z > k_far || h > rider[k].z + 4) continue;
    const float across = dx * v.rx + dy * v.ry;
    const float scale = v.focal / z, mx = v.half + across * scale, my = v.horizon + (v.h - h) * scale;
    const float angle = (rider[k].facing - AHEAD) * (TURN / 256) - a;
    const float forward = cosf(angle), side = sinf(angle);
    // Airborne riders cast a softer, wider shadow as the gap opens.
    const float lift = g_opt.lights ? fminf(1, fmaxf(0, (rider[k].z - h) / 80)) : 0;
    const float spread = g_opt.lights ? 1.18f + 0.30f * lift : 1;
    const float length = SHADOW_LONG * spread;
    const float bound = length * v.focal / (z - length);
    const float wide_by = bound * (1 + fabsf(across) / z), high_by = bound * (v.h - h) / z;
    if (high_by <= 0) continue;
    // Test the actual ground point, so the shadow runs under both wheels
    // and turns with the bike, including when it skids sideways.
    const int left = (int)fmaxf(0, mx - wide_by), right = (int)fminf(width - 1, mx + wide_by);
    for (int y = (int)fmaxf(top, my - high_by); y <= (int)fminf(bottom - 1, my + high_by); y++)
      for (int x = left; x <= right; x++) {
        const float at = s_depth[y][x] - FLOOR_BACK, along = at - z;
        if (fabsf(along) > length) continue;
        const float off = (x + 0.5f - v.half) * at / v.focal - across;
        const float ex = (off * forward - along * side) / SHADOW_ROUND, ey = (along * forward + off * side) / SHADOW_LONG;
        const float d = ex * ex + ey * ey;
        if (g_opt.lights) {
          const float edge = fminf(1, (spread * spread - d) / (1 + lift));
          if (edge > 0) s_view[y][x] = mix(s_view[y][x], 0, (int)((122 - lift * 78) * edge * edge * (3 - 2 * edge)));
        } else if (d < 1) s_view[y][x] = mix(s_view[y][x], 0, SHADOW);
      }
  }
  if (s_city_bridge) bridge_ceiling(&v);
  if (s_sunset) sunset_ramp_ceiling(&v);
  draw_guardrails(&v);
  if (s_base && !s_mercury) draw_base_pipes(&v);
  if (s_island || s_big_rock || s_whirl || s_circuit) draw_pickets(&v);
  if (s_sewer)
    for (int n = 0; n < s_sewer->arches; n++) draw_arch(&v, &s_sewer->arch[n]);
  // The houses. One that stands between the camera and its rider is left out: its walls
  // would be all the picture shows. The roofs lie flat, each row of the picture one distance away.
  static PER_VIEW bool away[HOUSES + TABLE_RAILS];
  for (int n = 0; n < s_houses; n++) {
    const House *o = &s_house[n];
    const float rx = rider[me].x, ry = rider[me].y, back = v.back + IN_FRONT;
    // At a ramp edge the bike can run right along the inside face.
    // Hide the rail only if the sight line actually enters the box.
    const float margin = (s_two_five || s_crown) && o->h == TABLE_TOP ? -0.5f : BESIDE;
    float in = 0, out = back; // how far behind the rider the line to the camera enters the house, and leaves it
    for (int axis = 0; axis < 2; axis++) {
      const float from = axis ? ry : rx, way = axis ? -v.fy : -v.fx, low = (axis ? o->y0 : o->x0) - margin, top = (axis ? o->y1 : o->x1) + margin;
      if (fabsf(way) < 1e-5f) { if (from < low || from > top) out = -1; continue; }
      const float a = (low - from) / way, b = (top - from) / way;
      if ((a < b ? a : b) > in) in = a < b ? a : b;
      if ((a > b ? a : b) < out) out = a > b ? a : b;
    }
    away[n] = in < out && o->h > rider[me].z + v.up * in / v.back - margin;
    if (s_ino && !away[n]) draw_thatch(&v, o);
    if (away[n] || o->roofless || v.h <= o->h + 1) continue;
    const u8 *roof = s_pixels_up + o->roof;
    const int wide = o->x1 - o->x0;
    float nearest = 1e9f, farthest = -1e9f;
    for (int k = 0; k < 4; k++) {
      const float z = ((k & 1 ? o->x1 : o->x0) - v.x) * v.fx + ((k & 2 ? o->y1 : o->y0) - v.y) * v.fy;
      if (z < nearest) nearest = z;
      if (z > farthest) farthest = z;
    }
    if (farthest < k_near || nearest > k_far) continue;
    const float drop = (v.h - o->h) * v.focal;
    int y0 = (int)floorf(v.horizon + drop / farthest), y1 = nearest < k_near ? bottom - 1 : (int)ceilf(v.horizon + drop / nearest);
    if (y0 < top) y0 = top;
    if (y1 >= bottom) y1 = bottom - 1;
    for (int y = y0; y <= y1; y++) {
      const float z = drop / (y + 0.5f - v.horizon), by = z / v.focal;
      if (y + 0.5f <= v.horizon || z < k_near || z > k_far) continue;
      const float sx = by * v.rx, sy = by * v.ry, ox = v.x + z * v.fx - (v.half - 0.5f) * sx, oy = v.y + z * v.fy - (v.half - 0.5f) * sy;
      float from = 0, to = (float)width;
      for (int axis = 0; axis < 2; axis++) { // the columns of this row that look at the roof
        const float at = axis ? oy : ox, step = axis ? sy : sx, low = axis ? o->y0 : o->x0, high_end = axis ? o->y1 : o->x1;
        if (fabsf(step) < 1e-6f) { if (at < low || at >= high_end) to = -1; continue; }
        const float a = (low - at) / step, b = (high_end - at) / step;
        if ((a < b ? a : b) > from) from = a < b ? a : b;
        if ((a > b ? a : b) < to) to = a > b ? a : b;
      }
      const int part = hazy(z);
      for (int x = (int)ceilf(from); x < to && x < width; x++) {
        if (z >= s_depth[y][x]) continue;
        const int tx = (int)(ox + x * sx) - o->x0, ty = (int)(oy + x * sy) - o->y0;
        if (tx < 0 || ty < 0 || tx >= wide || ty >= o->y1 - o->y0) continue;
        if (g_opt.lights) s_surface[y][x] = 0;
        s_view[y][x] = mix(s_rgb[roof[ty * wide + tx]], v.haze, part);
        s_depth[y][x] = z;
      }
    }
  }
  // What stands: a strip of the screen for each run, from its foot to the next one's.
  const float wide = v.half / v.focal;
  for (int c = 0; c < PLOTS * PLOTS; c++) {
    if (s_plot[c] == s_plot[c + 1]) continue;
    const float mx = (c % PLOTS + 0.5f) * PLOT - v.x, my = (c / PLOTS + 0.5f) * PLOT - v.y, mz = mx * v.fx + my * v.fy, ml = mx * v.rx + my * v.ry;
    const bool rim = c % PLOTS == 0 || c % PLOTS == PLOTS - 1 || c / PLOTS == 0 || c / PLOTS == PLOTS - 1; // it keeps what stands beyond it, too
    if (!rim && (mz < -PLOT || mz > k_far + PLOT || fabsf(ml) > (mz + PLOT) * wide + 2 * PLOT)) continue;
    for (int i = s_plot[c]; i < s_plot[c + 1]; i++) {
      const Run *r = &s_run[i];
      if (past_grate && r->built && r->x >= 576 && r->x < 768 && r->y >= 128 && r->y <= 256) continue;
      const float ax = r->x - v.x, ay = r->y - v.y, bx = ax + r->dx, by = ay + r->dy; // the foot, and the next one
      float za = ax * v.fx + ay * v.fy, zb = r->turns ? za : bx * v.fx + by * v.fy;
      if (za < k_near || zb < k_near || (za > k_far && zb > k_far)) continue;
      const float foot = ax * v.rx + ay * v.ry - v.lean * za / v.back;
      const float beside = fabsf(foot + (r->turns ? r->dx : 0));
      // When looking back towards the bike from inside the rails,
      // keep the rail on the far side of the rider continuous.
      const bool outside = high_base && r->built && foot * v.lean > 0;
      // A thing that turns goes as a whole if its foot is in the way: not its post alone, with the arm left in the air.
      if (r->of ? away[r->of - 1] : !outside && !r->low && !r->side && za < v.back - k_before && (beside < k_window || (r->turns && fabsf(foot) < k_window))) continue;
      if (r->deck && s_two && s_above[p]) continue;
      float xa, xb;
      if (r->turns) {
        // Its arm runs one way of the track, and so is as long as that way looks from here,
        // and on the other side of the post when seen from the other side.
        float side = r->dx, wide = 1;
        if (r->way && (side < -(float)r->stem || side >= (float)r->stem)) {
          const float along = r->way == 1 ? v.rx : v.ry, post = side < 0 ? -(float)r->stem : (float)r->stem;
          side = (along < 0 ? -post : post) + (side - post) * along, wide = along; // from the other side it begins at the other side of the post
        }
        xa = v.half + (ax * v.rx + ay * v.ry + side) * v.focal / za, xb = xa + wide * v.focal / za;
      }
      else xa = v.half + (ax * v.rx + ay * v.ry) * v.focal / za, xb = v.half + (bx * v.rx + by * v.ry) * v.focal / zb;
      const bool behind = !r->turns && ax * r->dy - ay * r->dx < 0, back = behind && !r->built && !r->low && r->rows >= FENCE; // a fence is the same from both sides, as the game draws it
      if (r->side && (r->side == BACK) != behind) continue;
      // A wall of the fortress, cut: all of it from behind, and less and less beside the line to
      // the rider if the rider is behind it. Not one the rider is in front of, however near:
      // which side that is goes by the way the wall runs, not by each column's own, as a rider
      // at the wall is on both sides of columns that lean a hair one way and the other.
      int rows = r->rows;
      if (r->low && r->low < rows) {
        if (behind) rows = r->low;
        else if (!s_sewer && za < v.back - k_before && (fabsf(r->dy) > fabsf(r->dx) ? (r->x - rider[me].x) * r->dy : (rider[me].y - r->y) * r->dx) < -k_touch) { // as wide as its rider looks from the camera
          const float off = beside * v.back / za;
          if (off < k_rider + k_taper) rows = off < k_rider ? r->low : r->low + (int)((rows - r->low) * (off - k_rider) / k_taper);
        }
      }
      const int coping = rows < r->rows ? (r->low < rows ? r->low : rows) : 0, lost = r->rows - rows;
      const bool flipped = xa > xb;
      if (flipped) { float t = xa; xa = xb, xb = t; t = za, za = zb, zb = t; }
      int x0 = (int)floorf(xa + 0.5f), x1 = (int)floorf(xb + 0.5f);
      if (x1 <= x0) x1 = x0 + 1;
      if (x1 <= 0 || x0 >= width) continue;
      if (x0 < 0) x0 = 0;
      if (x1 > width) x1 = width;
      const u8 *column = pixels_of(r, v.x, v.y);
      const bool large = !lost && v.focal >= k_large * (za < zb ? za : zb) && (r->last || r->next);
      const Run *left = large && r->last ? &s_run[r->last - 1] : NULL, *right = large && r->next ? &s_run[r->next - 1] : NULL;
      if (flipped) { const Run *t = left; left = right, right = t; }
      const u8 *of_left = left ? pixels_of(left, v.x, v.y) : NULL, *of_right = right ? pixels_of(right, v.x, v.y) : NULL;
      const int up_left = left ? (int)lroundf(r->h - left->h) : 0, up_right = right ? (int)lroundf(r->h - right->h) : 0;
      // The mast at Jupiter's lower hairpin crosses the line of sight.
      // Fade the entire gantry at its mast's depth so the arm stays attached.
      const bool gantry = s_wide_base && r->side;
      const float mast = gantry ? ax * v.fx + ay * v.fy - sign_offset(r->dx != 0, r->column) * (r->dx ? v.fx : v.fy) : 0;
      for (int x = x0; x < x1; x++) {
        float t = xb - xa > 0.01f ? (x + 0.5f - xa) / (xb - xa) : 0;
        const bool to_left = t < 0.5f;
        const float z = za + (t < 0 ? 0 : t > 1 ? 1 : t) * (zb - za), scale = v.focal / z;
        const float yb = v.horizon + (v.h - r->h) * scale, yt = yb - rows * scale;
        int y0 = (int)ceilf(yt - 0.5f), y1 = (int)floorf(yb - 0.5f);
        if (y1 < y0) y0 = y1 = (int)floorf((yt + yb) * 0.5f);
        if (y0 < top) y0 = top;
        if (y1 >= bottom) y1 = bottom - 1;
        // Keep the low side rails opaque all the way to the lens.
        const bool overhead = r->side && !s_circuit && (!s_base || gantry);
        const bool rail = s_base && r->built && !r->side;
        const bool palm = (s_island || s_big_rock || s_whirl) && r->turns && r->rows == 112;
        const float full = palm ? 96 : overhead ? k_sign_full : k_full;
        const float gone = palm ? 68 : overhead ? k_sign_gone : k_gone;
        const float distance = gantry ? mast : z;
        const int part = hazy(z), solid = s_walled || rail || distance >= full ? 16 : (int)((distance - gone) * 16 / (full - gone));
        if (solid <= 0) continue;
        for (int y = y0; y <= y1; y++) {
          if (z >= s_depth[y][x] || k_mesh[y & 3][x & 3] >= solid) continue;
          const float rise = (yb - (y + 0.5f)) / scale;
          int up = (int)rise;
          up = up < 0 ? 0 : up >= rows ? rows - 1 : up;
          if (up >= rows - coping) up += lost;
          u8 pixel = column[up];
          if (large) {
            const int to = rise - (float)up >= 0.5f ? up + 1 : up - 1, from = 2 * up - to; // the row this corner of the pixel is at, and the one across
            const u8 above = to < 0 ? pixel : to >= rows ? 0 : column[to], across = from < 0 ? pixel : from >= rows ? 0 : column[from];
#define OF(run, pixels, k) (!(run) ? pixel : (k) < 0 || (k) >= (run)->rows ? 0 : (pixels)[k])
            const u8 near_side = to_left ? OF(left, of_left, up + up_left) : OF(right, of_right, up + up_right);
            const u8 far_side = to_left ? OF(right, of_right, up + up_right) : OF(left, of_left, up + up_left);
#undef OF
            if (one_colour(near_side, above) && !one_colour(near_side, across) && !one_colour(above, far_side)) pixel = above;
          }
          if (!pixel) continue; // a rail is not a wall
          u32 colour = s_rgb[pixel];
          if (back) colour = mix(colour, 0, BEHIND);
          else if (r->shade) colour = mix(colour, 0, r->shade);
          // Above the lamp line, fade the upper courses into the vault.
          if (s_king && up >= ARCH_H) colour = mix(colour, 0, 60 + up - ARCH_H);
          if (g_opt.lights) s_surface[y][x] = wall_light(style, r, up, column, pixel);
          s_view[y][x] = mix(colour, v.haze, part);
          s_depth[y][x] = z;
        }
      }
    }
  }
  // The reach that keeps wheels out of a wall must not let a more distant rider
  // paint over a nearer one. Draw the farthest first, breaking ties in favour
  // of the rider whose camera this is.
  int order[RIDERS], count = 0;
  float depth[RIDERS];
  for (int k = 0; k < RIDERS; k++) {
    if (!rider[k].on) continue;
    depth[k] = (rider[k].x - v.x) * v.fx + (rider[k].y - v.y) * v.fy;
    int i = count++;
    while (i && (depth[k] > depth[order[i - 1]] || (depth[k] == depth[order[i - 1]] && order[i - 1] == me))) {
      order[i] = order[i - 1];
      i--;
    }
    order[i] = k;
  }
  // Choose the drawing along the line from the eye to each bike. At the edges
  // of a wide view a bike pointing straight ahead shows part of its side.
  static PER_VIEW u8 can[CAN_H][CAN_W];
  int tall[RIDERS] = {0}; // how high above the road its drawing ends
  for (int n = 0; n < count; n++) {
    const int k = order[n];
    bool mirrored = rider[k].mirrored;
    const int way = k == me ? now->way : (int)floorf(relative_heading(&v, &rider[k]) * (WAYS / TURN) + 0.5f);
    const int seen = (FROM_BEHIND + way) & (WAYS - 1);
    u16 pose = turned(rider[k].pose, &mirrored, seen - (rider[k].facing >> 4));
    if (!draw(can, pose, mirrored, k)) continue;
    for (int i = 0; i < CAN_H * CAN_W; i++)
      if (can[0][i]) can[0][i] = (u8)(128 + k * 16 + can[0][i]);
    // At the edge the side of the bike is visible. Allow its full
    // length in front of the adjacent rail, as for the rear tyre.
    // At Saturn's tight return the lens crosses the outside pipe
    // while the bike is still grazing its brackets.
    const float reach = high_base && k == me && v.lean != 0 ? (s_saturn || s_mars ? PIECE : 2 * SHADOW_LONG) : k_reach;
    billboard(&v, can[0], CAN_W, CAN_W, CAN_H, AX, AY, rider[k].x, rider[k].y, rider[k].z, reach, false);
    int blank = 0;
    while (blank < AY * CAN_W && !can[0][blank]) blank++;
    tall[k] = AY - blank / CAN_W;
  }
  if (s_sewer) sewer_bats(&v);
  const bool crane = (s_fans || s_spike_walls || s_black || s_king) && recovery_cranes(&v, rider);
  things(&v, crane);
  if (g_opt.lights) {
    const LightCamera camera = {v.x, v.y, v.h, v.fx, v.fy, v.focal, FLOOR_BACK, width, top, bottom, v.horizon};
    LightPoint at[RIDERS];
    for (int k = 0; k < RIDERS; k++) at[k] = (LightPoint){rider[k].x, rider[k].y, rider[k].z};
    lights_chase(&camera, s_view, s_depth, s_surface, at, s_posts, s_lamps);
  }
  hands(&v, rider, tall);
  u32 (*picture)[MAX_W] = s_view;
  if (roll.sine != 0) {
    bank_view(roll, width, top, bottom);
    picture = p_depth->rolled;
  }
  if (first_city || s_streets || s_island || s_chain || s_sewer || s_circuit || s_base) turn_signal(&v, p, picture);
  // The direction hand and the original panel always stay level.
  for (int y = top; y < bottom; y++)
    for (int x = 0; x < width; x++) {
      const u16 tag = g_light_tag[y][x];
      const int layer = tag >> 8 & 7;
      if (tag == LIGHT_NONE || (layer != 2 && layer != LIGHT_PANEL)) g_fb[y][x] = picture[y][x];
    }
  s_high = s_low;
}

bool chase_apply(int width, int height) {
  int step = ram16(STEP);
  if (!wide_scene() || ram16(GAME) != RACING || step < FIRST_STEP || step > LAST_STEP || (g.bgmode & 7) != 1) return false;
  u64 from = signature();
  int style = ram16(COURSE) / PER_STYLE;
  if (style < 0 || style > STYLES) style = STYLES;
  const bool split = wide_split();
  // The track is kept once for the views of all players, who are on the same one: the first
  // who finds it out of date makes it, while nobody else looks at it.
  const bool night = g_opt.lights && g_opt.night;
#define UP_TO_DATE (s_made && from == s_made_from && s_sky_of == style && s_moon == night)
  for (crew_read(); !UP_TO_DATE; crew_read()) {
    crew_read_done();
    crew_write();
    if (!s_made || from != s_made_from) {
      s_made = make();
      if (s_made) find_posts(style);
      s_made_from = from;
      s_makes++;
      find_pixels();
      find_lists();
    }
    if (s_sky_of != style || s_moon != night) sky_paint(style, night);
    const bool made = s_made;
    crew_write_done();
    if (!made) return false;
  }
#undef UP_TO_DATE
  if (!s_eye[0].set || (split && !s_eye[1].set)) { crew_read_done(); return false; } // no camera yet: the game's own picture
  s_high = s_low;
  s_back = g_light_back;
  static PER_VIEW u8 lut[16][32];
  if (!lut[15][31])
    for (int b = 0; b < 16; b++) for (int c = 0; c < 32; c++) lut[b][c] = (u8)(((c << 3 | c >> 2) * b + 7) / 15);
  const u8 *l = lut[g.inidisp & 15];
  for (int i = 0; i < 256; i++) s_rgb[i] = (u32)l[g.cgram[i] & 31] << 16 | (u32)l[g.cgram[i] >> 5 & 31] << 8 | l[g.cgram[i] >> 10 & 31];
  for (int p = 0; p < (split ? 2 : 1); p++) view(p, width, p ? height / 2 : 0, split && !p ? height / 2 : height, split, style);
  crew_read_done();
  return true;
}

int chase_makes(void) { return s_makes; }
void chase_make_room(void) { MAKE_ROOM(p_view); MAKE_ROOM(p_depth); MAKE_ROOM(p_surface); }
