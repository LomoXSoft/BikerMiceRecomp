// The game paints its lamps, flames and explosions, and none of them lights anything. Here they
// do: what shines is found in the finished picture by its place in the palette, its light is
// spread out, and the picture around it gets brighter in the colour of that light. The bikes
// get what the game never gave them: a headlight, a brake light, and a shadow that is one.
// Their light lies on the ground and stops at walls: the game's own map of the track says
// where those are.
//
// And there is a night. Then the track is dark, what shines stays bright, and the lights are
// what one sees by. The street lamps of the city, off by day, are on.
//
// Nothing of this reaches the game. It is a step after the PPU, on the picture alone.
#include <math.h>
#include <string.h>
#include "lights.h"
#include "widescreen.h"

u16 g_light_tag[MAX_H][MAX_W];

enum { CELL = 4, CW = MAX_W / CELL + 1, CH = MAX_H / CELL + 1 }; // the light is kept in cells of 4 x 4 pixels
enum { NEAR = 1, FAR = 5 };          // how far it spreads, in cells: a halo around the lamp, and the room it lights
enum { LAYER_OVER = 0, LAYER_PANEL = 2, COURSE = 0xa0, PER_STYLE = 6, STYLES = 5 };
static const float k_near = 3.0f, k_far = 10.0f; // how much of each
static const float k_lit = 1.0f;     // how much a surface answers to the light
static const float k_haze = 0.25f;   // and how much of it hangs in the air
static const float k_self = 0.35f;   // on what shines itself, so that a flame keeps its drawing
static const float k_knee = 0.5f;    // tames a large explosion
// At night: what is left of the day's light, and how much more a surface answers to a lamp.
static const float k_night[3] = {0.30f, 0.36f, 0.56f}, k_night_lit = 1.25f;
static const float k_night_riders[3] = {0.46f, 0.50f, 0.66f}; // who races stays easier to see than the ground
static const float k_night_beam = 1.8f; // a headlight is worth more in the dark
// A rider in another's beam is lit on the side the light comes from, and metal answers to any
// light with a glint: the polished parts fully, duller ones less.
enum { BODY_HIGH = 8, MIDDLE = 12, ROUND = 11, OWN = 36 }; // of a rider: where the light meets it, the middle of its drawing above its wheels, half its width, how far from there its own beam still shows on it
static const float k_own = 2.0f; // a lamp shines on the machine that carries it, more than on the road around it
static const float k_haze_rider = 0.08f; // a rider is no air: light on it shows its colours
static const float k_side = 0.75f, k_away = 0.2f, k_glint = 0.22f, k_polish = 0.6f, k_dull = 0.4f; // the lit side, what the far side still gets, the glint of metal and how much more it answers
static const float k_wall = 1.3f;       // a wall faces the lamp, where the road only lies under it
static const float k_dome = 0.55f, k_spot = 1.5f, k_core = 0.6f; // on a wall: the wash of the beam, its bright middle, and how wide that is
static const float k_grazing = 0.15f;   // of that, what is left on a wall the beam runs along
// A street lamp is a piece of the track's background. Where its lamp sits in the piece, how
// far above the ground it hangs, and what it throws down: a pool as wide and as high as this,
// flattened as the picture flattens the ground.
enum { GAME = 0x3a, RACING = 6, PIECE = 32, LAMPS = 24, POOL_WIDE = 76, POOL_HIGH = 38, HEAD = 11 };
typedef struct { u16 piece; u8 x, y, drop; } Post;
static const Post k_post[] = {{0x3960, 8, 28, 77}, {0}, {0}, {0}, {0}}; // by style: the city has them
static const float k_lamp[3] = {1.0f, 0.80f, 0.48f}, k_pool = 0.85f, k_head = 1.6f;

// What shines, as places in the palette. The tracks come in five styles, six tracks each, that
// share their graphics; the colours differ from track to track, the places do not.
typedef struct { u8 index, weight; } Shine; // weight in sixteenths
static const Shine k_style[STYLES][8] = {
  {{0, 0}},                                   // city: its street lamps are off by day
  {{38, 16}, {39, 16}, {40, 16}},             // beach: the torches on the statues
  {{24, 16}, {31, 16}},                       // fortress: the lanterns on the walls
  {{0, 0}},                                   // desert
  {{105, 16}, {73, 3}},                       // factory: the lamps of the towers, the glowing edge of the track
};
// At night more is on: the windows of the city, which are the last colour of three of its
// palettes, and the torches at the door of the hut on the beach.
// The planks of the beach have the colours of those torches, so there it is by the piece of the track.
static const Shine k_dusk[STYLES][4] = {{{63, 5}, {79, 5}, {95, 5}}, {{106, 16}, {107, 16}}, {{0, 0}}, {{0, 0}}, {{0, 0}}};
static const u16 k_dusk_piece[STYLES][4] = {{0}, {0x3ae0, 0x3b40, 0x3b60}, {0}, {0}, {0}};
enum { CITY = 0 };
// The doors of the city have the colour of its windows, and stay dark. Their places: the piece
// of the track, and a bit for each 4 by 4 pixels of it, row by row.
typedef struct { u16 piece; u64 where; } Door;
static const Door k_door[] = {
  {0x20c0, 0x1400000000000000ull}, {0x2120, 0xc0c0c0c0c0c0c0c0ull}, {0x2140, 0x0f1f1f1f1f1f1f1full},
  {0x2720, 0x1f1f1f1f1f1f1c00ull}, {0x27a0, 0x00000000030f1f1full}, {0x28a0, 0x2000000000000000ull},
  {0x2920, 0xc0e0e0e0e0e0e0e0ull}, {0x2940, 0x0303030303030303ull}, {0x2f40, 0xf8f8f8f8f8f83800ull},
  {0x2fc0, 0x00000080f0f8f8f8ull},
};
static const float k_pane[3] = {1.0f, 0.80f, 0.42f}, k_pane_gain = 1.4f, k_night_glow = 2.0f;
// Sprites, on every track: fire and explosions, the electric blue, and the row that flickers for lightning.
static const u8 k_sprites[] = {232, 233, 234, 236, 237, 238, 239, 241, 242, 243, 244, 245, 246, 247, 248, 249, 250};

// The riders. The game keeps two records of 0x50 bytes for each of the six; its places are
// those of the track seen from above, which the picture shows turned by 45 degrees and
// flattened: to the right is x + y, down is (y - x) / 2, and a rider's height lifts it, a
// pixel for each step. A bike is about 34 long.
enum { RIDERS = 6, BODY = 0x700, RECORD = 0x50, HORIZON = 1024 };
enum { AT = 0x08, HEIGHT = 0x14, ACT = 0x24, FACING = 0x26, LIFT = 0x4e, AHEAD = 8, GROUND = 1, IN_AIR = 2 };
enum { REACH = 150, REAR = 15, BRAKE_FRAMES = 10, PACES = 5, JUMP = 48 };

