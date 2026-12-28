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
enum { RIDERS = 6, BODY = 0x700, RECORD = 0x50, POSE = 0x00, AT = 0x08, HEIGHT = 0x14, ACT = 0x24, FACING = 0x26, LIFT = 0x4e };
enum { AHEAD = 8, SUNK = 3, MIRRORED = 0x40, JUMP = 48, FLOATS = 3 };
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

static inline float high(float x, float y) {
  if (x < 0 || y < 0 || x >= WORLD || y >= WORLD) return 0;
  return s_high[(int)y * WORLD + (int)x] * 0.5f;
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
  // One patch far above all that is around it is no ground, it is in the way: the trunk of a
  // palm. What it is stands in the picture, on ground as high as its neighbours.
  memcpy(was, level, sizeof was);
  const bool beach = ram16(COURSE) / PER_STYLE == BEACH;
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
  bool twice = false;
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
typedef struct { s16 x0, y0, x1, y1, h, slid; bool windows_left; u32 left, right, roof; } House; // slid: so far towards the picture's front from where it is drawn // where its walls and its roof are kept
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
      const u16 colour = g.cgram[row[u]]; // the same colour may be at more than one place of the palette
      while (u < PIC_W && row[u] && g.cgram[row[u]] == colour) u++;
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
      if (bit[i].from < bit[j].to && bit[j].from < bit[i].to && g.cgram[bit[i].colour] == g.cgram[bit[j].colour]) of[root(of, i)] = root(of, j);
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
  return (House){(s16)snap((an + 2048 - 2 * h) >> 1), (s16)snap((bm - 2048 + 2 * h + 1) >> 1), (s16)snap((am + 2048 - 2 * h + 1) >> 1), (s16)snap((bn - 2048 + 2 * h) >> 1), (s16)h, 0, false, (u32)f->colour, 0, 0};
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
  for (int i = 0; i < n; i += EVERY) sum += (g.cgram[p[i]] & 31) + (g.cgram[p[i]] >> 5 & 31) + (g.cgram[p[i]] >> 10 & 31);
  return n ? (int)(sum * 8 * EVERY / n) : 0;
}
static bool houses(void) {
  s_houses = 0;
  if (!s_house) s_house = malloc(HOUSES * sizeof *s_house);
  if (!s_house) return false;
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
      o->h = t->h, o->left = t->left, o->right = t->right, o->windows_left = t->windows_left;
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
      const bool plain = (tile_at(0, tx, ty + 1) & (FLIPPED | 0x3ff)) == BOARD, turned = (tile_at(0, tx + SIGN_W - 1, ty + 1) & (FLIPPED | 0x3ff)) == (BOARD | FLIPPED);
      if (plain == turned) continue;
      bool whole = true;
      for (int r = 0; r < SIGN_H && whole; r++)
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
      const int rise = level * (PATCH / 2), rows = SIGN_ROWS + rise;
      const u32 size = (u32)((SIGN_W * 8 + FACE_RIGHT - FACE_LEFT + 1) * rows);
      u8 *to = keep(size);
      if (!to) return false;
      memset(to, 0, size);
      for (int r = 0; r < SIGN_H; r++)
        for (int c = k_sign[r][0] * 8; c < (k_sign[r][1] + 1) * 8; c++)
          for (int k = 0; k < 8; k++) {
            u8 *at = s_up + ((ty + r) * 8 + k) * PIC_W + tx * 8 + (turned ? SIGN_W * 8 - 1 - c : c);
            // the board and its arm run aslant, half a row down with each column; the pipe stands
            const int up = rise + (SIGN_H - r) * 8 + SIGN_UP - 1 - k - (c < SIGN_BEND ? (SIGN_BEND + 1 - c) / 2 : 0);
            if (*at && up >= 0 && up < rows) to[c * rows + up] = *at;
            *at = 0;
          }
      for (int c = PIPE_LEFT; c <= PIPE_RIGHT; c++) // the post is the rail's, and the rail is built: the pipe goes on down to it
        for (int up = rise + SIGN_UP - 1; up >= ON_RAIL; up--) to[c * rows + up] = to[c * rows + up + PIPE_AGAIN];
      for (int c = FACE_LEFT; c <= FACE_RIGHT; c++) { // the same columns with the writing the other way round
        u8 *other = to + (SIGN_W * 8 + c - FACE_LEFT) * rows;
        memcpy(other, to + c * rows, (size_t)rows);
        memcpy(other + rise + FACE_LOW, to + (FACE_LEFT + FACE_RIGHT - c) * rows + rise + FACE_LOW, FACE_TOP - FACE_LOW + 1);
      }
      s_sign[s_signs++] = (Sign){(s16)x, (s16)y, (s16)(level * PATCH), (s16)rows, turned, (u32)(to - s_pixels_up)};
    }
  return true;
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
        const float along = (float)(o->turned ? SIGN_FOOT - 1 - c : c - SIGN_FOOT);
        if (!built(o->turned ? o->x + along : o->x, o->turned ? o->y : o->y + along, (float)(o->h + low), o->turned ? 1 : 0, o->turned ? 0 : 1, pixels + low, rows - low, 0, 0, 0)) return false;
        s_run[s_runs - 1].side = (u8)side;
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
        const bool shown = -(nx - ox) + (ny - oy) > 0; // it looks the picture's way: the picture has what stands on it
        const int steps = abs(ex) > abs(ey) ? abs(ex) : abs(ey);
        for (int i = 0; i < steps; i++) {
          const float x = mx + (float)ex * i / steps, y = my + (float)ey * i / steps;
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
          const bool rail = !s_walled && (!ex || !ey), taken = rail && shown && s_far[!ey][(int)(ey ? x : y) / PATCH][(int)(ey ? y : x)];
          if ((!shown || taken) && s_wall.h && nothing(cx + ox, cy + oy)) { // no rail at a pit
            if (!built(x, y, h, (float)ex / steps, (float)ey / steps, s_pixels_up + s_wall.at + (size_t)wall_at * s_wall.h, s_wall.h, 0, 0, low)) return false;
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

static bool make(void) {
  size_t size = (size_t)PIC_W * PIC_H;
  if (!s_up) s_up = malloc(size), s_ground = malloc(size), s_seen = malloc(size), s_column = malloc(size), s_low = malloc((size_t)WORLD * WORLD * sizeof *s_low);
  s16 *over = calloc(size, sizeof *over); // where the picture shows raised ground: 0 none, else how near it is, s_in_front's way
  if (!s_up || !s_ground || !s_seen || !s_column || !s_low || !over) { free(over); return false; }
  s_high = s_low;
  const int style = ram16(COURSE) / PER_STYLE;
  s_hollow = style == FORTRESS || style == FACTORY, s_hangs = style == FACTORY;
  paint(0, s_up);
  paint(1, s_ground);
  memcpy(s_map, g.wram + MAP, sizeof s_map);
  memset(s_pit, 0, sizeof s_pit);
  if (s_hangs) pits();
  memset(s_water, 0, sizeof s_water);
  s_sea = style == BEACH;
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
        for (int k = 1; k < 256; k++) s_water[k] |= g.cgram[k] == g.cgram[c];
    }
  }
  u8 *raised = survey();
  if (!raised) { free(over); return false; }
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
  if (style == FACTORY && !(towers() && signs())) { free(over); return false; }
  const bool housed = style != CITY || houses(); // the houses first: one may stand in front of a raised road
  for (size_t i = 0; i < size; i++)
    if (s_up[i] && over[i]) s_ground[i] = s_up[i], s_up[i] = 0;
  free(over);
  s_in_front = NULL;
  if (!housed) return false;
  s_open = !s_hollow && style != CITY;
  if (s_hollow) hollow();
  else if (s_open) shows();
  s_wall.h = s_skirt.h = 0;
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
  if (!house_walls()) return false;
  for (int i = 0; i < s_runs; i++) { // what stands beyond the edge of the map is kept by the plot at the edge
    Run *r = &s_run[i];
    int px = r->x < 0 ? 0 : r->x >= WORLD ? PLOTS - 1 : (int)r->x / PLOT, py = r->y < 0 ? 0 : r->y >= WORLD ? PLOTS - 1 : (int)r->y / PLOT;
    r->plot = (u16)(py * PLOTS + px);
  }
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
  if (s_walled) uncover();
  qsort(s_run, s_runs, sizeof *s_run, by_plot);
  for (int c = 0, i = 0; c <= PLOTS * PLOTS; c++) {
    while (i < s_runs && s_run[i].plot < c) i++;
    s_plot[c] = i;
  }
  return in_a_row();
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

typedef struct { bool on, there; float x, y, z; int facing; u16 pose; bool mirrored; } Rider; // on: to be drawn; there: in the race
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

void chase_end_frame(void) {
  for (int k = 0; k < RIDERS; k++) {
    const u8 *body = g.wram + BODY + k * RECORD;
    Rider *r = &s_next[k];
    int act = word(body + ACT);
    r->on = act != 0 && act != SUNK;
    r->there = act != 0; // one that has sunk is not drawn, but the crane carries it and the camera goes along
    r->x = place(body + AT);
    r->y = place(body + AT + 4);
    r->pose = (u16)word(body + POSE);
    r->z = (float)word(body + HEIGHT) + (r->pose >= k_machine[FLOATS] && r->pose < k_machine[FLOATS + 1] ? (float)word(body + LIFT) : 0);
    r->facing = word(body + FACING) & 0xff;
    r->mirrored = body[POSE + 2] & MIRRORED;
  }
}

// ---- the camera ---------------------------------------------------------------------------------
// It stands behind the rider of its player and looks the way the machine does. Not at once:
// it turns after it, and when the machine spins or slides the camera keeps looking where it
// goes.
typedef struct { bool set; float x, y, h, a; } Eye;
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
    *e = (Eye){true, r->x, r->y, r->z, to};
    s_eye_before[p] = *e;
    return;
  }
  if (pace > 1.5f && fabsf(around(to - atan2f(dy, dx))) > k_astray) to = atan2f(dy, dx);
  e->x = r->x, e->y = r->y;
  e->h += (r->z - e->h) * k_rise;
  if (e->h > r->z + k_above) e->h = r->z + k_above; // down a drop no slower than that: the wheels stay in the picture
  e->a = around(e->a + around(to - e->a) * k_follow);
}

