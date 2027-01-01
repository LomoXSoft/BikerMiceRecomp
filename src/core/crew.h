// Threads for the machines of a party: one for each picture but the first. A thread always
// does the work of the same picture, because what the PPU, the lights and the view from
// behind remember from one frame to the next is kept by thread (PER_VIEW in snes.h).
#pragma once
#include <stdbool.h>

enum { CREW_MAX = 5 };
// Calls job(k) for k from 1 to n, each on its own thread, and returns at once. False if the
// system has no thread to give; then nothing was called.
bool crew_begin(int n, void (*job)(int k));
void crew_end(void); // waits until all are done
extern bool g_crew_in_turn; // tests: one after the other, so that none can disturb another

// Render disjoint ranges of one view, returning after all finish.
// Pass the caller's view data explicitly. Workers have their own PER_VIEW state.
typedef void (*CrewRange)(const void *context, int first, int end);
void crew_split(int count, int step, CrewRange draw, const void *context);

// For what all of them read and one of them makes when it is out of date.
void crew_read(void);
void crew_read_done(void);
void crew_write(void);
void crew_write_done(void);
