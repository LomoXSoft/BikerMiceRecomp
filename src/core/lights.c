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
#include <stdlib.h>
#include <string.h>
#include "lights.h"
#include "chase.h"
#include "crew.h"
#include "widescreen.h"

PER_VIEW u16 (*g_light_tag_room)[MAX_H][MAX_W];
PER_VIEW u8 (*g_light_under_room)[MAX_H][MAX_W];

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
enum { CITY = 0, BEACH = 1 };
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
// On the beach the last of those palettes belongs to the dolphins, and water that splashes is
// drawn in the blue of the electric: neither is a light. The splashes go by their pieces.
enum { DOLPHINS = 240, SPARKS = 6 };
static const u16 k_splash[] = {0x0ca, 0x0cc, 0x0ee, 0x106, 0x12a, 0x140, 0x14e};

// The riders. The game keeps two records of 0x50 bytes for each of the six; its places are
// those of the track seen from above, which the picture shows turned by 45 degrees and
// flattened: to the right is x + y, down is (y - x) / 2, and a rider's height lifts it, a
// pixel for each step. A bike is about 34 long.
enum { RIDERS = 6, BODY = 0x700, RECORD = 0x50, HORIZON = 1024 };
enum { POSE = 0x00, AT = 0x08, HEIGHT = 0x14, ACT = 0x24, FACING = 0x26, LIFT = 0x4e, AHEAD = 8, GROUND = 1, IN_AIR = 2, SUNK = 3, BURNT = 8 };
enum { REACH = 150, REAR = 15, BRAKE_FRAMES = 10, PACES = 5, JUMP = 48 };

