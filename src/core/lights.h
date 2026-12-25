// Light for a game that only paints its lamps: what shines throws light on what is around it.
#pragma once
#include "snes.h"

// Where every pixel of the picture came from: layer << 8 | place in the palette. The PPU fills
// it in while g_opt.lights is set. Layers 0 to 3 are the backgrounds; sprites in front of
// everything are not part of the scene and have a layer of their own. LIGHT_FRONT marks the
// background that covers the riders, LIGHT_SHADE where the game puts a rider's shadow.
enum { LIGHT_NONE = 0xffff, LIGHT_FRONT = 0x8000, LIGHT_SHADE = 0x4000, LIGHT_OBJ = 4, LIGHT_BACK = 5, LIGHT_PANEL = 6, LIGHT_LAYERS = 7 };
extern u16 g_light_tag[MAX_H][MAX_W];

extern float g_light_back;                // set by the PPU for a picture between two frames
void lights_begin_frame(void);            // before the first line of a frame of the game
void lights_end_frame(void);              // after its last line: where the riders are
bool lights_shadow(int tile, int palette); // this sprite is a shadow: the PPU leaves it out and marks its place
void lights_line(int line);               // while the PPU draws it: which part of the track it shows
void lights_apply(int width, int height); // on g_fb, once the picture is complete