// The six machines, each with the lamps its drawing has. Whoever rides in a place has brought
// their colours into its sprite palette, and two of those tell who it is.
enum { SIGN_A = 11, SIGN_B = 9 };
enum { THROTTLE, MODO, VINNIE, LIMBURGER, GREASE_PIT, KARBUNKLE, SOMEONE };
typedef struct {
  u16 sign[2];
  int lamps;                 // one, or two side by side
  float apart, ahead, high;  // between the two; in front of the middle of the machine; above the road
  float reach, spread, power;
  float colour[3];
  float brake;               // its rear light; 0: none is drawn
  u16 chrome, metal;         // the colours of its palette that are polished metal, and duller metal: a bit each
  const s8 (*drawn)[2];      // where its lamps are in each of its sixteen drawings, or the middle between its two, if not where ahead and high have them
  bool floats;               // it hovers, now higher and now lower
} Machine;
// The game has sixteen drawings of a machine, one for each sixteenth of the round, and they are
// drawings, not views of one model: a lamp is not always where a model would have it. These
// are read off the drawings, in pixels from the point of the road the machine stands on: to
// the right, and down. Where a drawing hides the lamp, it is where the others suggest.
enum { DRAWINGS = 16 };
static const s8 k_throttle_lamp[DRAWINGS][2] = {{11, -21}, {12, -19}, {12, -18}, {16, -18}, {16, -14}, {14, -13}, {8, -10}, {-6, -12},
                                                {-11, -14}, {-14, -17}, {-15, -20}, {-10, -21}, {-7, -22}, {-7, -25}, {-4, -25}, {4, -25}};
static const s8 k_vinnie_lamp[DRAWINGS][2] = {{13, -19}, {18, -15}, {20, -8}, {20, -5}, {17, -5}, {7, 0}, {0, -1}, {-9, -2},
                                              {-16, -3}, {-18, -7}, {-19, -9}, {-18, -14}, {-14, -16}, {-7, -22}, {0, -23}, {7, -22}};
static const s8 k_limburger_lamp[DRAWINGS][2] = {{12, -8}, {16, -4}, {18, 1}, {15, 4}, {11, 6}, {8, 7}, {1, 10}, {-9, 9},
                                                 {-13, 8}, {-16, 6}, {-19, 4}, {-17, -4}, {-13, -8}, {-10, -10}, {0, -12}, {9, -10}};
static const s8 k_karbunkle_lamp[DRAWINGS][2] = {{10, -22}, {14, -20}, {16, -15}, {14, -15}, {11, -12}, {7, -9}, {0, -9}, {-8, -8},
                                                 {-13, -12}, {-16, -14}, {-19, -15}, {-17, -21}, {-14, -20}, {-9, -24}, {-1, -24}, {6, -24}};
static const Machine k_machine[] = {
  {{0x1dd8, 0x50e3}, 1, 0, 13, 19, 132, 0.40f, 1.00f, {0.42f, 0.50f, 0.66f}, 1.0f, 0x0006, 0x0008, k_throttle_lamp, false}, // one big round lamp with blue glass, at the side of the fork
  {{0x1cff, 0x4cc8}, 1, 0, 6, 17, 122, 0.34f, 0.90f, {0.52f, 0.52f, 0.54f}, 0.9f, 0x0002, 0x0004, NULL, false}, // a white lamp at the top of the long fork, below the handlebars
  {{0x4ce7, 0x7def}, 1, 0, 17, 10, 146, 0.26f, 1.05f, {0.58f, 0.53f, 0.36f}, 1.3f, 0x0020, 0x0008, k_vinnie_lamp, false}, // a lamp in the tip of the fairing with a long, narrow beam; a big red rear light
  {{0x110c, 0x04e2}, 2, 8, 12, 22, 84, 0.50f, 0.80f, {0.80f, 0.16f, 0.10f}, 0, 0x0020, 0x0010, k_limburger_lamp, true}, // two red lamps on the front of the tub, which floats
  {{0x1172, 0x18da}, 1, 0, 15, 15, 92, 0.30f, 0.70f, {0.62f, 0.40f, 0.15f}, 0.5f, 0x0100, 0x0080, NULL, false}, // a small old lamp half way down a very long fork
  {{0x0efe, 0x40f9}, 2, 8.5f, 11, 16, 98, 0.40f, 0.80f, {0.62f, 0.52f, 0.12f}, 0, 0, 0x0400, k_karbunkle_lamp, false}, // two round yellow globes at the front of the walker, as high as its legs: wide light
  {{0, 0}, 1, 0, 12, 12, 124, 0.36f, 1.00f, {0.50f, 0.47f, 0.38f}, 1.0f, 0, 0, NULL, false}, // not known, as while a hit changes its colours for the first time
};
static u8 s_who[6] = {SOMEONE, SOMEONE, SOMEONE, SOMEONE, SOMEONE, SOMEONE};
// Karbunkle's walker fires a jet below it while it is in the air. The jet has the yellow of
// the globes, and sits lower than they do. Its light stays where it burns, between the legs.
enum { JET_PIXELS = 30, JET_BELOW = 8, JET_WIDE = 12, JET_HIGH = 8 };
// The shadow under a rider in the air is a sprite, a grey disc with a dark rim. With the
// lights it is a shadow: the PPU leaves the sprite out, and the ground under it gets darker.
enum { SHADOW_TILE = 266, SHADOW_PALETTE = 6, RIM = 1, DISC = 3 };
static const float k_brake[3] = {1.0f, 0.07f, 0.04f};
static const float k_jet[3] = {1.0f, 0.70f, 0.16f};
static const float k_shadow = 0.42f;   // of the ground's light a shadow takes away
static const float k_slowing = 0.5f; // pixels a frame lost within three frames: what the brake does, and a crash
typedef struct {
  bool on;
  bool air;
  float x, y, z, hx, hy; // z: its height, with its jumps
  float px, py;          // the way its drawing looks
  int drawing;           // which of the sixteen
  float lift;            // how high it floats, if it does
  float pace[PACES];
  int brake;
} Bike;
// The game works on the next picture while the PPU draws this one, so the riders are read
// when it has finished: where they will be, where they are in this picture, and before it.
static Bike s_next[RIDERS], s_bike[RIDERS], s_before[RIDERS];
static int s_ox[MAX_H], s_oy[MAX_H];
static bool s_known[MAX_H];
float g_light_back; // this picture lies so far back towards the previous frame, 0 to 1
static bool s_shadows; // the game's shadow sprite is what it is on a track
static int s_jet = -1, s_jet_pixels, s_jet_x, s_jet_y; // Karbunkle in the air: which rider, and the pixels of the jet in this view: how many, and their places added up
static float s_dark[CH][CW];

// The ground. The game keeps a map of its track for the riders, a byte for each patch of 16 by
// 16: the high half is its level in steps of 16, the low half what it is. 0 is no ground, and
// with a level a wall that high; 8 to 15 are slopes; the rest is flat. Level 15 is no level:
// a wall without end, or rough ground that lies as high as the road beside it.
enum { MAP = 0x10000, GRID = 128, PATCH = 16, NO_LEVEL = 15, SLOPE = 8, STEP = 4 };
#define NOWHERE (-10000.0f)
#define ENDLESS 10000.0f
static u8 s_map[GRID * GRID];
static s16 s_level[GRID * GRID]; // of each patch; below 0: no ground
static int s_low, s_high = -1;   // the levels of this track
// What a cell of the picture shows: ground at x, y, as high as h, or none, h NOWHERE. Without
// ground it may show what stands at the far end of the road: so high above its foot, which is
// at wx, wy, on a road as high as wh, and looking the way nx, ny.
enum { NO_WALL, MAP_WALL, ROAD_END, TALL = 64 };
typedef struct { float x, y, h, wx, wy, wh, up, nx, ny; u8 wall; } Spot;
static Spot s_spot[CH][CW];
static u8 s_solved[CH][CW];