// The six machines, each with the lamps its drawing has. Whoever rides in a place has brought
// their colours into its sprite palette, and two of those tell who it is.
enum { SIGN_A = 11, SIGN_B = 9 };
enum { THROTTLE, MODO, VINNIE, LIMBURGER, GREASE_PIT, KARBUNKLE, SOMEONE };
// A bike has more drawings than the sixteen: for each way it looks there is one that leans into
// a turn to the left, one to the right, one in the air, and two reared up on the back wheel,
// half and full. The game says which one it shows, and mirrors some. The lamp is somewhere else in
// each: these are read off the drawings as well, as the game has them before it mirrors them.
typedef struct { u16 drawing; s8 x, y; u8 reared; } Lamp; // reared: 0, HALF_UP or FULL_UP
enum { HALF_UP = 1, FULL_UP = 2, MIRROR = -2, MIRRORED = 0x40 }; // a mirrored drawing has x at MIRROR - x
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
  const Lamp *poses;         // where its lamp is in each drawing the game has of it, if that is known
  int count;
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
static const Lamp k_throttle_poses[] = {
  {0x4000, 1, -25, 0}, {0x400a, 6, -24, 0}, {0x4014, 10, -22, 0}, {0x4022, 13, -20, 0}, {0x4030, 13, -18, 0},
  {0x4040, 11, -16, 0}, {0x404e, 9, -13, 0}, {0x405c, 5, -12, 0}, {0x4068, 0, -11, 0}, {0x4074, -7, -12, 0},
  {0x4080, -11, -13, 0}, {0x408e, -13, -16, 0}, {0x409c, -15, -18, 0}, {0x40ac, -12, -21, 0}, {0x40ba, -9, -23, 0},
  {0x40c8, -4, -24, 0}, {0x40d2, -8, -25, 0}, {0x40e6, 11, -24, 0}, {0x40fa, 1, -33, 1}, {0x4104, 1, -31, 2},
  {0x410e, 1, -24, 0}, {0x4122, -1, -25, 0}, {0x413a, 9, -24, 0}, {0x4150, 1, -33, 1}, {0x415a, -3, -31, 2},
  {0x4164, 5, -24, 0}, {0x4178, 5, -24, 0}, {0x4192, 12, -21, 0}, {0x41aa, 3, -32, 1}, {0x41b8, -4, -32, 2},
  {0x41c6, 11, -22, 0}, {0x41de, 9, -22, 0}, {0x41fa, 14, -18, 0}, {0x4212, 5, -31, 1}, {0x421e, -4, -32, 2},
  {0x422a, 13, -20, 0}, {0x4244, 13, -22, 0}, {0x4262, 12, -14, 0}, {0x427a, 2, -28, 1}, {0x4288, -5, -32, 2},
  {0x4294, 16, -16, 0}, {0x42ac, 15, -18, 0}, {0x42ca, 9, -11, 0}, {0x42e2, 4, -29, 1}, {0x42f0, -5, -35, 2},
  {0x42fe, 14, -13, 0}, {0x4318, 16, -15, 0}, {0x4330, 1, -8, 0}, {0x4348, 3, -28, 1}, {0x4354, -3, -35, 2},
  {0x4362, 10, -10, 0}, {0x437c, 14, -13, 0}, {0x4394, -5, -9, 0}, {0x43ac, 1, -27, 1}, {0x43b8, -2, -36, 2},
  {0x43c4, 6, -8, 0}, {0x43da, 10, -10, 0}, {0x43f2, -12, -10, 0}, {0x440a, 0, -22, 1}, {0x4414, 0, -27, 2},
  {0x4420, -1, -9, 0},
};
static const Lamp k_modo_poses[] = {
  {0x448c, 0, -26, 0}, {0x4496, 5, -22, 0}, {0x44a0, 7, -24, 0}, {0x44ac, 10, -21, 0}, {0x44b8, 9, -19, 0},
  {0x44c6, 10, -16, 0}, {0x44d2, 6, -14, 0}, {0x44e0, 3, -12, 0}, {0x44ec, 0, -13, 0}, {0x44f8, -3, -12, 0},
  {0x4504, -6, -14, 0}, {0x4512, -10, -16, 0}, {0x451e, -9, -19, 0}, {0x452c, -10, -21, 0}, {0x4538, -7, -24, 0},
  {0x4544, -5, -22, 0}, {0x454e, -8, -24, 0}, {0x4562, 9, -24, 0}, {0x4576, 0, -30, 1}, {0x457e, 0, -31, 2},
  {0x459e, -4, -21, 0}, {0x45b6, 5, -22, 0}, {0x45c6, 0, -26, 1}, {0x45d0, -1, -28, 2}, {0x45f0, 4, -23, 0},
  {0x4608, 14, -16, 0}, {0x461c, 1, -26, 1}, {0x4628, -5, -29, 2}, {0x4634, 5, -22, 0}, {0x464a, 6, -23, 0},
  {0x466a, 8, -17, 0}, {0x4682, 2, -26, 1}, {0x4690, -6, -32, 2}, {0x46a0, 9, -16, 0}, {0x46bc, 9, -22, 0},
  {0x46dc, 10, -12, 0}, {0x46f6, 1, -27, 1}, {0x4704, -8, -33, 2}, {0x4714, 7, -20, 0}, {0x4732, 14, -18, 0},
  {0x4750, 6, -9, 0}, {0x4768, 2, -26, 1}, {0x4776, -5, -34, 2}, {0x4786, 10, -15, 0}, {0x47a2, 12, -14, 0},
  {0x47c2, 0, -9, 0}, {0x47ce, 7, -14, 0}, {0x47da, 2, -25, 1}, {0x47e6, -4, -34, 2}, {0x4810, 11, -11, 0},
  {0x4828, -6, -8, 0}, {0x4840, 1, -24, 1}, {0x484a, -4, -34, 2}, {0x486e, 9, -10, 0}, {0x4886, -9, -10, 0},
  {0x489e, 0, -25, 1}, {0x48a6, 0, -34, 2},
};
static const Lamp k_vinnie_poses[] = {
  {0x492e, 0, -20, 0}, {0x4936, 7, -20, 0}, {0x4940, 13, -16, 0}, {0x494c, 16, -14, 0}, {0x495c, 17, -11, 0},
  {0x496a, 14, -8, 0}, {0x4978, 13, -3, 0}, {0x4986, 7, -2, 0}, {0x4992, -1, -4, 0}, {0x499a, -8, -2, 0},
  {0x49a6, -16, -3, 0}, {0x49b4, -17, -8, 0}, {0x49c2, -19, -11, 0}, {0x49d0, -18, -14, 0}, {0x49e0, -15, -16, 0},
  {0x49ec, -7, -20, 0}, {0x49f6, -3, -17, 0}, {0x4a0a, 2, -17, 0}, {0x4a1e, 0, -27, 1}, {0x4a26, 0, -29, 2},
  {0x4a40, -2, -17, 0}, {0x4a56, 8, -18, 0}, {0x4a68, 5, -26, 1}, {0x4a72, 1, -29, 2}, {0x4a90, 6, -15, 0},
  {0x4aa8, 16, -10, 0}, {0x4abc, 8, -25, 1}, {0x4aca, 1, -29, 2}, {0x4aec, 10, -13, 0}, {0x4b06, 18, -8, 0},
  {0x4b1a, 10, -23, 1}, {0x4b2a, 0, -30, 2}, {0x4b52, 15, -11, 0}, {0x4b6e, 18, -3, 0}, {0x4b84, 9, -21, 1},
  {0x4b94, 0, -29, 2}, {0x4bc2, 16, -8, 0}, {0x4bdc, 10, -4, 0}, {0x4bf4, 8, -19, 1}, {0x4c04, -1, -28, 2},
  {0x4c2c, 15, -3, 0}, {0x4c46, 7, 0, 0}, {0x4c5c, 7, -16, 1}, {0x4c68, 0, -27, 2}, {0x4c90, 11, -3, 0},
  {0x4ca4, 1, 2, 0}, {0x4cb4, 3, -16, 1}, {0x4cbe, -1, -28, 2}, {0x4cde, 4, -2, 0}, {0x4cf2, -7, -2, 0},
  {0x4d06, -1, -16, 1}, {0x4d0e, -1, -28, 2},
};
static const Lamp k_grease_pit_poses[] = {
  {0x4e80, -2, -5, 0}, {0x4e8a, 7, -6, 0}, {0x4e92, 13, -8, 0}, {0x4e98, 17, -12, 0}, {0x4ea2, 19, -15, 0},
  {0x4eaa, 18, -19, 0}, {0x4eb4, 15, -21, 0}, {0x4ebc, 7, -24, 0}, {0x4ec2, 0, -28, 0}, {0x4ee4, 13, -7, 0},
  {0x4eec, 18, -10, 0}, {0x4f1a, 0, -19, 1}, {0x4f26, 4, -19, 1}, {0x4f2a, 9, -21, 1}, {0x4f30, 13, -23, 1},
  {0x4f38, 13, -26, 1}, {0x4f42, 12, -29, 1}, {0x4f4c, 9, -31, 1}, {0x4f54, 4, -33, 1}, {0x4f5c, 1, -33, 1},
  {0x4f66, 0, -28, 2}, {0x4f72, 1, -29, 2}, {0x4f76, 3, -28, 2}, {0x4f7e, 3, -30, 2}, {0x4f86, 5, -28, 2},
  {0x4f8e, 3, -31, 2}, {0x4f98, 2, -30, 2}, {0x4fa0, 1, -32, 2}, {0x4fa8, 1, -32, 2},
};
#define POSES(of) of, (int)(sizeof of / sizeof *of)
static const Machine k_machine[] = {
  {{0x1dd8, 0x50e3}, 1, 0, 13, 19, 132, 0.40f, 1.00f, {0.42f, 0.50f, 0.66f}, 1.0f, 0x0006, 0x0008, k_throttle_lamp, false, POSES(k_throttle_poses)}, // one big round lamp with blue glass, at the side of the fork
  {{0x1cff, 0x4cc8}, 1, 0, 6, 17, 122, 0.34f, 0.90f, {0.52f, 0.52f, 0.54f}, 0.9f, 0x0002, 0x0004, NULL, false, POSES(k_modo_poses)}, // a white lamp at the top of the long fork, below the handlebars
  {{0x4ce7, 0x7def}, 1, 0, 17, 10, 146, 0.26f, 1.05f, {0.58f, 0.53f, 0.36f}, 1.3f, 0x0020, 0x0008, k_vinnie_lamp, false, POSES(k_vinnie_poses)}, // a lamp in the tip of the fairing with a long, narrow beam; a big red rear light
  {{0x110c, 0x04e2}, 2, 8, 12, 22, 84, 0.50f, 0.80f, {0.80f, 0.16f, 0.10f}, 0, 0x0020, 0x0010, k_limburger_lamp, true, NULL, 0}, // two red lamps on the front of the tub, which floats
  {{0x1172, 0x18da}, 1, 0, 15, 15, 92, 0.30f, 0.70f, {0.62f, 0.40f, 0.15f}, 0.5f, 0x0100, 0x0080, NULL, false, POSES(k_grease_pit_poses)}, // a small old lamp half way down a very long fork
  {{0x0efe, 0x40f9}, 2, 8.5f, 11, 16, 98, 0.40f, 0.80f, {0.62f, 0.52f, 0.12f}, 0, 0, 0x0400, k_karbunkle_lamp, false, NULL, 0}, // two round yellow globes at the front of the walker, as high as its legs: wide light
  {{0, 0}, 1, 0, 12, 12, 124, 0.36f, 1.00f, {0.50f, 0.47f, 0.38f}, 1.0f, 0, 0, NULL, false, NULL, 0}, // not known, as while a hit changes its colours for the first time
};
static PER_VIEW u8 s_who[6] = {SOMEONE, SOMEONE, SOMEONE, SOMEONE, SOMEONE, SOMEONE};
static PER_VIEW const Lamp *s_pose[6]; // the drawing each shows, NULL if its lamp is not known in it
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
  u16 pose;              // which drawing the game shows of it, by the game's own name for it
  bool mirrored;
  float lift;            // how high it floats, if it does
  float pace[PACES];
  int brake;
} Bike;
// The game works on the next picture while the PPU draws this one, so the riders are read
// when it has finished: where they will be, where they are in this picture, and before it.
static PER_VIEW Bike s_next[RIDERS], s_bike[RIDERS], s_before[RIDERS];
static PER_VIEW int s_ox[MAX_H], s_oy[MAX_H];
static PER_VIEW bool s_known[MAX_H];
PER_VIEW float g_light_back; // this picture lies so far back towards the previous frame, 0 to 1
static PER_VIEW bool s_shadows; // the game's shadow sprite is what it is on a track
static PER_VIEW int s_jet = -1, s_jet_pixels, s_jet_x, s_jet_y; // Karbunkle in the air: which rider, and the pixels of the jet in this view: how many, and their places added up
static PER_VIEW float s_dark[CH][CW];

