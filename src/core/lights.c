// The game paints its lamps, flames and explosions, and none of them lights anything. Here they
// do: what shines is found in the finished picture by its place in the palette, its light is
// spread out, and the picture around it gets brighter in the colour of that light. The bikes
// get what the game never gave them: a headlight, a brake light, and a shadow that is one.
// Their light lies on the ground and stops at walls: the game's own map of the track says
// where those are.
//
// Nothing of this reaches the game. It is a step after the PPU, on the picture alone.
#include <math.h>
#include <string.h>
#include "lights.h"
#include "widescreen.h"

u16 g_light_tag[MAX_H][MAX_W];

enum { CELL = 4, CW = MAX_W / CELL + 1, CH = MAX_H / CELL + 1 }; // the light is kept in cells of 4 x 4 pixels
enum { NEAR = 1, FAR = 5 };          // how far it spreads, in cells: a halo around the lamp, and the room it lights
enum { LAYER_PANEL = 2, COURSE = 0xa0, PER_STYLE = 6, STYLES = 5 };
static const float k_near = 3.0f, k_far = 10.0f; // how much of each
static const float k_lit = 1.0f;     // how much a surface answers to the light
static const float k_haze = 0.25f;   // and how much of it hangs in the air
static const float k_self = 0.35f;   // on what shines itself, so that a flame keeps its drawing
static const float k_knee = 0.5f;    // tames a large explosion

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
// Sprites, on every track: fire and explosions, the electric blue, and the row that flickers for lightning.
static const u8 k_sprites[] = {232, 233, 234, 236, 237, 238, 239, 241, 242, 243, 244, 245, 246, 247, 248, 249, 250};