void chase_begin_frame(void) {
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
enum { SHADOW_ROUND = 9, SHADOW = 96, BEHIND = 36, FLOOR_BACK = 3, UNLIT = 28, SIDE_ROWS = 8, FENCE = 64 }; // of 256: what a shadow takes, and the side of a wall the picture does not show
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

static PER_VIEW u32 (*p_view)[MAX_H][MAX_W];
#define s_view (*p_view)
static PER_VIEW float (*p_depth)[MAX_H][MAX_W];
#define s_depth (*p_depth)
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
static void sky_paint(int style) {
  static s16 far[SKY_W], near[SKY_W], lamp[SKY_W]; // how high each column of the horizon stands; a light on top of it
  const Sky *o = &k_skies[style];
  const u32 haze = k_sky[style][1], seed = 0x5eed + (u32)style * 7919;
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
        if (h % 23 == 0 && (c & 1) && (row & 1)) colour = mix(colour, 0x2c3458, 120);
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
}

static inline int hazy(float z) { // how much of something so far away is haze, of 256
  float f = (z - k_far * 0.35f) / (k_far * 0.65f);
  return f <= 0 ? 0 : f >= 1 ? 256 : (int)(f * f * 256);
}

typedef struct {
  float x, y, h, fx, fy, rx, ry, focal, half, back, up, lean; // lean: how far to the right of its middle the camera has its rider
  int top, bottom, width, horizon;
  u32 haze;
} View;

// Something flat that stands on the track and faces the camera: a drawing of w by h pixels,
// each a place in the palette and 0 nothing, whose pixel ax, ay is at a point of the track.
// reach: it is in front of what is no more than so much nearer, a wall that it stands at:
// the drawing is as wide as the thing is long, and would stand half in the wall.
static void billboard(const View *v, const u8 *pixels, int stride, int w, int h, int ax, int ay, float wx, float wy, float wz, float reach) {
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
    for (int x = x0; x < x1; x++) {
      int sx = (int)floorf((x + 0.5f - bx) / scale) + ax;
      if (sx < 0 || sx >= w || !pixels[sy * stride + sx] || z - reach >= s_depth[y][x]) continue;
      s_view[y][x] = mix(s_rgb[pixels[sy * stride + sx]], v->haze, part);
      if (z < s_depth[y][x]) s_depth[y][x] = z;
    }
  }
}