// The ground. The game keeps a map of its track for the riders, a byte for each patch of 16 by
// 16: the high half is its level in steps of 16, the low half what it is. 0 is no ground, and
// with a level a wall that high; 8 to 15 are slopes; the rest is flat. Level 15 is no level:
// a wall without end, or rough ground that lies as high as the road beside it.
enum { MAP = 0x10000, GRID = 128, PATCH = 16, NO_LEVEL = 15, SLOPE = 8, STEP = 4 };
#define NOWHERE (-10000.0f)
#define ENDLESS 10000.0f
static PER_VIEW u8 s_map[GRID * GRID];
static PER_VIEW s16 s_level[GRID * GRID]; // of each patch; below 0: no ground
static PER_VIEW int s_low, s_high = -1;   // the levels of this track
// What a cell of the picture shows: ground at x, y, as high as h, or none, h NOWHERE. Without
// ground it may show what stands at the far end of the road: so high above its foot, which is
// at wx, wy, on a road as high as wh, and looking the way nx, ny.
enum { NO_WALL, MAP_WALL, ROAD_END, TALL = 64 };
typedef struct { float x, y, h, wx, wy, wh, up, nx, ny; u8 wall; } Spot;
static PER_VIEW Spot (*p_spot)[CH][CW];
#define s_spot (*p_spot)
static PER_VIEW u8 s_solved[CH][CW];

static PER_VIEW float s_weight[LIGHT_LAYERS][256];
#define LAYER(tag) ((tag) >> 8 & 7)
#define WEIGHT(tag) ((tag) & LIGHT_DULL ? 0 : s_weight[LAYER(tag)][(tag) & 0xff])
static PER_VIEW int s_style = -1;
static PER_VIEW unsigned s_clock; // frames, for what moves by itself
static PER_VIEW float s_linear[256];
static PER_VIEW float s_light[3][CH][CW], s_wide[3][CH][CW];
static PER_VIEW float s_dusk[256]; // what the upper layer of the track adds at night
static PER_VIEW float s_air[3][CH][CW];  // the light without the beams, for what stands in front of the ground
static PER_VIEW float s_near[3][CH][CW]; // of the beams, what glows on the machines themselves
static PER_VIEW float s_wall[3][CH][CW]; // the light on what stands on the track
static PER_VIEW bool s_night;