static float s_weight[LIGHT_LAYERS][256];
#define LAYER(tag) ((tag) >> 8 & 7)
#define WEIGHT(tag) s_weight[LAYER(tag)][(tag) & 0xff]
static int s_style = -1;
static float s_linear[256];
static float s_light[3][CH][CW], s_wide[3][CH][CW];
static float s_dusk[256]; // what the upper layer of the track adds at night
static float s_air[3][CH][CW];  // the light without the beams, for what stands in front of the ground
static float s_near[3][CH][CW]; // of the beams, what glows on the machines themselves
static float s_wall[3][CH][CW]; // the light on what stands on the track
static bool s_night;

static void set_style(int style) {
  memset(s_weight, 0, sizeof s_weight);
  if (style >= 0 && style < STYLES)
    for (int i = 0; i < 8 && k_style[style][i].weight; i++) s_weight[0][k_style[style][i].index] = k_style[style][i].weight / 16.0f;
  for (unsigned i = 0; i < sizeof k_sprites; i++) s_weight[LIGHT_OBJ][k_sprites[i]] = 1;
  memset(s_dusk, 0, sizeof s_dusk);
  if (style >= 0 && style < STYLES)
    for (int i = 0; i < 4 && k_dusk[style][i].weight; i++) s_dusk[k_dusk[style][i].index] = k_dusk[style][i].weight / 16.0f;
  if (!s_linear[255]) for (int i = 0; i < 256; i++) s_linear[i] = (i / 255.0f) * (i / 255.0f);
  s_style = style;
}

// What a pixel of the picture adds at night; it shows the place wx, wy of the track's drawing.
static float dusk(u16 tag, int wx, int wy) {
  if (LAYER(tag) != LAYER_OVER) return 0;
  float k = s_dusk[tag & 0xff];
  if (k == 0) return 0;
  const u16 *only = k_dusk_piece[s_style];
  if (!only[0] && s_style != CITY) return k;
  const int piece = wide_piece(wx, wy);
  if (only[0] && piece != only[0] && piece != only[1] && piece != only[2] && piece != only[3]) return 0;
  if (s_style == CITY)
    for (unsigned i = 0; i < sizeof k_door / sizeof *k_door; i++)
      if (piece == k_door[i].piece && (k_door[i].where >> ((wy >> 2 & 7) * 8 + (wx >> 2 & 7)) & 1)) return 0;
  return k;
}
#define ROOMS (s_style == CITY) // what is on at night there are windows, which show a lit room

// Three passes of a running mean come close to a bell curve. Along x, then along y.
static void blur(float a[CH][CW], int w, int h, int r) {
  float line[CW > CH ? CW : CH], sum;
  const float n = 1.0f / (2 * r + 1);
  for (int pass = 0; pass < 3; pass++)
    for (int y = 0; y < h; y++) {
      memcpy(line, a[y], w * sizeof *line);
      sum = 0;
      for (int i = -r; i <= r; i++) sum += line[i < 0 ? 0 : i >= w ? w - 1 : i];
      for (int x = 0; x < w; x++) {
        a[y][x] = sum * n;
        int out = x - r, in = x + r + 1;
        sum += line[in >= w ? w - 1 : in] - line[out < 0 ? 0 : out];
      }
    }
  for (int pass = 0; pass < 3; pass++)
    for (int x = 0; x < w; x++) {
      for (int y = 0; y < h; y++) line[y] = a[y][x];
      sum = 0;
      for (int i = -r; i <= r; i++) sum += line[i < 0 ? 0 : i >= h ? h - 1 : i];
      for (int y = 0; y < h; y++) {
        a[y][x] = sum * n;
        int out = y - r, in = y + r + 1;
        sum += line[in >= h ? h - 1 : in] - line[out < 0 ? 0 : out];
      }
    }
}

static void survey(void) {
  const u8 *map = g.wram + MAP;
  if (s_high >= s_low && !memcmp(s_map, map, sizeof s_map)) return;
  memcpy(s_map, map, sizeof s_map);
  for (int i = 0; i < GRID * GRID; i++) s_level[i] = !(map[i] & 15) ? -1 : map[i] >> 4 == NO_LEVEL ? -2 : (map[i] >> 4) * PATCH;
  for (int pass = 0; pass < 4; pass++)
    for (int i = 0; i < GRID * GRID; i++) {
      if (s_level[i] != -2) continue;
      static const int k_beside[4] = {-1, 1, -GRID, GRID};
      for (int n = 0; n < 4; n++) {
        int j = i + k_beside[n];
        if (j >= 0 && j < GRID * GRID && s_level[j] >= 0 && (pass || map[j] >> 4 != NO_LEVEL)) { s_level[i] = s_level[j]; break; }
      }
    }
  s_low = ENDLESS, s_high = 0;
  for (int i = 0; i < GRID * GRID; i++) {
    if (s_level[i] == -2) s_level[i] = 0;
    if (s_level[i] < 0) continue;
    int top = s_level[i] + ((map[i] & 15) >= SLOPE && map[i] >> 4 != NO_LEVEL ? PATCH : 0);
    if (s_level[i] < s_low) s_low = s_level[i];
    if (top > s_high) s_high = top;
  }
  if (s_low > s_high) s_low = s_high = 0;
}

// What a place on the track is: ground, and how high; or none, and then the top of the wall
// that stands there, NOWHERE without one.
static bool ground(float x, float y, float *h) {
  int cx = (int)x >> 4, cy = (int)y >> 4;
  *h = NOWHERE;
  if (x < 0 || y < 0 || cx >= GRID || cy >= GRID) return false;
  int what = s_map[cy * GRID + cx], level = s_level[cy * GRID + cx];
  if (level < 0) {
    if (what) *h = what >> 4 == NO_LEVEL ? ENDLESS : (float)((what >> 4) * PATCH);
    return false;
  }
  float rise = 0, a = x - (float)((int)x & ~31), b = y - (float)((int)y & ~31); // a gentle slope takes two patches for a level
  if (what >> 4 != NO_LEVEL) switch (what & 15) {
    case 8: rise = a / 2; break;
    case 9: rise = b / 2; break;
    case 10: rise = PATCH - a / 2; break;
    case 11: rise = PATCH - b / 2; break;
    case 12: rise = a < PATCH ? a : a - PATCH; break;
    case 13: rise = b < PATCH ? b : b - PATCH; break;
    case 14: rise = PATCH - (a < PATCH ? a : a - PATCH); break;
    case 15: rise = PATCH - (b < PATCH ? b : b - PATCH); break;
  }
  *h = level + rise;
  return true;
}

// Ground that scenery stands in front of. The game draws a rider there behind the upper layer of
// the track: kind 7, and the rough ground that has no level.
static bool behind(float x, float y) {
  if (x < 0 || y < 0 || (int)x >> 4 >= GRID || (int)y >> 4 >= GRID) return false;
  int what = s_map[((int)y >> 4) * GRID + ((int)x >> 4)];
  return (what & 15) == 7 || (what >> 4 == NO_LEVEL && (what & 15));
}

