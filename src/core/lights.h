// Light for a game that only paints its lamps: what shines throws light on what is around it.
#pragma once
#include "snes.h"

// Where every pixel of the picture came from: layer << 8 | place in the palette. The PPU fills
// it in while g_opt.lights is set. Layers 0 to 3 are the backgrounds; sprites in front of
// everything are not part of the scene and have a layer of their own. LIGHT_FRONT marks the
// background that covers the riders, LIGHT_SHADE where the game puts a rider's shadow, and
// LIGHT_DULL a sprite that has the colours of a light and is none.
enum { LIGHT_NONE = 0xffff, LIGHT_FRONT = 0x8000, LIGHT_SHADE = 0x4000, LIGHT_DULL = 0x0800, LIGHT_OBJ = 4, LIGHT_BACK = 5, LIGHT_PANEL = 6, LIGHT_LAYERS = 7 };
extern PER_VIEW u16 (*g_light_tag_room)[MAX_H][MAX_W];
#define g_light_tag (*g_light_tag_room)
extern PER_VIEW u8 (*g_light_under_room)[MAX_H][MAX_W];
#define g_light_under (*g_light_under_room) // where the backdrop shows the other screen through: the colour of that, as its place in the palette

extern PER_VIEW float g_light_back;                // set by the PPU for a picture between two frames
void lights_make_room(void);              // see snes_make_room()
void lights_begin_frame(void);            // before the first line of a frame of the game
void lights_end_frame(void);              // after its last line: where the riders are
bool lights_shadow(int tile, int palette); // this sprite is a shadow: the PPU leaves it out and marks its place
bool lights_dull(int tile, int palette);   // this sprite does not shine, whatever its colours: the PPU marks it LIGHT_DULL
void lights_line(int line);               // while the PPU draws it: which part of the track it shows
void lights_apply(int width, int height); // on g_fb, once the picture is complete

// The chase camera has its own depth and palette buffers. Road samples
// carry a depth bias for the wheels, removed before projecting light.
// Untagged scenery uses the upper layer's palette, sprites use LIGHT_OBJ.
enum { LIGHT_ROAD = 0x100, LIGHT_STEP, LIGHT_GLASS = 0x200, LIGHT_BULB = 0x300 };
typedef struct { float x, y, h; } LightPoint;
typedef struct {
  float x, y, height, fx, fy, focal, bias;
  int width, top, bottom, horizon;
} LightCamera;

typedef struct LightWaves LightWaves;
const LightWaves *lights_swell(void);
int lights_wave(const LightWaves *waves, int ink, int u, int v, float *dx, float *dy);
u32 lights_horizon(u32 colour);
// The surface tags are scratch space. Lighting marks the pixels that glow.
void lights_chase(const LightCamera *camera, u32 picture[][MAX_W], const float depth[][MAX_W],
                  u16 surface[][MAX_W], const LightPoint *riders, const LightPoint *posts, int count);