static Rider between(int k) { // where a rider is in this picture
  Rider r = s_now[k];
  const Rider *was = &s_before[k];
  float dx = r.x - was->x, dy = r.y - was->y;
  if (was->there && dx * dx + dy * dy < JUMP * JUMP) r.x -= dx * s_back, r.y -= dy * s_back, r.z -= (r.z - was->z) * s_back;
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
    billboard(v, can, HAND_W, HAND_W, HAND_H, HAND_W / 2, HAND_H, rider[k].x, rider[k].y, wz, k_reach);
  }
}

static void things(const View *v) {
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
    if ((i == DRIFTER || i == DRIFTER + 1) && (tile == DRIFT_A || tile == DRIFT_B)) continue;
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
    billboard(v, can, 64, t->w, t->h, (int)(mid - t->x), bottom - t->y, wx, wy, wh, 0);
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
static PER_VIEW float s_aside[2][2], s_turn[2]; // how far the camera has stepped aside of its place behind the rider, and how far round it has gone
static PER_VIEW u64 s_aside_at[2]; // the frame it was last asked for
// Where the camera may be: over the ground, but not in the spikes of a fortress wall, which
// the map has as ground of a kind of its own although they are in the wall.
static bool room(int px, int py) {
  if (px < 0 || py < 0 || !is_ground(px / PATCH, py / PATCH)) return false;
  return !s_walled || (s_map[py / PATCH * GRID + px / PATCH] & 15) != SPIKES;
}
static bool roomy(float x, float y, int clear) {
  for (int k = 0; k < 9; k++)
    if (!room((int)(x + (k % 3 - 1) * clear), (int)(y + (k / 3 - 1) * clear))) return false;
  return true;
}
static bool in_sight(float x, float y, float rx, float ry) { // nothing but ground between
  const float far = hypotf(rx - x, ry - y);
  for (float d = 0; d < far; d += SIGHT_STEP)
    if (!room((int)(x + (rx - x) * d / far), (int)(y + (ry - y) * d / far))) return false;
  return true;
}
// The side of a step that the picture does not show is given what its other side shows: the
// far end of the same block of ground, which does look the picture's way. From a place just
// inside the block, on along x or y until the ground drops; where that is, how high the
// block is there and how high what lies below it. False: no end near, or no drop.
static bool other_side(float px, float py, bool along_y, float *qx, float *qy, float *crest, float *below) {
  for (int k = 1; k <= BLOCK; k++) { // at each edge of a patch: a slope is no drop
    const float edge = along_y ? (float)(((int)py >> 4) + k) * PATCH : (float)(((int)px >> 4) - k + 1) * PATCH;
    const float x = along_y ? px : edge + 0.5f, y = along_y ? edge - 0.5f : py; // the last of the block
    if (x < 1 || y >= WORLD - 1) return false;
    const float inside = high(x, y), outside = along_y ? high(x, y + 1) : high(x - 1, y);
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
static int floor_at(float x, float y, float h) {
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
      if (fabsf(high(x + by * 0.5f, y + by * 0.5f) - h) > 1 || !known(x + by * 0.5f, y + by * 0.5f, u + by, w, h, &c)) continue;
      return fabsf(high(x + by, y + by) - h) <= 1 && known(x + by, y + by, u + 2 * by, w, h, &further) ? further : c;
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
    const float px = v->x + at * dx, py = v->y + at * dy, up = v->h - fall * at, h = high(px, py);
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
      c = up > base ? ground(u, w - h) : water;
      *colour = mix(c > 0 ? s_rgb[c] : v->haze, 0, SHADE);
    } else {
      bool gap = false;
      const bool side = up < h - 1.5f && h > before + 1.5f;
      if (side) { // the side of what comes next: as the picture has it, if it looks the picture's way
        c = hidden ? 0 : standing(u, w - up);
        if (c <= 0 && !hidden) c = ground(u, w - up), gap = c > 0 && s_water[c];
        if (c <= 0) c = s_side;
      } else { // the ground: where the line of sight comes down on it, which is before here
        if (fall > 0 && h <= before + 1.5f && (at = (v->h - h) / fall) < was) at = was;
        c = floor_at(v->x + at * dx, v->y + at * dy, h);
      }
      if (gap) { under = true, base = before, water = c; continue; }
      *colour = c > 0 ? s_rgb[c] : v->haze;
      if (hidden && side) *colour = mix(*colour, 0, BEHIND);
    }
    *colour = mix(*colour, v->haze, hazy(at));
    *depth = at;
    return true;
  }
  return false;
}

static void view(int p, int width, int top, int bottom, bool half, int style) {
  const int me = own(p);
  const Lens *lens = half ? &k_half : &k_whole;
  const Eye *now = &s_eye[p], *was = &s_eye_before[p];
  if (!now->set) return;
  float a = now->a - around(now->a - was->a) * s_back;
  View v = {0};
  v.fx = cosf(a), v.fy = sinf(a), v.rx = -v.fy, v.ry = v.fx;
  v.x = now->x - (now->x - was->x) * s_back - lens->back * v.fx;
  v.y = now->y - (now->y - was->y) * s_back - lens->back * v.fy;
  v.h = now->h - (now->h - was->h) * s_back + lens->up;
  v.back = lens->back, v.up = lens->up, v.focal = lens->focal, v.half = width * 0.5f, v.top = top, v.bottom = bottom, v.width = width, v.horizon = top + lens->horizon;
  v.haze = k_sky[style][1];
  float to_x = 0, to_y = 0;
  const float at_x = v.x + lens->back * v.fx, at_y = v.y + lens->back * v.fy; // its rider
  static const int k_clear[] = {CLEAR_OF_WALL, CLEAR_AT_LEAST, CLEAR_LAST};
  int best = -1;
  bool clear_behind = !s_walled;
  float turn = 0;
  for (int n = 0; !clear_behind && best < 0 && n < 3; n++) {
    const int clear = k_clear[n];
    // No place behind its rider but right at a wall: it stands in a corner, or backs into
    // one. Round the rider first, as little as it takes, and to the side the camera is on
    // already if that will do: a wall that close fills half the picture.
    for (int room = 0; n == 2 && room < 2 && turn == 0; room++) // with all the room there is, if that can be had
      for (int k = 1; k <= ROUND_MOST && turn == 0; k++)
        for (int m = 0; m < 2 && turn == 0; m++) {
          const float by = ((s_turn[p] < 0) == (m == 0) ? -k : k) * k_round, x = at_x - lens->back * cosf(a + by), y = at_y - lens->back * sinf(a + by);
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
  if (!s_walled || g.frame - s_aside_at[p] > 1) s_turn[p] = turn;
  s_turn[p] += (turn - s_turn[p]) * k_slide;
  if (fabsf(s_turn[p]) > 0.001f) {
    a += s_turn[p];
    v.fx = cosf(a), v.fy = sinf(a), v.rx = -v.fy, v.ry = v.fx;
    v.x = at_x - lens->back * v.fx, v.y = at_y - lens->back * v.fy;
  }
  if (fabsf(to_x - s_aside[p][0]) + fabsf(to_y - s_aside[p][1]) > 2 * CAMERA_REACH || !s_walled || g.frame - s_aside_at[p] > 1) s_aside[p][0] = to_x, s_aside[p][1] = to_y; // no sliding from where it was not
  s_aside_at[p] = g.frame;
  const float slide = s_walled && !roomy(v.x + s_aside[p][0], v.y + s_aside[p][1], CLEAR_AT_LEAST) ? k_hurry : k_slide; // out of a wall faster than along the road
  s_aside[p][0] += (to_x - s_aside[p][0]) * slide, s_aside[p][1] += (to_y - s_aside[p][1]) * slide;
  v.x += s_aside[p][0], v.y += s_aside[p][1];
  v.back -= s_aside[p][0] * v.fx + s_aside[p][1] * v.fy;
  v.lean = -(s_aside[p][0] * v.rx + s_aside[p][1] * v.ry);
  Rider rider[RIDERS];
  for (int k = 0; k < RIDERS; k++) rider[k] = between(k);
  if (rider[me].z > s_between + CLEAR) s_above[p] = true;
  if (rider[me].z < s_between - CLEAR) s_above[p] = false;
  s_high = s_two && s_above[p] ? s_upper : s_low;

  // The sky is as far as can be: each column of the view has the column of the ring it
  // looks at, each row the row as high over the horizon as it is in a whole view.
  static PER_VIEW u16 round[MAX_W];
  for (int x = 0; x < width; x++) {
    const float at = (a + atanf((x + 0.5f - v.half) / v.focal)) * (SKY_W / TURN);
    round[x] = (u16)(((int)floorf(at) % SKY_W + SKY_W) % SKY_W);
  }
  for (int y = top; y < bottom; y++) {
    const int up = y >= v.horizon ? -1 : (int)((float)(v.horizon - 1 - y) * k_whole.focal / v.focal);
    const u32 *sky = up < 0 ? NULL : s_sky[up < SKY_H ? up : SKY_H - 1];
    for (int x = 0; x < width; x++) s_view[y][x] = sky ? sky[round[x]] : v.haze, s_depth[y][x] = 1e9f;
  }
  // The ground: every column of the picture looks along one line over the track. Followed
  // away from the camera, the ground under it fills the column from the bottom up, each
  // piece above what nearer ground has left free.
  const bool behind = v.fx - v.fy < 0; // looking down the picture: the steps met are those it hides
  const u32 nothing = s_rgb[0];
  for (int i = 0; i < width; i++) {
    const float side = (i - v.half + 0.5f) / v.focal, dx = v.fx + side * v.rx, dy = v.fy + side * v.ry;
    int low = bottom, last_x = 0, last_y = 0;
    float last_h = high(v.x, v.y);
    for (float z = k_near; z < k_far && low > top;) {
      const float px = v.x + z * dx, py = v.y + z * dy;
      float h = high(px, py);
      if (z < v.back - k_before && fabsf(z * side - v.lean * z / v.back) < k_window) { // the window: no ground above the line to the rider's wheels
        const float line = v.h - v.up * z / v.back - k_below;
        if (h > line) h = line < 0 ? 0 : line;
      }
      const float edge = v.horizon + (v.h - h) * v.focal / z;
      const int patch_x = (int)(px + WORLD) >> 4, patch_y = (int)(py + WORLD) >> 4;
      const int row = edge <= top ? top : (int)ceilf(edge);
      if (row < low) {
        const float u = px + py, w = (py - px) * 0.5f + LEVEL;
        const int part = hazy(z);
        const int top_colour = s_hollow && elsewhere(u, w - h, h) ? s_void : floor_at(px, py, h);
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
          if (up < h - 1.5f && up > last_h && h > last_h + 1.5f) { // the side of a step
            bool stands = true;
            c = hidden ? 0 : standing(u, w - up);
            if (c <= 0 && !hidden) c = ground(u, w - up), stands = false;
            if (hidden && !s_hollow && !looked) {
              float qx, qy;
              const bool along_y = patch_y != last_y && (patch_x == last_x || dy > 0);
              looked = true;
              other = other_side(px, py, along_y, &qx, &qy, &crest, &below);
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
              if (through(&v, dx, dy, z, (y + 0.5f - v.horizon) / v.focal, last_h, c, &seen, &away)) s_view[y][i] = seen, s_depth[y][i] = away + FLOOR_BACK;
              continue;
            }
          } else if (up < h - 1.5f && v.h > last_h + 1) { // ground this side of here, as high as it was before
            at = (v.h - last_h) * v.focal / (y + 0.5f - v.horizon);
            if (at > z) at = z;
            const float qx = v.x + at * dx, qy = v.y + at * dy;
            c = floor_at(qx, qy, last_h);
            far = hazy(at);
          }
          u32 colour = c < 0 ? v.haze : c ? s_rgb[c] : nothing;
          if (dark) colour = s_hollow ? mix(colour, 0x808090, UNLIT) : mix(colour, 0, BEHIND);
          s_view[y][i] = mix(colour, v.haze, c < 0 ? 256 : far);
          s_depth[y][i] = at + FLOOR_BACK;
        }
        low = row;
      }
      last_x = patch_x, last_y = patch_y, last_h = h;
      // On to where the ground is a row further up, if it is flat; faster where it is still
      // below the picture, and never more than half a patch.
      const float step = z * z / ((v.h - h < 8 ? 8 : v.h - h) * v.focal);
      z += step > k_stride ? k_stride : row > bottom ? k_skip : step < 0.25f ? 0.25f : step;
    }
  }
  // The shadow of each rider on the ground below it.
  for (int k = 0; k < RIDERS; k++) {
    if (!rider[k].on) continue;
    const float dx = rider[k].x - v.x, dy = rider[k].y - v.y, z = dx * v.fx + dy * v.fy, h = high(rider[k].x, rider[k].y);
    if (z < k_near || z > k_far || h > rider[k].z + 4) continue;
    const float scale = v.focal / z, mx = v.half + (dx * v.rx + dy * v.ry) * scale, my = v.horizon + (v.h - h) * scale;
    const float wide_by = SHADOW_ROUND * scale, high_by = SHADOW_ROUND * (v.h - h) * scale / z;
    if (high_by <= 0) continue;
    for (int y = (int)(my - high_by); y <= (int)(my + high_by); y++)
      for (int x = (int)(mx - wide_by); x <= (int)(mx + wide_by); x++) {
        if (y < top || y >= bottom || x < 0 || x >= width) continue;
        const float ex = (x + 0.5f - mx) / wide_by, ey = (y + 0.5f - my) / high_by;
        if (ex * ex + ey * ey < 1 && fabsf(s_depth[y][x] - FLOOR_BACK - z) < 2 * SHADOW_ROUND) s_view[y][x] = mix(s_view[y][x], 0, SHADOW);
      }
  }
  // The houses. One that stands between the camera and its rider is left out: its walls
  // would be all the picture shows. The roofs lie flat, each row of the picture one distance away.
  static PER_VIEW bool away[HOUSES];
  for (int n = 0; n < s_houses; n++) {
    const House *o = &s_house[n];
    const float rx = rider[me].x, ry = rider[me].y, back = v.back + IN_FRONT;
    float in = 0, out = back; // how far behind the rider the line to the camera enters the house, and leaves it
    for (int axis = 0; axis < 2; axis++) {
      const float from = axis ? ry : rx, way = axis ? -v.fy : -v.fx, low = (axis ? o->y0 : o->x0) - BESIDE, top = (axis ? o->y1 : o->x1) + BESIDE;
      if (fabsf(way) < 1e-5f) { if (from < low || from > top) out = -1; continue; }
      const float a = (low - from) / way, b = (top - from) / way;
      if ((a < b ? a : b) > in) in = a < b ? a : b;
      if ((a > b ? a : b) < out) out = a > b ? a : b;
    }
    away[n] = in < out && o->h > rider[me].z + v.up * in / v.back - BESIDE;
    if (away[n] || v.h <= o->h + 1) continue;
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
      const float ax = r->x - v.x, ay = r->y - v.y, bx = ax + r->dx, by = ay + r->dy; // the foot, and the next one
      float za = ax * v.fx + ay * v.fy, zb = r->turns ? za : bx * v.fx + by * v.fy;
      if (za < k_near || zb < k_near || (za > k_far && zb > k_far)) continue;
      const float foot = ax * v.rx + ay * v.ry - v.lean * za / v.back, beside = fabsf(foot + (r->turns ? r->dx : 0));
      // A thing that turns goes as a whole if its foot is in the way: not its post alone, with the arm left in the air.
      if (r->of ? away[r->of - 1] : !r->low && !r->side && za < v.back - k_before && (beside < k_window || (r->turns && fabsf(foot) < k_window))) continue;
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
        else if (za < v.back - k_before && (fabsf(r->dy) > fabsf(r->dx) ? (r->x - rider[me].x) * r->dy : (rider[me].y - r->y) * r->dx) < -k_touch) { // as wide as its rider looks from the camera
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
      for (int x = x0; x < x1; x++) {
        float t = xb - xa > 0.01f ? (x + 0.5f - xa) / (xb - xa) : 0;
        const bool to_left = t < 0.5f;
        const float z = za + (t < 0 ? 0 : t > 1 ? 1 : t) * (zb - za), scale = v.focal / z;
        const float yb = v.horizon + (v.h - r->h) * scale, yt = yb - rows * scale;
        int y0 = (int)ceilf(yt - 0.5f), y1 = (int)floorf(yb - 0.5f);
        if (y1 < y0) y0 = y1 = (int)floorf((yt + yb) * 0.5f);
        if (y0 < top) y0 = top;
        if (y1 >= bottom) y1 = bottom - 1;
        const float full = r->side ? k_sign_full : k_full, gone = r->side ? k_sign_gone : k_gone;
        const int part = hazy(z), solid = s_walled || z >= full ? 16 : (int)((z - gone) * 16 / (full - gone));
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
          s_view[y][x] = mix(colour, v.haze, part);
          s_depth[y][x] = z;
        }
      }
    }
  }
  // The riders, each in the drawing that shows it from where the camera is.
  static PER_VIEW u8 can[CAN_H][CAN_W];
  int tall[RIDERS] = {0}; // how high above the road its drawing ends
  const float looks = a * (256 / TURN) + AHEAD; // the way the camera looks, as the game counts it
  for (int k = 0; k < RIDERS; k++) {
    if (!rider[k].on) continue;
    bool mirrored = rider[k].mirrored;
    int seen = (int)floorf(rider[k].facing - looks + FROM_BEHIND * 16 + 8) & 0xff; // the way it would look to the game
    u16 pose = turned(rider[k].pose, &mirrored, (seen >> 4) - (rider[k].facing >> 4));
    if (!draw(can, pose, mirrored, k)) continue;
    for (int i = 0; i < CAN_H * CAN_W; i++)
      if (can[0][i]) can[0][i] = (u8)(128 + k * 16 + can[0][i]);
    billboard(&v, can[0], CAN_W, CAN_W, CAN_H, AX, AY, rider[k].x, rider[k].y, rider[k].z, k_reach);
    int blank = 0;
    while (blank < AY * CAN_W && !can[0][blank]) blank++;
    tall[k] = AY - blank / CAN_W;
  }
  things(&v);
  hands(&v, rider, tall);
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
#define UP_TO_DATE (s_made && from == s_made_from && s_sky_of == style)
  for (crew_read(); !UP_TO_DATE; crew_read()) {
    crew_read_done();
    crew_write();
    if (!s_made || from != s_made_from) {
      s_made = make();
      s_made_from = from;
      s_makes++;
      find_pixels();
      find_lists();
    }
    if (s_sky_of != style) sky_paint(style);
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
  // The panel stays where the game has it: its own layer, and the sprites in front of everything.
  for (int y = 0; y < height; y++)
    for (int x = 0; x < width; x++) {
      const u16 tag = g_light_tag[y][x];
      const int layer = tag >> 8 & 7;
      if (tag == LIGHT_NONE || (layer != 2 && layer != LIGHT_PANEL)) g_fb[y][x] = s_view[y][x];
    }
  return true;
}

int chase_makes(void) { return s_makes; }
void chase_make_room(void) { MAKE_ROOM(p_view); MAKE_ROOM(p_depth); }