static void set_style(int style) {
  memset(s_weight, 0, sizeof s_weight);
  if (style >= 0 && style < STYLES)
    for (int i = 0; i < 8 && k_style[style][i].weight; i++) s_weight[0][k_style[style][i].index] = k_style[style][i].weight / 16.0f;
  for (unsigned i = 0; i < sizeof k_sprites; i++)
    if (style != BEACH || k_sprites[i] < DOLPHINS) s_weight[LIGHT_OBJ][k_sprites[i]] = 1;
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
typedef struct { const u8 *map; const s16 *level; } Terrain;
static bool terrain_at(Terrain terrain, float x, float y, float *h) {
  int cx = (int)x >> 4, cy = (int)y >> 4;
  *h = NOWHERE;
  if (x < 0 || y < 0 || cx >= GRID || cy >= GRID) return false;
  int what = terrain.map[cy * GRID + cx], level = terrain.level[cy * GRID + cx];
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

static bool ground(float x, float y, float *h) {
  return terrain_at((Terrain){s_map, s_level}, x, y, h);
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
static bool clear_path(Terrain terrain, float x, float y, float base, float h, const Spot *to) {
  float dx = to->x - x, dy = to->y - y, last = base;
  int n = (int)(sqrtf(dx * dx + dy * dy) / (PATCH / 2));
  for (int i = 1; i < n; i++) {
    float t = (float)i / n, at;
    if (terrain_at(terrain, x + dx * t, y + dy * t, &at)) {
      if (at > last + 10) return false;
      last = at;
    } else if (at > h + (to->h - h) * t) return false;
  }
  return to->h <= last + 10;
}

static bool reaches(float x, float y, float base, float h, const Spot *to) {
  return clear_path((Terrain){s_map, s_level}, x, y, base, h, to);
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
  s_clock++;
  memcpy(s_before, s_bike, sizeof s_bike);
  memcpy(s_bike, s_next, sizeof s_bike);
  s_shadows = wide_scene() && shadow_drawn();
}

bool lights_shadow(int tile, int palette) { return s_shadows && tile == SHADOW_TILE && palette == SHADOW_PALETTE; }

bool lights_dull(int tile, int palette) { // asked while a frame is drawn, before lights_apply has seen which track it is
  if (palette != SPARKS || (g.wram[COURSE] | g.wram[COURSE + 1] << 8) / PER_STYLE != BEACH) return false;
  for (unsigned i = 0; i < sizeof k_splash / sizeof *k_splash; i++)
    if (tile == k_splash[i]) return true;
  return false;
}

void lights_end_frame(void) {
  for (int k = 0; k < RIDERS; k++) {
    const u8 *body = g.wram + BODY + k * RECORD;
    Bike *b = &s_next[k], was = *b;
    int act = word(body + ACT);
    // A rider that fell in the sea is gone until the crane has set it back on the track, and
    // one that a bomb caught is a heap of soot for a while: no lamp burns on either.
    b->on = act != 0 && act != SUNK && act != BURNT;
    b->x = place(body + AT);
    b->y = place(body + AT + 4);
    b->air = act == IN_AIR;
    b->z = (float)word(body + HEIGHT);
    // The way the machine looks, which is where its lamps shine. It is not always the way it
    // travels: in a turn it looks further round, and after a hit it spins. Its lamps sit where
    // its drawing has them, and that is one of sixteen.
    int facing = g_opt.chase ? chase_facing(k) : word(body + FACING) & 0xff;
    b->drawing = facing * DRAWINGS / 256;
    b->pose = (u16)word(body + POSE);
    b->mirrored = body[POSE + 2] & MIRRORED;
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

// The drawing a machine shows, if it is one of those its lamp is known in.
static const Lamp *pose_of(const Machine *m, const Bike *b) {
  for (int i = 0; i < m->count; i++)
    if (m->poses[i].drawing == b->pose) return &m->poses[i];
  return NULL;
}

void lights_line(int line) {
  s_known[line - 1] = wide_origin(0, line, &s_ox[line - 1], &s_oy[line - 1]);
}

// Where a lamp sits in the picture, from the point of the road its machine stands on.
static void lamp_at(const Machine *m, const Bike *b, int i, float *u, float *v) {
  const float side = m->lamps > 1 ? (i ? m->apart : -m->apart) / 2 : 0, lift = m->floats ? b->lift : 0;
  const Lamp *pose = s_pose[b - s_bike];
  float lx = side * b->py, ly = -side * b->px;
  if (pose) {
    *u = b->mirrored ? MIRROR - pose->x : pose->x;
    *v = pose->y;
  } else if (m->drawn) {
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
static PER_VIEW u8 s_kind[CH][CW];
static PER_VIEW s16 s_foot[CH][CW]; // the row of the floor below a cell that stands; below 0: none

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
static const float k_reared_back[] = {0, 5, 11}, k_reared_up[] = {0, 11, 15}, k_reared_climb[] = {0, 0.5f, 0.85f}; // by Lamp.reared
static float beam(const Machine *m, const Bike *now, const Lamp *pose, float tx, float ty, float up, float facing) {
  float along = tx * now->hx + ty * now->hy, across = tx * now->hy - ty * now->hx, lamp = 0;
  // A bike reared up on its back wheel carries its lamp further back and higher, and the lamp
  // looks up: the beam climbs as it goes, leaves the road, and meets what stands higher up.
  const int reared = pose ? pose->reared : 0;
  const float ahead = m->ahead - k_reared_back[reared], high = m->high + k_reared_up[reared], climb = k_reared_climb[reared];
  for (int i = 0; i < m->lamps; i++) {
    float side = m->lamps > 1 ? (i ? m->apart : -m->apart) / 2 : 0;
    // the beam meets the road the further ahead, the higher the lamp sits
    float a = along - ahead - m->high * 0.8f, off = across - side;
    if (off < 0) off = -off;
    if (a > 0 && a < m->reach) {
      float part = a / m->reach, rise = a * climb, over = up - high * (1 - part) - rise, round = 4 + a * m->spread, spot = 1;
      if (facing > 0) {
        float mid = up - high * (1 - part / 2) - rise, core = 1 - sqrtf(off * off + mid * mid) / (k_core * round + 3);
        spot = k_dome + (core > 0 ? k_spot * core * core * facing : 0);
      }
      if (over > 0) off = sqrtf(off * off + over * over);
      else if (climb > 0 && up < rise) off = sqrtf(off * off + (rise - up) * (rise - up)); // under a beam that climbs
      float edge = 1 - off / round, start = part * 12, fade = 1 - part;
      if (edge > 0) lamp += (now->air ? 0.5f : 1) * edge * edge * (3 - 2 * edge) * fade * sqrtf(fade) * (start < 1 ? start : 1) * spot;
    }
  }
  return lamp;
}

static float shine(const Machine *m, const Bike *now, float tx, float ty, float up, float facing) {
  return beam(m, now, s_pose[now - s_bike], tx, ty, up, facing);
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

static void spread(int w, int h) {
  for (int c = 0; c < 3; c++) {
    for (int y = 0; y < h; y++) memcpy(s_wide[c][y], s_light[c][y], w * sizeof(float));
    blur(s_light[c], w, h, NEAR);
    blur(s_wide[c], w, h, FAR);
    for (int y = 0; y < h; y++)
      for (int x = 0; x < w; x++) s_light[c][y][x] = (k_near * s_light[c][y][x] + k_far * s_wide[c][y][x]) * (s_night ? k_night_glow : 1);
  }
}

static inline u32 illuminate(u32 colour, const float l[3], float most, float dark, float glint, bool shines, bool room, bool sprite, bool known, bool night) {
  float gain = 1 / (1 + k_knee * most);
  if (shines) gain *= k_self;
  u32 out = 0;
  for (int c = 0; c < 3; c++) {
    float v0 = (float)(colour >> (16 - 8 * c) & 255) * (1 - k_shadow * dark), lit = l[c] * gain;
    if (room) v0 = (float)((colour >> 16 & 255) + (colour >> 8 & 255) + (colour & 255)) / 3 * k_pane[c] * k_pane_gain;
    const float answer = (night ? k_night_lit : k_lit) * (1 + k_polish * glint), air = ((known ? k_haze_rider : k_haze) + k_glint * glint) * 255;
    int v = (int)(night ? v0 * ((shines ? 1 : sprite ? k_night_riders[c] : k_night[c]) + lit * answer) + lit * air + 0.5f : v0 + v0 * lit * answer + lit * air + 0.5f);
    out |= (u32)(v > 255 ? 255 : v) << (16 - 8 * c);
  }
  return out;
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
  if (any) spread(w, h);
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
      px[x] = illuminate(px[x], l, most, dark, glint, shines, room, LAYER(tag[x]) == LIGHT_OBJ, known, s_night);
    }
  }
}

// The sea of the beach. The game draws it once and it never moves. Here it does: its own
// drawing sways a pixel or two, in slow waves that cross each other, and on the open water
// short wavelets come, drift and go. Where the game drew a shore, a line of foam runs up to it
// and falls back, and in daylight the open water glints. All of it holds to the track, not to the screen, and it
// is the sea alone: the ground of the beach is drawn with it, sand and water in one layer, so
// what is water is told by its place in the palette. Those places are the same on every beach,
// blue by day and purple at sunset.
enum { SWAY_A = 19, SWAY_B = 37, SWAY_C = 29, SWAY_D = 41, WAVELET_W = 16, WAVELET_H = 8, WAVELET_LIFE = 56 };
enum { FOAM = 47, DEEP_A = 43, DEEP_B = 92, FLAT_A = 45, FLAT_B = 61 }; // the lightest colour of the shore; the open sea, deep and shallow
enum { SURF = 11, SURF_A = 96, SURF_B = 144, SURF_EVERY = 140, OFFSHORE = 255, MAYBE = 254, SEEN = 253, SHORELINE = 10 };
enum { SEA = 1, PAINTED, PAINTED_RIM }; // what s_wet says // how far out the foam starts, in half pixels
enum { GLINT_W = 24, GLINT_H = 12, GLINT_LIFE = 12 };
static bool water(int i) { return (i >= 41 && i <= 47) || (i >= 61 && i <= 63) || (i >= 91 && i <= 95); }
static bool rim(int i) { return i == 46 || i == 47 || i == 62 || i == 63 || i == 94 || i == 95; } // the pale line the game draws along a shore
static bool open_sea(int i) { return i == DEEP_A || i == DEEP_B || i == FLAT_A || i == FLAT_B; }
static PER_VIEW u8 (*p_far)[MAX_H][MAX_W];
#define s_far (*p_far) // from the shore, in half pixels
static PER_VIEW int (*p_run)[MAX_H * MAX_W];
#define s_run (*p_run)
static u32 toward(u32 was, const float to[3], float part) {
  u32 out = was & 0xff000000;
  for (int k = 0; k < 3; k++) {
    const float v0 = (float)(was >> (16 - 8 * k) & 255);
    out |= (u32)(v0 + (to[k] - v0) * part + 0.5f) << (16 - 8 * k);
  }
  return out;
}
static PER_VIEW u32 (*p_sea)[MAX_H][MAX_W];
#define s_sea (*p_sea)
static PER_VIEW u8 (*p_wet)[MAX_H][MAX_W];
#define s_wet (*p_wet)

static int wrap(int a, int n) { return (a %= n) < 0 ? a + n : a; }
static int cell_of(int a, int n) { return a >= 0 ? a / n : -((-a + n - 1) / n); }
static u32 chance(int a, int b) {
  u32 x = (u32)a * 374761393u + (u32)b * 668265263u;
  x = (x ^ x >> 13) * 1274126177u;
  return x ^ x >> 16;
}

// Both cameras sample the same crossing waves in coordinates of the
// track artwork. In perspective the displaced colour has to come from
// the track itself, before the nearer objects are drawn over it.
struct LightWaves { float a[SWAY_A], b[SWAY_B], c[SWAY_C], d[SWAY_D]; int now; };
static PER_VIEW LightWaves s_waves;

static void swell(LightWaves *waves, float t) {
  waves->now = (int)t;
  for (int i = 0; i < SWAY_A; i++) waves->a[i] = 1.3f * sinf(6.2831853f * i / SWAY_A + t * 0.085f);
  for (int i = 0; i < SWAY_B; i++) waves->b[i] = 0.7f * sinf(6.2831853f * i / SWAY_B - t * 0.05f);
  for (int i = 0; i < SWAY_C; i++) waves->c[i] = 0.9f * sinf(6.2831853f * i / SWAY_C + t * 0.06f);
  for (int i = 0; i < SWAY_D; i++) waves->d[i] = 0.5f * sinf(6.2831853f * i / SWAY_D + t * 0.04f);
}

const LightWaves *lights_swell(void) {
  swell(&s_waves, (float)s_clock - g_light_back);
  return &s_waves;
}

int lights_wave(const LightWaves *waves, int ink, int u, int v, float *dx, float *dy) {
  const float a = waves->a[wrap(v, SWAY_A)] + waves->b[wrap(u + v, SWAY_B)];
  const float b = waves->c[wrap(u, SWAY_C)] + waves->d[wrap(u - 2 * v, SWAY_D)];
  *dx = 0.5f * a - b;
  *dy = 0.5f * a + b;
  if (rim(ink)) return (int)(45 + 20 * a);
  if (!open_sea(ink)) return 0;
  const int now = waves->now;
  const int cu = cell_of(u, WAVELET_W), cv = cell_of(v, WAVELET_H);
  const u32 h = chance(cu, cv);
  const int every = 150 + (h >> 4) % 120, age = (now + (h >> 12) % every) % every;
  const int x = u - cu * WAVELET_W - (int)((h >> 20) % (WAVELET_W - 6)) + (age >> 3);
  const int y = v - cv * WAVELET_H - (int)((h >> 26) % WAVELET_H);
  if (h % 5 < 2 && age < WAVELET_LIFE && !y && x >= 0 && x < 5)
    return age >= 16 && age < 40 ? 72 : 36;
  if (g_opt.night || h % 4) return 0;
  const int period = 50 + (h >> 4) % 90, since = now + (int)((h >> 12) % period), flash = since % period;
  if (flash >= GLINT_LIFE) return 0;
  const u32 where = chance((int)(h >> 8), since / period);
  const int dist = abs(u - cu * WAVELET_W - (int)(where % WAVELET_W)) +
                   abs(v - cv * WAVELET_H - (int)((where >> 8) % WAVELET_H));
  return !dist ? 220 - 28 * abs(5 - flash) : dist == 1 && flash >= 3 && flash <= 7 ? 96 : 0;
}

static void sea(int width, int top, int bottom) {
  const int mid = (top + bottom) / 2;
  if (!s_known[mid]) return;
  const int ox = s_ox[mid] - g_opt.extra, oy = s_oy[mid] - mid; // of the picture's corner on the track
  const float t = (float)s_clock - g_light_back;
  // A rock that stands in the sea is of the layer above, and the water around its foot is
  // painted into it, in the sea's own colours. That water stays as it is, but foam may cross it.
  u8 painted[256];
  for (int i = 0; i < 256; i++) {
    painted[i] = 0;
    for (int k = 41; k <= 47; k++)
      if (g.cgram[i] == g.cgram[k]) painted[i] = k >= 46 ? PAINTED_RIM : PAINTED;
  }
  bool any = false;
  for (int y = top; y < bottom; y++) {
    const u8 *under = g_light_under[y];
    const u16 *tag = g_light_tag[y];
    for (int x = 0; x < width; x++) {
      s_wet[y][x] = water(under[x]) ? SEA : tag[x] != LIGHT_NONE && LAYER(tag[x]) == 0 ? painted[tag[x] & 255] : 0;
      any |= s_wet[y][x] == SEA;
    }
    memcpy(s_sea[y], g_fb[y], width * sizeof(u32));
  }
  if (!any) return;
  LightWaves waves;
  swell(&waves, t);
  const float *a = waves.a, *b = waves.b, *c = waves.c, *d = waves.d;
  for (int y = top; y < bottom; y++) {
    const int v = y + oy;
    const float along = a[wrap(v, SWAY_A)];
    int ib = wrap(ox + v, SWAY_B), ic = wrap(ox, SWAY_C), id = wrap(ox - 2 * v, SWAY_D);
    u32 *px = g_fb[y];
    for (int x = 0; x < width; x++) {
      if (s_wet[y][x] == SEA) {
        const int sx = x + (int)floorf(along + b[ib] + 0.5f), sy = y + (int)floorf(c[ic] + d[id] + 0.5f);
        if (sx >= 0 && sx < width && sy >= top && sy < bottom && s_wet[sy][sx] == SEA) px[x] = s_sea[sy][sx];
      }
      if (++ib == SWAY_B) ib = 0;
      if (++ic == SWAY_C) ic = 0;
      if (++id == SWAY_D) id = 0;
    }
  }
  // the wavelets: of five places of the sea two have one, each with its own time
  const int now = (int)t;
  const u16 pale = g.cgram[FOAM];
  const float foam[3] = {(float)((pale & 31) << 3 | (pale & 31) >> 2), (float)((pale >> 5 & 31) << 3 | (pale >> 5 & 31) >> 2), (float)((pale >> 10 & 31) << 3 | (pale >> 10 & 31) >> 2)};
  for (int cv = cell_of(oy + top, WAVELET_H) - 1; cv <= cell_of(oy + bottom, WAVELET_H); cv++)
    for (int cu = cell_of(ox, WAVELET_W) - 1; cu <= cell_of(ox + width, WAVELET_W) + 1; cu++) {
      const u32 h = chance(cu, cv);
      if (h % 5 >= 2) continue;
      const int every = 150 + (h >> 4) % 120, age = (now + (h >> 12) % every) % every;
      if (age >= WAVELET_LIFE) continue;
      static const u8 k_long[8] = {2, 3, 5, 6, 6, 5, 3, 2};
      const int n = k_long[age * 8 / WAVELET_LIFE];
      const int x0 = cu * WAVELET_W + (h >> 20) % (WAVELET_W - 6) - (age >> 3) - ox, y0 = cv * WAVELET_H + (h >> 26) % WAVELET_H - oy;
      const float much = age >= 16 && age < 40 ? 1.0f : 0.5f;
      for (int i = 0; i < n; i++) {
        const int x = x0 + i, y = y0 + ((i == 0 || i == n - 1) && n > 3);
        if (x < 1 || x >= width - 1 || y < top + 1 || y >= bottom - 1 || s_wet[y][x] != SEA) continue;
        const u32 was = g_fb[y][x];
        if (g_fb[y][x - 1] != was || g_fb[y][x + 1] != was || g_fb[y - 1][x] != was || g_fb[y + 1][x] != was) continue; // open water only
        const float part = much * (g_light_under[y][x] == DEEP_A || g_light_under[y][x] == DEEP_B ? 0.22f : 0.5f); // the open sea is darker, and takes less
        g_fb[y][x] = toward(was, foam, part);
      }
    }
  // the shore is where land of this layer touches the pale line the game drew along it, and
  // where a rock touches the pale line painted around its own foot, if that goes on for a
  // while. A bridge has no such line and no shore. From a few pixels out a line of foam runs
  // up to the shore, slower as it arrives, and then falls back and fades. Along the shore it
  // does not all come in at once.
  static PER_VIEW float lag_a[SURF_A], lag_b[SURF_B];
  if (lag_a[SURF_A / 4] == 0) {
    for (int i = 0; i < SURF_A; i++) lag_a[i] = 0.35f * sinf(6.2831853f * i / SURF_A);
    for (int i = 0; i < SURF_B; i++) lag_b[i] = 0.25f * sinf(6.2831853f * i / SURF_B + 1.3f);
  }
  bool shore = false;
  for (int y = top; y < bottom; y++) memset(s_far[y], OFFSHORE, width);
  for (int y = top; y < bottom; y++)
    for (int x = 0; x < width; x++) {
      const bool ground = rim(g_light_under[y][x]);
      if (!ground && s_wet[y][x] != PAINTED_RIM) continue;
      for (int j = y > top ? y - 1 : y; j <= y + 1 && j < bottom; j++)
        for (int i = x > 0 ? x - 1 : x; i <= x + 1 && i < width; i++) {
          if (s_wet[j][i]) continue;
          if (ground) {
            if (g_light_under[j][i]) s_far[j][i] = 0, shore = true;
          } else if (s_far[j][i] == OFFSHORE && g_light_tag[j][i] != LIGHT_NONE && LAYER(g_light_tag[j][i]) == 0) s_far[j][i] = MAYBE;
        }
    }
  for (int y = top; y < bottom; y++)
    for (int x = 0; x < width; x++) {
      if (s_far[y][x] != MAYBE) continue;
      int n = 0, done = 0; // the foot of one thing: all of it that touches that line
      s_run[n++] = y << 16 | x, s_far[y][x] = SEEN;
      while (done < n) {
        const int at = s_run[done++], ay = at >> 16, ax = at & 0xffff;
        for (int j = ay > top ? ay - 1 : ay; j <= ay + 1 && j < bottom; j++)
          for (int i = ax > 0 ? ax - 1 : ax; i <= ax + 1 && i < width; i++)
            if (s_far[j][i] == MAYBE) s_run[n++] = j << 16 | i, s_far[j][i] = SEEN;
      }
      for (int i = 0; i < n; i++) s_far[s_run[i] >> 16][s_run[i] & 0xffff] = n >= SHORELINE ? 0 : OFFSHORE;
      shore |= n >= SHORELINE;
    }
  if (shore) {
    #define CLOSER(j, i, step) if (s_far[j][i] + step < far) far = s_far[j][i] + step
    for (int y = top; y < bottom; y++)
      for (int x = 0; x < width; x++) {
        if (!s_wet[y][x]) continue;
        int far = OFFSHORE;
        if (x > 0) CLOSER(y, x - 1, 2);
        if (y > top) {
          CLOSER(y - 1, x, 2);
          if (x > 0) CLOSER(y - 1, x - 1, 3);
          if (x < width - 1) CLOSER(y - 1, x + 1, 3);
        }
        s_far[y][x] = (u8)far;
      }
    for (int y = bottom - 1; y >= top; y--)
      for (int x = width - 1; x >= 0; x--) {
        if (!s_wet[y][x]) continue;
        int far = s_far[y][x];
        if (x < width - 1) CLOSER(y, x + 1, 2);
        if (y < bottom - 1) {
          CLOSER(y + 1, x, 2);
          if (x > 0) CLOSER(y + 1, x - 1, 3);
          if (x < width - 1) CLOSER(y + 1, x + 1, 3);
        }
        s_far[y][x] = (u8)far;
      }
    #undef CLOSER
    const float surf[3] = {(foam[0] + 2 * 255) / 3, (foam[1] + 2 * 255) / 3, (foam[2] + 2 * 255) / 3};
    const float turn = t / SURF_EVERY;
    for (int y = top; y < bottom; y++) {
      const int v = y + oy;
      int ia = wrap(ox + v, SURF_A), ib = wrap(ox - v, SURF_B);
      for (int x = 0; x < width; x++) {
        if (s_wet[y][x] && s_far[y][x] <= SURF + 3) {
          float p = turn + lag_a[ia] + lag_b[ib];
          p -= floorf(p);
          float front, much;
          if (p < 0.55f) { // it comes
            const float q = p / 0.55f;
            front = 1 + (SURF - 2) * (1 - q) * (1 - q), much = 0.45f + 0.55f * q;
          } else { // and goes
            const float q = (p - 0.55f) / 0.45f;
            front = 1 + 3 * q, much = 1 - q;
          }
          const float off = fabsf(s_far[y][x] - 1 - front), part = much * (1 - off / 2.2f);
          if (part > 0.12f) g_fb[y][x] = toward(g_fb[y][x], surf, part > 0.66f ? 0.85f : part > 0.36f ? 0.55f : 0.3f);
        }
        if (++ia == SURF_A) ia = 0;
        if (++ib == SURF_B) ib = 0;
      }
    }
  }
  // the glints of the sun: a point that flares into a small cross and is gone, each time in
  // another place
  if (s_night) return;
  const float glint[3] = {(foam[0] + 3 * 255) / 4, (foam[1] + 3 * 255) / 4, (foam[2] + 3 * 255) / 4};
  for (int cv = cell_of(oy + top, GLINT_H) - 1; cv <= cell_of(oy + bottom, GLINT_H); cv++)
    for (int cu = cell_of(ox, GLINT_W) - 1; cu <= cell_of(ox + width, GLINT_W) + 1; cu++) {
      const u32 h = chance(cu + 7919, cv - 104729);
      if (h % 4) continue;
      const int every = 50 + (h >> 4) % 90, since = now + (int)((h >> 12) % every), age = since % every;
      if (age >= GLINT_LIFE) continue;
      const u32 where = chance((int)(h >> 8), since / every);
      const int x = cu * GLINT_W + where % GLINT_W - ox, y = cv * GLINT_H + (where >> 8) % GLINT_H - oy;
      if (x < 1 || x >= width - 1 || y < top + 1 || y >= bottom - 1) continue;
      static const s8 k_arm[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
      bool clear = open_sea(g_light_under[y][x]);
      for (int i = 0; i < 4 && clear; i++) clear = open_sea(g_light_under[y + k_arm[i][1]][x + k_arm[i][0]]);
      if (!clear) continue;
      static const float k_heart[GLINT_LIFE] = {0.4f, 0.7f, 1, 1, 1, 1, 1, 1, 0.8f, 0.6f, 0.4f, 0.2f};
      static const float k_arms[GLINT_LIFE] = {0, 0, 0.3f, 0.5f, 0.7f, 0.7f, 0.5f, 0.3f, 0, 0, 0, 0};
      g_fb[y][x] = toward(g_fb[y][x], glint, k_heart[age]);
      if (k_arms[age] > 0)
        for (int i = 0; i < 4; i++) {
          u32 *at = &g_fb[y + k_arm[i][1]][x + k_arm[i][0]];
          *at = toward(*at, glint, k_arms[age]);
        }
    }
}

static void prepare(void) {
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
    s_pose[k] = pose_of(&k_machine[s_who[k]], &s_bike[k]);
    if (s_who[k] == KARBUNKLE && s_bike[k].on && s_bike[k].air && g.cgram[128 + k * 16 + SIGN_A] == k_machine[KARBUNKLE].sign[0]) s_jet = k;
  }
}

// The chase picture has no single offset into the game's drawing. Work
// back along each ray instead. The last thing to win the depth test gives
// both the surface the beam strikes and the colour that can cast a halo.
static float emission(u16 tag) {
  if (tag & LIGHT_DULL) return 0;
  if (tag == LIGHT_BULB) return s_night ? 1 : 0;
  if ((tag & 0xff00) == LIGHT_GLASS) return s_night ? s_dusk[tag & 255] : 0;
  return WEIGHT(tag);
}

static inline float halo(const float a[CH][CW], int x, int y, float fx, float fy) {
  float up = a[y][x] + (a[y][x + 1] - a[y][x]) * fx;
  float down = a[y + 1][x] + (a[y + 1][x + 1] - a[y + 1][x]) * fx;
  return up + (down - up) * fy;
}

u32 lights_horizon(u32 colour) {
  u32 dark = 0;
  for (int c = 0; c < 3; c++) {
    int shift = 16 - 8 * c;
    dark |= (u32)((colour >> shift & 255) * k_night[c] + 0.5f) << shift;
  }
  return dark;
}

enum { SLICE = 64, SLICES = 32, EMITTER = 0x1000 };
typedef struct { int bikes, posts; u8 bike[RIDERS]; LightPoint post[LAMPS]; } Slice;

// The blur crosses row boundaries, so finish it once, then shade
// independent rows. Everything a worker reads belongs to this view.
typedef struct {
  const LightCamera *camera;
  u32 (*picture)[MAX_W];
  const float (*depth)[MAX_W];
  const u16 (*surface)[MAX_W];
  const LightPoint *riders;
  const Bike *bikes;
  const Lamp *const *pose;
  const Machine *lamps;
  const Slice *slices;
  const float (*glow)[CH][CW];
  const int *ix;
  const float *fx;
  Terrain terrain;
  int height, jet;
  bool any, night, rooms;
} LightPass;

static void light_rows(const void *context, int first, int end) {
  const LightPass *pass = context;
  const LightCamera *v = pass->camera;
  const float half = v->width * 0.5f;
  const int h = pass->height;
  for (int y = v->top + first; y < v->top + end; y++) {
    float cy = fminf(h - 1, fmaxf(0, (y - v->top + 0.5f) / CELL - 0.5f));
    int iy = (int)cy < h - 1 ? (int)cy : h - 2;
    const float slope = (v->horizon - y - 0.5f) / v->focal;
    for (int x = 0; x < v->width; x++) {
      const bool shines = (pass->surface[y][x] & EMITTER) != 0;
      const u16 tag = pass->surface[y][x] & ~EMITTER;
      const bool road = tag == LIGHT_ROAD;
      const float z = pass->depth[y][x] - (road || tag == LIGHT_STEP ? v->bias : 0);
      if (z < 0 || z >= SLICES * SLICE) continue; // sky, painted for this time of day
      const Slice *nearby = &pass->slices[(int)z / SLICE];
      if (!pass->night && !pass->any && !nearby->bikes) continue;
      const bool sprite = LAYER(tag) == LIGHT_OBJ;
      const int ink = tag & 255, owner = sprite && ink >= 128 && ink < 128 + RIDERS * 16 ? (ink - 128) / 16 : -1;
      const float across = (x + 0.5f - half) * z / v->focal;
      const float wx = v->x + z * v->fx - across * v->fy, wy = v->y + z * v->fy + across * v->fx, up = v->height + z * slope;
      float l[3] = {0}, glint = 0;
      if (pass->any) for (int c = 0; c < 3; c++) l[c] = halo(pass->glow[c], pass->ix[x], iy, pass->fx[x], cy - iy);
      for (int j = 0; j < nearby->posts; j++) {
        const LightPoint *p = &nearby->post[j];
        const float dx = wx - p->x, dy = wy - p->y, dz = up - p->h;
        float d = (dx * dx + dy * dy + dz * dz) / (POOL_WIDE * POOL_WIDE);
        if (d >= 1 || dz < -12) continue;
        const float pool = k_pool * (1 - d) * (1 - d);
        for (int c = 0; c < 3; c++) l[c] += pool * k_lamp[c];
      }
      if (owner >= 0) {
        const Machine *m = &pass->lamps[owner];
        glint = m->chrome >> (ink & 15) & 1 ? 1 : m->metal >> (ink & 15) & 1 ? k_dull : 0;
      }
      for (int j = 0; j < nearby->bikes; j++) {
        const int k = nearby->bike[j];
        const Bike *b = &pass->bikes[k];
        const Machine *m = &pass->lamps[k];
        const LightPoint *at = &pass->riders[k];
        const float dx = wx - at->x, dy = wy - at->y, dz = up - at->h;
        const float along = dx * b->hx + dy * b->hy, side = dx * b->hy - dy * b->hx;
        if (owner == k) {
          // A lamp shows when this bike faces the lens. Its brake
          // shows on the other side, just above the back wheel.
          const float facing = b->hx * v->fx + b->hy * v->fy;
          if (facing < 0) {
            float a = fabsf(side) - m->apart / 2, h0 = dz - m->high;
            float spot = 1 - (a * a + h0 * h0) / 64;
            if (spot > 0) for (int c = 0; c < 3; c++) l[c] -= facing * spot * spot * m->colour[c] * k_own;
          }
          if (m->brake && facing > 0 && (b->brake || pass->night)) {
            // The rear lens is a few pixels above the anchor in
            // the drawing from behind. Keep its red at night.
            const float d = 1 - (side * side + (dz - 4) * (dz - 4)) / 64;
            const float power = (pass->night ? 0.60f : 0) + 4.0f * b->brake / BRAKE_FRAMES;
            if (d > 0) for (int c = 0; c < 3; c++) l[c] += facing * d * d * m->brake * k_brake[c] * power;
          }
          if (k == pass->jet && dz < JET_BELOW && (ink & 15) == SIGN_A)
            for (int c = 0; c < 3; c++) l[c] += k_jet[c];
          continue;
        }
        if (b->brake && m->brake && along < 0 && fabsf(dz) < 12) {
          const float d = 1 - ((along + REAR) * (along + REAR) + side * side) / (22 * 22);
          if (d > 0) for (int c = 0; c < 3; c++) l[c] += d * d * m->brake * k_brake[c] * b->brake / BRAKE_FRAMES;
        }
        if (along < 0 || along > m->reach + 40 || fabsf(side) > 10 + along * m->spread || dz < -48) continue;
        float lit = beam(m, b, pass->pose[k], dx, dy, road ? 0 : dz, road ? ON_GROUND : 1);
        if (lit < 0.003f) continue;
        if (road && !clear_path(pass->terrain, at->x, at->y, at->h, at->h + m->high, &(Spot){.x = wx, .y = wy, .h = up})) continue;
        if (dz < -8) lit *= (48 + dz) / 40;
        lit *= m->power * (pass->night ? k_night_beam : 1) * (road ? 1 : k_wall);
        for (int c = 0; c < 3; c++) l[c] += lit * m->colour[c];
      }
      float most = l[0] > l[1] ? l[0] : l[1];
      if (l[2] > most) most = l[2];
      if (most < 0.004f && !pass->night) continue;
      const bool room = shines && pass->rooms && (tag & 0xff00) == LIGHT_GLASS;
      const u32 colour = tag == LIGHT_BULB && pass->night ? 0xffe399 : pass->picture[y][x];
      pass->picture[y][x] = illuminate(colour, l, most, 0, glint, shines, room, sprite, owner >= 0, pass->night);
    }
  }
}

void lights_chase(const LightCamera *v, u32 picture[][MAX_W], const float depth[][MAX_W],
                  u16 surface[][MAX_W], const LightPoint *riders, const LightPoint *posts, int count) {
  prepare();
  const int w = (v->width + CELL - 1) / CELL, h = (v->bottom - v->top + CELL - 1) / CELL;
  bool any = false;
  for (int c = 0; c < 3; c++)
    for (int y = 0; y < h; y++) memset(s_light[c][y], 0, w * sizeof(float));
  for (int y = v->top; y < v->bottom; y++)
    for (int x = 0; x < v->width; x++) {
      const u16 tag = surface[y][x];
      float power = emission(tag);
      if (!power) continue;
      surface[y][x] |= EMITTER;
      // A window can fill half the picture as the camera passes it.
      // Let the glass shine without washing out the whole street.
      const bool room = ROOMS && (tag & 0xff00) == LIGHT_GLASS;
      const float *tint = room ? k_pane : tag == LIGHT_BULB ? k_lamp : NULL;
      power *= (room ? 0.18f : 0.6f) / (CELL * CELL);
      for (int c = 0; c < 3; c++) {
        const float value = tint ? tint[c] * tint[c] : s_linear[picture[y][x] >> (16 - 8 * c) & 255];
        s_light[c][(y - v->top) / CELL][x / CELL] += power * value;
      }
      any = true;
    }
  if (any) spread(w, h);

  // Index the lights by distance along the camera axis. The near bike
  // needn't be tested on the far scenery, or a distant lamp on the rider.
  Slice slice[SLICES] = {0};
  Machine lamp[RIDERS];
  for (int k = 0; k < RIDERS; k++) {
    lamp[k] = k_machine[s_who[k]];
    if (!s_bike[k].on) continue;
    // Foreshortening hides the first part of the beam behind the
    // machine. Give the same cone a longer throw in this view.
    lamp[k].reach *= 1.65f;
    const float z = (riders[k].x - v->x) * v->fx + (riders[k].y - v->y) * v->fy;
    const float radius = lamp[k].reach * 1.2f + 48;
    for (int i = 0; i < SLICES; i++)
      if (z + radius > i * SLICE && z - radius < (i + 1) * SLICE) slice[i].bike[slice[i].bikes++] = (u8)k;
  }
  for (int k = 0; s_night && k < count; k++) {
    const float z = (posts[k].x - v->x) * v->fx + (posts[k].y - v->y) * v->fy;
    for (int i = 0; i < SLICES; i++)
      if (z + POOL_WIDE > i * SLICE && z - POOL_WIDE < (i + 1) * SLICE && slice[i].posts < LAMPS)
        slice[i].post[slice[i].posts++] = posts[k];
  }
  int ix[MAX_W];
  float fx[MAX_W];
  for (int x = 0; x < v->width; x++) {
    const float cell = fminf(w - 1, fmaxf(0, (x + 0.5f) / CELL - 0.5f));
    ix[x] = (int)cell < w - 1 ? (int)cell : w - 2;
    fx[x] = cell - ix[x];
  }
  const LightPass pass = {
    v, picture, depth, surface, riders, s_bike, s_pose, lamp, slice, s_light, ix, fx,
    {s_map, s_level}, h, s_jet, any, s_night, ROOMS
  };
  crew_split(v->bottom - v->top, 8, light_rows, &pass);
}

void lights_apply(int width, int height) {
  if (!wide_scene()) { // the palette only means this while a track is on the screen
    memset(s_who, SOMEONE, sizeof s_who);
    return;
  }
  prepare();
  if (g_opt.defer_chase) return; // remember who owns each lamp even during a palette flash
  const bool split = wide_split();
  for (int view = 0; view < (split ? 2 : 1); view++) {
    const int top = view ? height / 2 : 0, bottom = split && !view ? height / 2 : height;
    if (s_style == BEACH) sea(width, top, bottom);
    light_view(width, top, bottom);
  }
}

void lights_make_room(void) {
  MAKE_ROOM(g_light_tag_room); MAKE_ROOM(g_light_under_room);
  MAKE_ROOM(p_spot); MAKE_ROOM(p_far); MAKE_ROOM(p_run); MAKE_ROOM(p_sea); MAKE_ROOM(p_wet);
}