// Where the road ends on its far side, something stands: a wall the map gives a height, or
// what the picture shows beyond the map. A line of the picture that has passed over the road
// at ha, with the road as high as road, and then leaves it, meets that at the edge of the
// patch: beyond is what the map says, as ground() gives it.
static void face(Spot *s, float x, float y, float ha, float road, float beyond) {
  float ax = x / 2 - (y + ha), ay = x / 2 + (y + ha);
  float hx = x / 2 - y - (float)((((int)ax >> 4) + 1) * PATCH), hy = (float)(((int)ay >> 4) * PATCH) - x / 2 - y;
  float h = hx > hy ? hx : hy;
  if (h - road < 0 || h - road > TALL || (beyond != NOWHERE && beyond <= h)) return;
  s->wall = beyond == NOWHERE ? ROAD_END : MAP_WALL;
  s->wx = x / 2 - (y + h), s->wy = x / 2 + (y + h), s->wh = road, s->up = h - road;
  // the two sides the picture shows; a wall that runs across it is a stair of both
  float d = hx - hy;
  s->nx = d > 1 ? -1 : d < -1 ? 0 : -0.7071f, s->ny = d > 1 ? 0 : d < -1 ? 1 : 0.7071f;
}

// The ground a cell of the picture shows. A point of the picture is a line through the track,
// from high and near to low and far: the first ground it meets is what is seen. A wall or the
// side of a step in its way means the cell shows no ground.
static const Spot *spot(int cx, int cy, float x, float y) {
  Spot *s = &s_spot[cy][cx];
  if (s_solved[cy][cx]) return s;
  s_solved[cy][cx] = 1;
  s->h = NOWHERE;
  s->wall = NO_WALL;
  bool above = false, open = false;
  float road = 0, beyond = NOWHERE;
  for (float h = (float)s_high; h >= s_low; h -= STEP) {
    float at, tx = x / 2 - (y + h), ty = x / 2 + (y + h);
    if (!ground(tx, ty, &at)) {
      if (h == s_high) open = true, beyond = at;
      if (above) face(s, x, y, h + STEP, road, at);
      if (above || at > h) return s;
      continue;
    }
    if (at < h - STEP / 2) { above = true; road = at; continue; }
    if (at > h + STEP * 1.5f) return s;
    s->x = x / 2 - (y + at);
    s->y = x / 2 + (y + at);
    s->h = at;
    if (ground(s->x, s->y, &at)) s->h = at;
    return s;
  }
  // no ground below: the road may lie nearer, and this be what stands at its far end
  for (float h = (float)s_high + STEP; open && h <= s_high + TALL; h += STEP) {
    float at;
    if (ground(x / 2 - (y + h), x / 2 + (y + h), &at)) {
      if (at <= h) face(s, x, y, h, at, beyond);
      break;
    }
    beyond = at;
  }
  return s;
}

// Light goes straight, from a lamp to a place on the ground. A wall higher than its way stops
// it, and so does a step up in the ground; a ramp does not, nor a drop.
static bool reaches(float x, float y, float base, float h, const Spot *to) {
  float dx = to->x - x, dy = to->y - y, last = base;
  int n = (int)(sqrtf(dx * dx + dy * dy) / (PATCH / 2));
  for (int i = 1; i < n; i++) {
    float t = (float)i / n, at;
    if (ground(x + dx * t, y + dy * t, &at)) {
      if (at > last + 10) return false;
      last = at;
    } else if (at > h + (to->h - h) * t) return false;
  }
  return to->h <= last + 10;
}

