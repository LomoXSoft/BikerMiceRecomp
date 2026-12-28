#pragma once
#include "snes.h"

// Scenery for the ground that the tracks leave empty; used in widescreen, and in the view
// from behind the bike.
void scenery_update(void); // call while a track is loaded; does nothing when it is the same one

// Block at a cell of the track (128x64), as an offset like those of the level data;
// false when the game's own block is to be shown.
bool scenery_block(int bg, int cell, int *block);

// Caves: the colour of the depth below the track (-1: there is none), and the block of
// the floor that is seen faintly in it.
extern PER_VIEW int g_depth_color;
int scenery_depth_block(int cell);
