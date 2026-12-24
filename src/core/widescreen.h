#pragma once
#include "snes.h"

void wide_configure(u8 *rom, int extra);     // columns per side; call after snes_init(), any time
void wide_begin_frame(void);                 // decides whether this frame shows a race
bool wide_active(void);                      // margins may be drawn; otherwise they stay black
void wide_origin(int bg, int *wx, int *wy);  // track position of the current scroll registers
u16 wide_tile(int bg, int wx, int wy);       // tilemap entry at a track position (pixels)
