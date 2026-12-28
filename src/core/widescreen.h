#pragma once
#include "snes.h"

void wide_configure(u8 *rom, int extra); // columns per side; call after snes_init(), any time
int wide_version(void);                   // another one after each change to the ROM
int wide_leave(void);                     // player select: what a rider who was chosen counts from while they drive away
void wide_begin_frame(void);             // finds out which screen this frame shows
bool wide_active(void);                  // margins may be drawn; otherwise they stay black

// Races
bool wide_track(void);                                  // BG1 and BG2 show a track
bool wide_scene(void);                                  // a track is on the screen, in the original format too
bool wide_split(void);                                  // two views of it, one above the other
bool wide_origin(int bg, int line, int *wx, int *wy);   // track position of the left end of a line;
                                                        // false when this line does not show the track
u16 wide_tile(int bg, int wx, int wy);                  // tilemap entry at a track position (pixels)
int wide_piece(int wx, int wy);                         // which piece of 32 x 32 the track's BG1 has there
bool wide_scenery(int bg, int wx, int wy, u16 *entry);  // the same for what is added to empty ground
int wide_depth_color(void);                             // caves: colour of the depth, or -1
u16 wide_depth_tile(int wx, int wy);                    // tile that is seen faintly in it
bool wide_entry(int bg, int tx, int ty, u16 *entry);    // a tile to the right of the picture that the tilemap doesn't hold
int wide_panel_shift(int x, int line);                  // where a column of BG3 moves to

bool wide_sprite_drifts(int slot, int tile);            // smoke and the like: the game has its column every 256
int wide_drifter_x(int slot, int x);                    // the one of those columns where it is shown

// Menus
bool wide_source(int bg, int *x, int *y); // where in the picture a pixel of the margins is taken from
bool wide_whole_line(void);               // wide_source() is asked for the picture itself, too
bool wide_picture(void);                  // a picture of this project replaces the wall of the shop
bool wide_wall(int bg, int px, u16 entry, u16 color); // a pixel of a layer belongs to that wall
int wide_picture_color(int x, int line);  // the picture at a pixel of the screen, or -1
bool wide_whole_wall(void);               // BG2 is also shown on the lines where the game hides it
void wide_set_logo(const u32 *argb, int w, int h); // the game's logo for the option screen, if the frontend has it; kept, not copied
bool wide_backdrop(void);                 // new artwork takes the place of the backdrop color
u16 wide_backdrop_color(int x, int line); // what it has at a pixel of the screen
int wide_sprite_shift(int x);             // where a sprite moves to
bool wide_sprites(void);                  // sprites may be shown in the margins
int wide_window(int x);                   // column to compare with the window registers
