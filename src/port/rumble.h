// What a race feels like in the hands: crashes, hits, landings, turbos and rough ground.
#pragma once
#include <stdbool.h>
#include <stdint.h>

// Strength of the slow, heavy motor and of the quick, light one, of 65535, and for how long.
typedef struct { uint16_t low, high; int ms; } Rumble; // ms 0: nothing new

// Compares the game's memory with that of the call before, once per frame that is shown.
// It only looks, so online both games stay the same.
void rumble_frame(const uint8_t *wram, Rumble out[2]);
void rumble_forget(void); // the memory is about to jump: another state, or time turned back
