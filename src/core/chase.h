// The race seen from behind the bike, instead of from the side the game draws it from.
#pragma once
#include "snes.h"

void chase_make_room(void);              // see snes_make_room()
void chase_begin_frame(void);            // before the first line of a frame of the game
void chase_end_frame(void);              // after its last line: where the riders are
int chase_facing(int rider);             // visual heading, including the stationary start grid
void chase_line(int line);               // while the PPU draws it: which part of the track it shows
bool chase_drifter(int slot, int tile);   // a foreground effect of the side view, not part of the panel
bool chase_apply(int width, int height); // on g_fb, once the picture is complete; false: this is no race, nothing was done
int chase_makes(void);                   // tests: how often the track was made