static int word(const u8 *p) { return (s16)(p[0] | p[1] << 8); }
static float place(const u8 *p) { return (float)(s32)((u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24) / 65536.0f; }

// Its two colours and nothing else, in the two by two tiles of the sprite.
static bool shadow_drawn(void) {
  u32 at = ((g.obsel & 7) << 13) + ((SHADOW_TILE & 0xff) << 4) + (((g.obsel >> 3 & 3) + 1) << 12);
  u16 any = 0;
  for (int t = 0; t < 4; t++)
    for (int row = 0; row < 8; row++) {
      u16 low = g.vram[(at + (t & 1) * 16 + (t >> 1) * 256 + row) & 0x7fff], high = g.vram[(at + (t & 1) * 16 + (t >> 1) * 256 + 8 + row) & 0x7fff];
      if (high || (low >> 8 & ~low & 0xff)) return false; // another colour than RIM and DISC
      any |= low;
    }
  return any != 0;
}

void lights_begin_frame(void) {
  memcpy(s_before, s_bike, sizeof s_bike);
  memcpy(s_bike, s_next, sizeof s_bike);
  s_shadows = wide_scene() && shadow_drawn();
}

bool lights_shadow(int tile, int palette) { return s_shadows && tile == SHADOW_TILE && palette == SHADOW_PALETTE; }

void lights_end_frame(void) {
  for (int k = 0; k < RIDERS; k++) {
    const u8 *body = g.wram + BODY + k * RECORD;
    Bike *b = &s_next[k], was = *b;
    int act = word(body + ACT);
    b->on = act != 0;
    b->x = place(body + AT);
    b->y = place(body + AT + 4);
    b->air = act == IN_AIR;
    b->z = (float)word(body + HEIGHT);
    // The way the machine looks, which is where its lamps shine. It is not always the way it
    // travels: in a turn it looks further round, and after a hit it spins. Its lamps sit where
    // its drawing has them, and that is one of sixteen.
    int facing = word(body + FACING) & 0xff;
    b->drawing = facing * DRAWINGS / 256;
    b->lift = (float)word(body + LIFT);
    float turn = (facing - AHEAD) * (6.2831853f / 256), drawn = b->drawing * (6.2831853f / DRAWINGS);
    b->hx = cosf(turn);
    b->hy = sinf(turn);
    b->px = cosf(drawn);
    b->py = sinf(drawn);
    // The game has no sign for the brake. A bike that loses speed fast shows its brake light,
    // whoever rides it; one that stops dead has hit something, or the game stands still.
    float step = hypotf(b->x - was.x, b->y - was.y), lost = 0;
    memmove(b->pace, b->pace + 1, (PACES - 1) * sizeof(float));
    b->pace[PACES - 1] = was.on && act == GROUND && step > 0 && step < JUMP ? step : -1;
    if (b->pace[0] >= 0 && b->pace[1] >= 0 && b->pace[PACES - 2] >= 0 && b->pace[PACES - 1] >= 0)
      lost = (b->pace[0] + b->pace[1] - b->pace[PACES - 2] - b->pace[PACES - 1]) / 2;
    b->brake = lost >= k_slowing ? BRAKE_FRAMES : was.brake > 0 ? was.brake - 1 : 0;
  }
}

void lights_line(int line) {
  s_known[line - 1] = wide_origin(0, line, &s_ox[line - 1], &s_oy[line - 1]);
}

// Where a lamp sits in the picture, from the point of the road its machine stands on.
static void lamp_at(const Machine *m, const Bike *b, int i, float *u, float *v) {
  const float side = m->lamps > 1 ? (i ? m->apart : -m->apart) / 2 : 0, lift = m->floats ? b->lift : 0;
  float lx = side * b->py, ly = -side * b->px;
  if (m->drawn) {
    *u = m->drawn[b->drawing][0] + lx + ly;
    *v = m->drawn[b->drawing][1] + (ly - lx) / 2 - lift;
  } else {
    lx += m->ahead * b->px, ly += m->ahead * b->py;
    *u = lx + ly;
    *v = (ly - lx) / 2 - m->high - lift;
  }
}

// Where the riders are in a view: on the track, and in pixels, each at its own height.
typedef struct { bool seen; float x, y, wx, wy, wz; } Stand;

static void stand(int width, int top, int bottom, Stand at[RIDERS]) {
  int mid = (top + bottom) / 2;
  for (int k = 0; k < RIDERS; k++) {
    const Bike *now = &s_bike[k], *old = &s_before[k];
    at[k] = (Stand){0};
    if (!now->on || !s_known[mid]) continue;
    float x = now->x, y = now->y, z = now->z;
    float dx = x - old->x, dy = y - old->y, dz = z - old->z;
    if (old->on && dx * dx + dy * dy < JUMP * JUMP) { x -= dx * g_light_back; y -= dy * g_light_back; z -= dz * g_light_back; } // between two frames
    at[k].wx = x, at[k].wy = y, at[k].wz = z;
    at[k].x = x + y - s_ox[mid] + g_opt.extra;
    at[k].y = (y - x) / 2 + HORIZON - z - (s_oy[mid] - mid);
    at[k].seen = at[k].x > -2 * REACH && at[k].x < width + 2 * REACH && at[k].y > top - 2 * REACH && at[k].y < bottom + 2 * REACH;
  }
}

// What stands on the track. The game's map knows where the road ends, not what stands beyond
// it, so that is read from the picture: the upper layer of the track is what stands, the
// lower one the floor it stands on, and a pixel of the upper layer is as high above the floor
// as the floor is below it in the picture. Which way a wall looks follows from its foot: the
// picture shows only the two sides that face it.
enum { FLOOR, STANDS, OTHER, FOOT = 2 };
// What the lower layer shows beyond the far end of the road: nothing to light, ground as high as
// the road, or a wall.
enum { OPEN, PAVED, WALLED };
static const u8 k_beyond[STYLES] = {PAVED, OPEN, WALLED, PAVED, WALLED}; // city, beach, fortress, desert, factory
static u8 s_kind[CH][CW];
static s16 s_foot[CH][CW]; // the row of the floor below a cell that stands; below 0: none

static void footing(int top, int bottom, int width, int w, int h) {
  for (int cx = 0; cx < w; cx++) {
    int foot = -1, x = cx * CELL + CELL / 2 < width ? cx * CELL + CELL / 2 : width - 1;
    for (int cy = h - 1; cy >= 0; cy--) {
      int y = top + cy * CELL + CELL / 2 < bottom ? top + cy * CELL + CELL / 2 : bottom - 1;
      u16 tag = g_light_tag[y][x];
      int kind = tag == LIGHT_NONE ? OTHER : LAYER(tag) == LIGHT_BACK ? FLOOR : LAYER(tag) == LAYER_OVER ? STANDS : OTHER;
      if (kind == FLOOR) foot = cy;
      s_kind[cy][cx] = (u8)kind;
      s_foot[cy][cx] = (s16)(kind == STANDS ? foot : -1);
    }
  }
}

// How much of a machine's headlight reaches a place: so far from the machine along the track,
// and so high above the road it rides on. The middle of the beam leaves the lamp and comes
// down to the road at the end of its reach; below it all is lit, above it the beam ends as
// round as it is wide. On what stands in its way, and faces it (facing above 0, 1 for head-on), the
// middle shows as a round, brighter spot; ON_GROUND is for what lies under it.
#define ON_GROUND 0
static float shine(const Machine *m, const Bike *now, float tx, float ty, float up, float facing) {
  float along = tx * now->hx + ty * now->hy, across = tx * now->hy - ty * now->hx, lamp = 0;
  for (int i = 0; i < m->lamps; i++) {
    float side = m->lamps > 1 ? (i ? m->apart : -m->apart) / 2 : 0;
    // the beam meets the road the further ahead, the higher the lamp sits
    float a = along - m->ahead - m->high * 0.8f, off = across - side;
    if (off < 0) off = -off;
    if (a > 0 && a < m->reach) {
      float part = a / m->reach, over = up - m->high * (1 - part), round = 4 + a * m->spread, spot = 1;
      if (facing > 0) {
        float mid = up - m->high * (1 - part / 2), core = 1 - sqrtf(off * off + mid * mid) / (k_core * round + 3);
        spot = k_dome + (core > 0 ? k_spot * core * core * facing : 0);
      }
      if (over > 0) off = sqrtf(off * off + over * over);
      float edge = 1 - off / round, start = part * 12, fade = 1 - part;
      if (edge > 0) lamp += (now->air ? 0.5f : 1) * edge * edge * (3 - 2 * edge) * fade * sqrtf(fade) * (start < 1 ? start : 1) * spot;
    }
  }
  return lamp;
}

// The headlights and brake lights of a view, onto its cells. A beam lies on the ground: every
// cell is asked which ground it shows, and the beam's shape is worked out there, on the track
// as seen from above. So the picture's slant comes by itself, a beam climbs a ramp, and what
// is no ground stays dark, as does the ground behind a wall. What stands in its way is lit on
// the side that faces the lamp.
static bool beams(int top, int bottom, int w, int h, const Stand at[RIDERS]) {
  bool any = false;
  const int mid = (top + bottom) / 2;
  for (int cy = 0; cy < h; cy++) memset(s_solved[cy], 0, w);
  for (int k = 0; k < RIDERS; k++) {
    const Bike *now = &s_bike[k];
    const Machine *m = &k_machine[s_who[k]];
    if (!at[k].seen) continue;
    // the ground under it: where it rides, or far below while it is in the air
    float base = at[k].wz, below;
    bool road = ground(at[k].wx, at[k].wy, &below);
    if (now->air) base = road && below < base ? below : base;
    else road = true;
    const float up = at[k].wz - base, sx = at[k].x, sy = at[k].y;
    const float ox = (float)(s_ox[mid] - g_opt.extra), oy = (float)(s_oy[mid] - mid - HORIZON);
    const float night = s_night ? k_night_beam : 1;
    // seen from behind, the machine hides its lamps, and little of their glow shows
    const float turned = 1.6f + now->py - now->px, shows = turned < 0.3f ? 0.3f : turned > 1 ? 1 : turned;
    // the part of the picture its light can fall on: around it, and as far as the beam goes
    float far = m->ahead + m->high * 0.8f + m->reach, wide = 4 + m->reach * m->spread + m->apart / 2;
    float x0 = sx - 36, x1 = sx + 36, y0 = sy + up - 24, y1 = sy + up + 24;
    for (int i = 0; i < 2; i++) {
      float tx = far * now->hx + (i ? wide : -wide) * now->hy, ty = far * now->hy - (i ? wide : -wide) * now->hx;
      float px = sx + tx + ty, py = sy + up + (ty - tx) / 2;
      if (px < x0) x0 = px;
      if (px > x1) x1 = px;
      if (py < y0) y0 = py;
      if (py > y1) y1 = py;
    }
    y0 -= up + (s_high - base < 80 ? s_high - base : 80); // higher ground shows higher up, and so does the machine itself
    if (y0 > sy + up - TALL) y0 = sy + up - TALL;          // and so does what stands
    y1 += base - s_low < 64 ? base - s_low : 64;
    int cx0 = (int)(x0 / CELL) - 1, cx1 = (int)(x1 / CELL) + 2, cy0 = (int)((y0 - top) / CELL) - 1, cy1 = (int)((y1 - top) / CELL) + 2;
    if (cx0 < 0) cx0 = 0;
    if (cy0 < 0) cy0 = 0;
    if (cx1 > w) cx1 = w;
    if (cy1 > h) cy1 = h;
    for (int cy = cy0; cy < cy1; cy++)
      for (int cx = cx0; cx < cx1; cx++) {
        float px = cx * CELL + CELL / 2, py = top + cy * CELL + CELL / 2;
        float lamp = 0, glow = 0, brake = 0, jet = 0, wall = 0, end = 0;
        // the lamps themselves, on the machine: a small glow where each sits
        for (int i = 0; i < m->lamps; i++) {
          float lu, lv;
          lamp_at(m, now, i, &lu, &lv);
          float gu = px - sx - lu, gv = py - sy - lv, d = sqrtf(gu * gu + gv * gv) / 9;
          if (d < 1) glow += 0.6f * (1 - d) * (1 - d) * shows;
        }
        const Spot *s = road ? spot(cx, cy, px + ox, py + oy) : NULL;
        bool hidden = s && (s->h == NOWHERE || behind(s->x, s->y)); // no ground of its own to light
        if (s && s->h != NOWHERE) {
          float tx = s->x - at[k].wx, ty = s->y - at[k].wy, drop = base - s->h;
          lamp = shine(m, now, tx, ty, 0, ON_GROUND);
          if (drop > 8) lamp *= drop < 48 ? 1 - (drop - 8) / 40 : 0; // ground far below gets little of it
          if (lamp > 0.004f && !reaches(at[k].wx, at[k].wy, base, base + m->high, s)) lamp = 0;
          float along = tx * now->hx + ty * now->hy, across = tx * now->hy - ty * now->hx;
          if (drop > -12 && drop < 12 && now->brake && m->brake > 0 && along < 0) {
            float d = sqrtf((along + REAR) * (along + REAR) + across * across) / 18;
            if (d < 1) brake = m->brake * (1 - d) * (1 - d) * now->brake / BRAKE_FRAMES;
          }
        }
        if (s && s->h == NOWHERE && s->wall && (s->wall == MAP_WALL || k_beyond[s_style] == WALLED)) {
          // what stands at the far end of the road
          float tx = s->wx - at[k].wx, ty = s->wy - at[k].wy, far = sqrtf(tx * tx + ty * ty);
          float facing = far > 0 ? -(tx * s->nx + ty * s->ny) / far : 0;
          if (facing > 0) end = shine(m, now, tx, ty, s->wh - base + s->up, facing) * (k_grazing + (1 - k_grazing) * facing); // nothing from behind
          if (end > 0.004f && !reaches(at[k].wx, at[k].wy, base, base + m->high, &(Spot){.x = s->wx, .y = s->wy, .h = s->wh})) end = 0;
        } else if (s && s->h == NOWHERE && k_beyond[s_style] == PAVED && s_kind[cy][cx] == FLOOR) {
          // beyond the road the ground goes on, as high as the road
          Spot on = {.x = (px + ox) / 2 - (py + oy + base), .y = (px + ox) / 2 + (py + oy + base), .h = base};
          float none;
          if (!ground(on.x, on.y, &none) && none == NOWHERE) {
            lamp = shine(m, now, on.x - at[k].wx, on.y - at[k].wy, 0, ON_GROUND);
            if (lamp > 0.004f && !reaches(at[k].wx, at[k].wy, base, base + m->high, &on)) lamp = 0;
          }
        }
        // what stands where the map has no ground to ride on: on its floor, as high as it shows above it.
        // Over ground the upper layer is floor: plates and markings, which take the light of the ground.
        int foot = road && !end && hidden && s_kind[cy][cx] == STANDS ? s_foot[cy][cx] : -1;
        float high = foot < 0 ? 0 : (float)((foot - cy) * CELL - CELL / 2);
        if (foot >= 0 && high <= TALL) {
          float fy = top + foot * CELL;
          const Spot *f = spot(cx, foot, px + ox, fy + CELL / 2 + oy);
          Spot on = *f;
          if (on.h == NOWHERE) on = (Spot){.x = (px + ox) / 2 - (fy + oy + base), .y = (px + ox) / 2 + (fy + oy + base), .h = base}; // beyond the road, as high as the road
          float tx = on.x - at[k].wx, ty = on.y - at[k].wy;
          // the side one sees faces left along the track where its foot runs down to the right, and down where it runs up
          int l = cx >= FOOT && s_kind[cy][cx - FOOT] == STANDS ? s_foot[cy][cx - FOOT] : -1;
          int r = cx + FOOT < w && s_kind[cy][cx + FOOT] == STANDS ? s_foot[cy][cx + FOOT] : -1;
          int run = l >= 0 && r >= 0 ? r - l : l >= 0 ? foot - l : r >= 0 ? r - foot : 0;
          float nx = run > 0 ? -1 : run < 0 ? 0 : -0.7071f, ny = run > 0 ? 0 : run < 0 ? 1 : 0.7071f;
          float far = sqrtf(tx * tx + ty * ty), facing = far > 0 ? -(tx * nx + ty * ny) / far : 0;
          if (facing > 0) wall = shine(m, now, tx, ty, on.h - base + high, facing) * (k_grazing + (1 - k_grazing) * facing); // nothing from behind
          if (wall > 0.004f && !reaches(at[k].wx, at[k].wy, base, base + m->high, &on)) wall = 0;
        }
        if (k == s_jet && s_jet_pixels >= JET_PIXELS / 4) { // around the middle of the flame, no further than the legs
          float gu = (px - (float)s_jet_x / s_jet_pixels) / JET_WIDE, gv = (py - (float)s_jet_y / s_jet_pixels) / JET_HIGH, d = sqrtf(gu * gu + gv * gv);
          if (d < 1) jet = (1 - d) * (1 - d) * (s_jet_pixels < JET_PIXELS ? (float)s_jet_pixels / JET_PIXELS : 1);
        }
        lamp *= m->power * night, glow *= m->power * night, wall *= m->power * night * k_wall, end *= m->power * night * k_wall;
        if (end > 0) {
          wall = end;
          // Where the track is walled in, the wall may be painted in the layer of the floor, as in the
          // fortress. Elsewhere that layer shows what lies behind a low border: water, sand.
          if (k_beyond[s_style] == WALLED) lamp = end;
        }
        if (lamp <= 0 && glow <= 0 && brake <= 0 && jet <= 0 && wall <= 0) continue;
        // the start of its beam shows on the machine itself, where the lamps are drawn
        float du = px - sx, dv = py - (sy - MIDDLE), own = (OWN - sqrtf(du * du + dv * dv)) / (OWN / 2);
        own = own < 0 || end > 0 ? 0 : (own > 1 ? 1 : own) * shows;
        const float stands = hidden && !end ? 0 : lamp; // on what stands: the light of the ground it hides, or its own
        for (int c = 0; c < 3; c++) {
          float near = glow * m->colour[c] + jet * k_jet[c];
          s_light[c][cy][cx] += lamp * m->colour[c] + brake * k_brake[c] + near;
          s_near[c][cy][cx] += near + (glow * (k_own - 1) + lamp * own) * m->colour[c];
          s_wall[c][cy][cx] += (wall > stands ? wall : stands) * m->colour[c] + (hidden ? 0 : brake * k_brake[c] + near);
        }
        any = true;
      }
  }
  return any;
}

// Who rides in whose beam: the light each rider gets from the others, and where in the picture
// it comes from.
typedef struct { float light[3], ux, uy; } Hit;
static void hits(const Stand at[RIDERS], Hit hit[RIDERS]) {
  for (int b = 0; b < RIDERS; b++) {
    hit[b] = (Hit){0};
    if (!at[b].seen) continue;
    float under;
    Spot on = {.x = at[b].wx, .y = at[b].wy, .h = ground(at[b].wx, at[b].wy, &under) ? under : at[b].wz};
    for (int a = 0; a < RIDERS; a++) {
      const Machine *m = &k_machine[s_who[a]];
      if (a == b || !at[a].seen) continue;
      float base = at[a].wz, below;
      bool road = ground(at[a].wx, at[a].wy, &below);
      if (s_bike[a].air && !road) continue;
      if (s_bike[a].air && below < base) base = below;
      float lamp = shine(m, &s_bike[a], on.x - at[a].wx, on.y - at[a].wy, at[b].wz - base + BODY_HIGH, ON_GROUND) * m->power * (s_night ? k_night_beam : 1) * k_side;
      if (lamp <= 0.004f || !reaches(at[a].wx, at[a].wy, base, base + m->high, &on)) continue;
      float dx = at[a].x - at[b].x, dy = at[a].y - at[b].y, far = sqrtf(dx * dx + dy * dy);
      for (int c = 0; c < 3; c++) hit[b].light[c] += lamp * m->colour[c];
      if (far > 0) hit[b].ux += lamp * dx / far, hit[b].uy += lamp * dy / far;
    }
    float n = sqrtf(hit[b].ux * hit[b].ux + hit[b].uy * hit[b].uy);
    if (n > 0) hit[b].ux /= n, hit[b].uy /= n;
  }
}

// The street lamps of a view, on at night: a glow at the lamp, and a pool of light under it.
// They are found on the track, not in the picture, so that a pool is there before its lamp
// has come into view.
static void street_lamps(int width, int top, int bottom, int w, int h) {
  const int mid = (top + bottom) / 2;
  const Post *post = &k_post[s_style];
  if (!post->piece || !s_known[mid]) return;
  const int ox = s_ox[mid] - g_opt.extra, oy = s_oy[mid] - mid; // of the picture's corner on the track
  int n = 0;
  for (int wy = (oy + top - post->drop - POOL_HIGH - PIECE) & ~(PIECE - 1); wy < oy + bottom + POOL_HIGH && n < LAMPS; wy += PIECE)
    for (int wx = (ox - POOL_WIDE - PIECE) & ~(PIECE - 1); wx < ox + width + POOL_WIDE && n < LAMPS; wx += PIECE) {
      if (wide_piece(wx, wy) != post->piece) continue;
      n++;
      const float lx = (float)(wx + post->x - ox), ly = (float)(wy + post->y - oy), py = ly + post->drop;
      int x0 = (int)(lx - POOL_WIDE) / CELL - 1, x1 = (int)(lx + POOL_WIDE) / CELL + 2;
      int y0 = (int)(ly - HEAD - top) / CELL - 1, y1 = (int)(py + POOL_HIGH - top) / CELL + 2;
      if (x0 < 0) x0 = 0;
      if (y0 < 0) y0 = 0;
      if (x1 > w) x1 = w;
      if (y1 > h) y1 = h;
      for (int cy = y0; cy < y1; cy++)
        for (int cx = x0; cx < x1; cx++) {
          float x = cx * CELL + CELL / 2 - lx, y = top + cy * CELL + CELL / 2, light = 0;
          float d = sqrtf(x * x + (y - ly) * (y - ly)) / HEAD;
          if (d < 1) light = k_head * (1 - d) * (1 - d);
          d = sqrtf(x * x / (POOL_WIDE * POOL_WIDE) + (y - py) * (y - py) / (POOL_HIGH * POOL_HIGH));
          if (d < 1) light += k_pool * (1 - d) * (1 - d) * (3 - 2 * (1 - d));
          if (light > 0) for (int c = 0; c < 3; c++) s_light[c][cy][cx] += light * k_lamp[c];
        }
    }
}

// One view: the whole picture, or one half of the split screen, whose lights stay in their half.
static void light_view(int width, int top, int bottom) {
  const int w = (width + CELL - 1) / CELL, h = (bottom - top + CELL - 1) / CELL;
  bool any = false, shaded = false;
  const u16 jet = s_jet < 0 ? LIGHT_NONE : LIGHT_OBJ << 8 | (128 + s_jet * 16 + SIGN_A);
  s_jet_pixels = s_jet_x = s_jet_y = 0;
  Stand at[RIDERS];
  stand(width, top, bottom, at);
  const int ox = s_ox[(top + bottom) / 2] - g_opt.extra, oy = s_oy[(top + bottom) / 2] - (top + bottom) / 2; // of the picture's corner on the track
  for (int c = 0; c < 3; c++) for (int y = 0; y < h; y++) memset(s_light[c][y], 0, w * sizeof(float));
  for (int y = 0; y < h; y++) memset(s_dark[y], 0, w * sizeof(float));
  for (int y = top; y < bottom; y++) {
    const u16 *tag = g_light_tag[y];
    const u32 *px = g_fb[y];
    for (int x = 0; x < width; x++) {
      if (tag[x] == LIGHT_NONE) continue;
      int cy = (y - top) / CELL, cx = x / CELL;
      if (tag[x] & LIGHT_SHADE) {
        s_dark[cy][cx] += 1.0f / (CELL * CELL);
        shaded = true;
      }
      if (tag[x] == jet && y > at[s_jet].y - JET_BELOW) { s_jet_pixels++; s_jet_x += x; s_jet_y += y; }
      float k = WEIGHT(tag[x]), more = s_night ? dusk(tag[x], x + ox, y + oy) : 0;
      if (more > 0 && ROOMS) { // a lit room, whatever the glass looks like by day
        for (int c = 0; c < 3; c++) s_light[c][cy][cx] += more / (CELL * CELL) * k_pane[c] * k_pane[c];
        any = true;
        continue;
      }
      k += more;
      if (k == 0) continue;
      k /= CELL * CELL;
      s_light[0][cy][cx] += k * s_linear[px[x] >> 16 & 255];
      s_light[1][cy][cx] += k * s_linear[px[x] >> 8 & 255];
      s_light[2][cy][cx] += k * s_linear[px[x] & 255];
      any = true;
    }
  }
  for (int c = 0; c < 3 && any; c++) {
    for (int y = 0; y < h; y++) memcpy(s_wide[c][y], s_light[c][y], w * sizeof(float));
    blur(s_light[c], w, h, NEAR);
    blur(s_wide[c], w, h, FAR);
    for (int y = 0; y < h; y++)
      for (int x = 0; x < w; x++) s_light[c][y][x] = (k_near * s_light[c][y][x] + k_far * s_wide[c][y][x]) * (s_night ? k_night_glow : 1);
  }
  if (s_night) street_lamps(width, top, bottom, w, h);
  for (int c = 0; c < 3; c++)
    for (int y = 0; y < h; y++) {
      memcpy(s_air[c][y], s_light[c][y], w * sizeof(float));
      memcpy(s_wall[c][y], s_light[c][y], w * sizeof(float));
      memset(s_near[c][y], 0, w * sizeof(float));
    }
  footing(top, bottom, width, w, h);
  if (!beams(top, bottom, w, h, at) && !any && !shaded && !s_night) return; // beams have their shape already
  Hit hit[RIDERS];
  hits(at, hit);

  // Back to pixels, smoothly: every pixel lies between the centres of four cells.
  int x0[MAX_W];
  float fx[MAX_W];
  for (int x = 0; x < width; x++) {
    float cell = (x + 0.5f) / CELL - 0.5f;
    if (cell < 0) cell = 0;
    if (cell > w - 1) cell = (float)(w - 1);
    x0[x] = (int)cell < w - 1 ? (int)cell : w > 1 ? w - 2 : 0;
    fx[x] = w > 1 ? cell - x0[x] : 0;
  }
  for (int y = top; y < bottom; y++) {
    float cell = (y - top + 0.5f) / CELL - 0.5f;
    if (cell < 0) cell = 0;
    if (cell > h - 1) cell = (float)(h - 1);
    int y0 = (int)cell < h - 1 ? (int)cell : h > 1 ? h - 2 : 0, y1 = h > 1 ? y0 + 1 : y0;
    float fy = h > 1 ? cell - y0 : 0;
    const u16 *tag = g_light_tag[y];
    u32 *px = g_fb[y];
    for (int x = 0; x < width; x++) {
      // nothing there, or scenery in front of the track, which no light on the ground reaches
      const bool front = tag[x] & LIGHT_FRONT;
      if (front && (!s_night || tag[x] == LIGHT_NONE)) continue;
      if (LAYER(tag[x]) == LAYER_PANEL || LAYER(tag[x]) == LIGHT_PANEL) continue; // the counters are not in the scene
      int xa = x0[x], xb = w > 1 ? xa + 1 : xa;
      float l[3], most = 0, dark = 0;
      if (shaded && !front && LAYER(tag[x]) != LIGHT_OBJ) { // on the ground, not on who rides over it
        float up = s_dark[y0][xa] + (s_dark[y0][xb] - s_dark[y0][xa]) * fx[x];
        float down = s_dark[y1][xa] + (s_dark[y1][xb] - s_dark[y1][xa]) * fx[x];
        dark = (up + (down - up) * fy) * 1.25f; // a soft edge: the cells have blunted its middle
        if (dark > 1) dark = 1;
      }
      // a rider: not what lies on the ground behind it, but what its own lamp glows and what hits it from the others
      const int rider = LAYER(tag[x]) == LIGHT_OBJ && (tag[x] & 0xff) >= 128 && (tag[x] & 0xff) < 128 + 16 * RIDERS ? ((tag[x] & 0xff) - 128) >> 4 : -1;
      const bool known = rider >= 0 && at[rider].seen;
      float side = 0, glint = 0;
      if (known) {
        const Machine *m = &k_machine[s_who[rider]];
        side = 0.5f + ((x - at[rider].x) * hit[rider].ux + (y - (at[rider].y - MIDDLE)) * hit[rider].uy) / (2 * ROUND);
        side = side < 0 ? 0 : side > 1 ? 1 : side * side * (3 - 2 * side);
        side = k_away + (1 - k_away) * side;
        glint = m->chrome >> (tag[x] & 15) & 1 ? 1 : m->metal >> (tag[x] & 15) & 1 ? k_dull : 0;
      }
      for (int c = 0; c < 3; c++) {
        const float (*from)[CW] = front || known ? s_air[c] : LAYER(tag[x]) == LAYER_OVER ? s_wall[c] : s_light[c];
        float up = from[y0][xa] + (from[y0][xb] - from[y0][xa]) * fx[x];
        float down = from[y1][xa] + (from[y1][xb] - from[y1][xa]) * fx[x];
        l[c] = up + (down - up) * fy;
        if (known) {
          up = s_near[c][y0][xa] + (s_near[c][y0][xb] - s_near[c][y0][xa]) * fx[x];
          down = s_near[c][y1][xa] + (s_near[c][y1][xb] - s_near[c][y1][xa]) * fx[x];
          l[c] += up + (down - up) * fy + hit[rider].light[c] * side;
        }
        if (l[c] > most) most = l[c];
      }
      if (most < 0.004f && dark < 0.004f && !s_night) continue;
      const bool lamp = s_night && dusk(tag[x], x + ox, y + oy) > 0, room = lamp && ROOMS;
      const bool shines = WEIGHT(tag[x]) > 0 || lamp;
      float gain = 1 / (1 + k_knee * most);
      if (shines) gain *= k_self;
      u32 out = 0;
      for (int c = 0; c < 3; c++) {
        float v0 = (float)(px[x] >> (16 - 8 * c) & 255) * (1 - k_shadow * dark), lit = l[c] * gain;
        if (room) v0 = (float)((px[x] >> 16 & 255) + (px[x] >> 8 & 255) + (px[x] & 255)) / 3 * k_pane[c] * k_pane_gain;
        const float answer = (s_night ? k_night_lit : k_lit) * (1 + k_polish * glint), air = ((known ? k_haze_rider : k_haze) + k_glint * glint) * 255;
        int v = (int)(s_night ? v0 * ((shines ? 1 : LAYER(tag[x]) == LIGHT_OBJ ? k_night_riders[c] : k_night[c]) + lit * answer) + lit * air + 0.5f : v0 + v0 * lit * answer + lit * air + 0.5f);
        out |= (u32)(v > 255 ? 255 : v) << (16 - 8 * c);
      }
      px[x] = out;
    }
  }
}

void lights_apply(int width, int height) {
  if (!wide_scene()) { // the palette only means this while a track is on the screen
    memset(s_who, SOMEONE, sizeof s_who);
    return;
  }
  int style = (g.wram[COURSE] | g.wram[COURSE + 1] << 8) / PER_STYLE;
  survey();
  s_night = g_opt.night && g.wram[GAME] == RACING && style < STYLES; // not behind the letters of the title
  if (style != s_style) set_style(style);
  // Who rides in which place: rider k has the sprite palette k. A hit changes the colours for
  // a moment; the rider stays who it was.
  s_jet = -1;
  for (int k = 0; k < RIDERS; k++) {
    for (int who = 0; who < SOMEONE; who++)
      if (g.cgram[128 + k * 16 + SIGN_A] == k_machine[who].sign[0] && g.cgram[128 + k * 16 + SIGN_B] == k_machine[who].sign[1]) s_who[k] = (u8)who;
    if (s_who[k] == KARBUNKLE && s_bike[k].on && s_bike[k].air && g.cgram[128 + k * 16 + SIGN_A] == k_machine[KARBUNKLE].sign[0]) s_jet = k;
  }
  if (wide_split()) {
    light_view(width, 0, height / 2);
    light_view(width, height / 2, height);
  } else light_view(width, 0, height);
}