// The riders. The game keeps two records of 0x50 bytes for each of the six; its places are
// those of the track seen from above, which the picture shows turned by 45 degrees and
// flattened: to the right is x + y, down is (y - x) / 2, and a rider's height lifts it, a
// pixel for each step. A bike is about 34 long.
enum { RIDERS = 6, BODY = 0x700, BIKE = 0x1780, RECORD = 0x50, HORIZON = 1024 };
enum { AT = 0x08, HEIGHT = 0x14, ACT = 0x24, FACING = 0x22, AHEAD = 8, GROUND = 1, IN_AIR = 2 };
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
} Machine;
static const Machine k_machine[] = {
  {{0x1dd8, 0x50e3}, 1, 0, 15, 13, 132, 0.40f, 1.00f, {0.42f, 0.50f, 0.66f}, 1.0f},  // one big round lamp with blue glass, high on the fork
  {{0x1cff, 0x4cc8}, 1, 0, 19, 10, 122, 0.34f, 0.90f, {0.52f, 0.52f, 0.54f}, 0.9f},  // a white lamp far out on the long fork
  {{0x4ce7, 0x7def}, 1, 0, 13, 12, 146, 0.26f, 1.05f, {0.58f, 0.53f, 0.36f}, 1.3f},  // a lamp in the fairing with a long, narrow beam; a big red rear light
  {{0x110c, 0x04e2}, 2, 12, 12, 28, 84, 0.50f, 0.80f, {0.80f, 0.16f, 0.10f}, 0},     // two red lamps on the front of the tub, which floats high
  {{0x1172, 0x18da}, 1, 0, 24, 8, 92, 0.30f, 0.70f, {0.62f, 0.40f, 0.15f}, 0.5f},    // a small old lamp at the end of a very long fork
  {{0x0efe, 0x40f9}, 2, 14, 10, 5, 98, 0.40f, 0.80f, {0.62f, 0.52f, 0.12f}, 0},      // two round yellow globes at the front of the walker, low: wide light
  {{0, 0}, 1, 0, 12, 10, 124, 0.36f, 1.00f, {0.50f, 0.47f, 0.38f}, 1.0f},            // not known, as while a hit changes its colours for the first time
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
typedef struct { float x, y, h; } Spot; // the ground a cell of the picture shows; h NOWHERE: none
static Spot s_spot[CH][CW];
static u8 s_solved[CH][CW];

static float s_weight[LIGHT_LAYERS][256];
#define LAYER(tag) ((tag) >> 8 & 7)
#define WEIGHT(tag) s_weight[LAYER(tag)][(tag) & 0xff]
static int s_style = -1;
static float s_linear[256];
static float s_light[3][CH][CW], s_wide[3][CH][CW];

static void set_style(int style) {
  memset(s_weight, 0, sizeof s_weight);
  if (style >= 0 && style < STYLES)
    for (int i = 0; i < 8 && k_style[style][i].weight; i++) s_weight[0][k_style[style][i].index] = k_style[style][i].weight / 16.0f;
  for (unsigned i = 0; i < sizeof k_sprites; i++) s_weight[LIGHT_OBJ][k_sprites[i]] = 1;
  if (!s_linear[255]) for (int i = 0; i < 256; i++) s_linear[i] = (i / 255.0f) * (i / 255.0f);
  s_style = style;
}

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

// The ground a cell of the picture shows. A point of the picture is a line through the track,
// from high and near to low and far: the first ground it meets is what is seen. A wall or the
// side of a step in its way means the cell shows no ground.
static const Spot *spot(int cx, int cy, float x, float y) {
  Spot *s = &s_spot[cy][cx];
  if (s_solved[cy][cx]) return s;
  s_solved[cy][cx] = 1;
  s->h = NOWHERE;
  for (float h = (float)s_high; h >= s_low; h -= STEP) {
    float at, tx = x / 2 - (y + h), ty = x / 2 + (y + h);
    if (!ground(tx, ty, &at)) {
      if (at > h) break;
      continue;
    }
    if (at < h - STEP / 2) continue;
    if (at > h + STEP * 1.5f) break;
    s->x = x / 2 - (y + at);
    s->y = x / 2 + (y + at);
    s->h = at;
    if (ground(s->x, s->y, &at)) s->h = at;
    break;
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
    const u8 *body = g.wram + BODY + k * RECORD, *bike = g.wram + BIKE + k * RECORD;
    Bike *b = &s_next[k], was = *b;
    int act = word(body + ACT);
    b->on = act != 0;
    b->x = place(body + AT);
    b->y = place(body + AT + 4);
    b->air = act == IN_AIR;
    b->z = (float)word(body + HEIGHT);
    float turn = (word(bike + FACING) - AHEAD) * (6.2831853f / 256);
    b->hx = cosf(turn);
    b->hy = sinf(turn);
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

// The headlights and brake lights of a view, onto its cells. A beam lies on the ground: every
// cell is asked which ground it shows, and the beam's shape is worked out there, on the track
// as seen from above. So the picture's slant comes by itself, a beam climbs a ramp, and what
// is no ground stays dark, as does the ground behind a wall.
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
    y1 += base - s_low < 64 ? base - s_low : 64;
    int cx0 = (int)(x0 / CELL) - 1, cx1 = (int)(x1 / CELL) + 2, cy0 = (int)((y0 - top) / CELL) - 1, cy1 = (int)((y1 - top) / CELL) + 2;
    if (cx0 < 0) cx0 = 0;
    if (cy0 < 0) cy0 = 0;
    if (cx1 > w) cx1 = w;
    if (cy1 > h) cy1 = h;
    for (int cy = cy0; cy < cy1; cy++)
      for (int cx = cx0; cx < cx1; cx++) {
        float px = cx * CELL + CELL / 2, py = top + cy * CELL + CELL / 2;
        float lamp = 0, glow = 0, brake = 0, jet = 0;
        // the lamps themselves, on the machine: a small glow where each sits
        for (int i = 0; i < m->lamps; i++) {
          float side = m->lamps > 1 ? (i ? m->apart : -m->apart) / 2 : 0;
          float lx = m->ahead * now->hx + side * now->hy, ly = m->ahead * now->hy - side * now->hx;
          float gu = px - sx - (lx + ly), gv = py - sy - ((ly - lx) / 2 - m->high), d = sqrtf(gu * gu + gv * gv) / 9;
          if (d < 1) glow += 0.6f * (1 - d) * (1 - d);
        }
        const Spot *s = road ? spot(cx, cy, px + ox, py + oy) : NULL;
        if (s && s->h != NOWHERE) {
          float tx = s->x - at[k].wx, ty = s->y - at[k].wy, drop = base - s->h;
          float along = tx * now->hx + ty * now->hy, across = tx * now->hy - ty * now->hx;
          for (int i = 0; i < m->lamps; i++) {
            float side = m->lamps > 1 ? (i ? m->apart : -m->apart) / 2 : 0;
            // the beam meets the road the further ahead, the higher the lamp sits
            float a = along - m->ahead - m->high * 0.8f, off = across - side;
            if (off < 0) off = -off;
            if (a > 0 && a < m->reach) {
              float part = a / m->reach, edge = 1 - off / (4 + a * m->spread), start = part * 12, fade = 1 - part;
              if (edge > 0) lamp += (now->air ? 0.5f : 1) * edge * edge * (3 - 2 * edge) * fade * sqrtf(fade) * (start < 1 ? start : 1);
            }
          }
          if (drop > 8) lamp *= drop < 48 ? 1 - (drop - 8) / 40 : 0; // ground far below gets little of it
          if (lamp > 0.004f && !reaches(at[k].wx, at[k].wy, base, base + m->high, s)) lamp = 0;
          if (across < 0) across = -across;
          if (drop > -12 && drop < 12) {
            if (now->brake && m->brake > 0 && along < 0) {
              float d = sqrtf((along + REAR) * (along + REAR) + across * across) / 18;
              if (d < 1) brake = m->brake * (1 - d) * (1 - d) * now->brake / BRAKE_FRAMES;
            }
          }
        }
        if (k == s_jet && s_jet_pixels >= JET_PIXELS / 4) { // around the middle of the flame, no further than the legs
          float gu = (px - (float)s_jet_x / s_jet_pixels) / JET_WIDE, gv = (py - (float)s_jet_y / s_jet_pixels) / JET_HIGH, d = sqrtf(gu * gu + gv * gv);
          if (d < 1) jet = (1 - d) * (1 - d) * (s_jet_pixels < JET_PIXELS ? (float)s_jet_pixels / JET_PIXELS : 1);
        }
        lamp = (lamp + glow) * m->power;
        if (lamp <= 0 && brake <= 0 && jet <= 0) continue;
        for (int c = 0; c < 3; c++) s_light[c][cy][cx] += lamp * m->colour[c] + brake * k_brake[c] + jet * k_jet[c];
        any = true;
      }
  }
  return any;
}

// One view: the whole picture, or one half of the split screen, whose lights stay in their half.
static void light_view(int width, int top, int bottom) {
  const int w = (width + CELL - 1) / CELL, h = (bottom - top + CELL - 1) / CELL;
  bool any = false, shaded = false;
  const u16 jet = s_jet < 0 ? LIGHT_NONE : LIGHT_OBJ << 8 | (128 + s_jet * 16 + SIGN_A);
  s_jet_pixels = s_jet_x = s_jet_y = 0;
  Stand at[RIDERS];
  stand(width, top, bottom, at);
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
      float k = WEIGHT(tag[x]);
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
      for (int x = 0; x < w; x++) s_light[c][y][x] = k_near * s_light[c][y][x] + k_far * s_wide[c][y][x];
  }
  if (!beams(top, bottom, w, h, at) && !any && !shaded) return; // beams have their shape already

  // Back to pixels, smoothly: every pixel lies between the centres of four cells.
  int x0[MAX_W];
  float fx[MAX_W];
  for (int x = 0; x < width; x++) {
    float at = (x + 0.5f) / CELL - 0.5f;
    if (at < 0) at = 0;
    if (at > w - 1) at = (float)(w - 1);
    x0[x] = (int)at < w - 1 ? (int)at : w > 1 ? w - 2 : 0;
    fx[x] = w > 1 ? at - x0[x] : 0;
  }
  for (int y = top; y < bottom; y++) {
    float at = (y - top + 0.5f) / CELL - 0.5f;
    if (at < 0) at = 0;
    if (at > h - 1) at = (float)(h - 1);
    int y0 = (int)at < h - 1 ? (int)at : h > 1 ? h - 2 : 0, y1 = h > 1 ? y0 + 1 : y0;
    float fy = h > 1 ? at - y0 : 0;
    const u16 *tag = g_light_tag[y];
    u32 *px = g_fb[y];
    for (int x = 0; x < width; x++) {
      if (tag[x] & LIGHT_FRONT) continue; // nothing there, or scenery in front of the track, which no light on it reaches
      if (LAYER(tag[x]) == LAYER_PANEL || LAYER(tag[x]) == LIGHT_PANEL) continue; // the counters are not in the scene
      int xa = x0[x], xb = w > 1 ? xa + 1 : xa;
      float l[3], most = 0, dark = 0;
      if (shaded && LAYER(tag[x]) != LIGHT_OBJ) { // on the ground, not on who rides over it
        float up = s_dark[y0][xa] + (s_dark[y0][xb] - s_dark[y0][xa]) * fx[x];
        float down = s_dark[y1][xa] + (s_dark[y1][xb] - s_dark[y1][xa]) * fx[x];
        dark = (up + (down - up) * fy) * 1.25f; // a soft edge: the cells have blunted its middle
        if (dark > 1) dark = 1;
      }
      for (int c = 0; c < 3; c++) {
        float up = s_light[c][y0][xa] + (s_light[c][y0][xb] - s_light[c][y0][xa]) * fx[x];
        float down = s_light[c][y1][xa] + (s_light[c][y1][xb] - s_light[c][y1][xa]) * fx[x];
        l[c] = up + (down - up) * fy;
        if (l[c] > most) most = l[c];
      }
      if (most < 0.004f && dark < 0.004f) continue;
      float gain = 1 / (1 + k_knee * most);
      if (WEIGHT(tag[x]) > 0) gain *= k_self;
      u32 out = 0;
      for (int c = 0; c < 3; c++) {
        float v0 = (float)(px[x] >> (16 - 8 * c) & 255) * (1 - k_shadow * dark), lit = l[c] * gain;
        int v = (int)(v0 + v0 * lit * k_lit + lit * k_haze * 255 + 0.5f);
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
