// The sounds of the settings menu: an electric guitar, computed when the program starts.
#pragma once
#include <stdint.h>

typedef enum { RIFF_OPEN, RIFF_MOVE, RIFF_PICK, RIFF_COUNT } Riff;

const int16_t *riff_get(Riff id, int rate, int *frames); // stereo
