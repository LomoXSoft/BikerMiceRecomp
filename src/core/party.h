// The party: three to six players in one race of the game for one.
#pragma once
#include "snes.h"

enum { PARTY_MAX = 6 };

extern int g_party;      // players while the party is on, else 0
extern int g_party_wish; // players from the next race on; what the hooks look at

void party_configure(u8 *rom); // once, with the ROM image as it was loaded
void party_restore(void);      // after a state was loaded
void party_set(int players);   // 3 to 6: from the next race on so many riders are players; else the game as it is
bool party_racing(void);       // a race of the party is on the screen
void party_pad(int player, u16 buttons); // players 2 to 5, before each frame; the first two have the game's own pads
void party_follow(int rider);  // whom the view of the machine in g follows, before each of its frames

// Called by the machine.
void party_hook(u32 pc);       // before the instructions config/*.hooks lists
void party_vblank(void);
bool party_hold(void);         // the frame is not over while the game is still working on it
u32 party_race(const Snes *m);
void party_redraw(Snes *view);
u8 party_read(u32 lo);
void party_write(u32 lo, u8 v);
static inline bool party_window(u32 lo) { return (lo & 0xfe00) == 0x2c00; }
