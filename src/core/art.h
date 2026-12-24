#pragma once
#include "snes.h"

// Pictures of this project, from the folder art/ (converted by tools/art.py).
typedef struct { int w, h; const u16 *colors; const u8 *pixels; } Art;
extern const Art g_art_shop; // the garage, as wide as the widest picture
