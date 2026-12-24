#pragma once
#include "../core/snes.h"

// Replacement music: <dir>/<song>.ogg or .wav, song = two hex digits as listed in the
// README; <song>.once.ogg does not loop.
int music_init(const char *dir); // returns the number of files found and mutes those songs
void music_mix(s16 *out, int frames, int rate, int volume); // adds the current song to stereo output
