// The party: three to six players in one championship of the game for two.
#pragma once
#include "snes.h"

enum { PARTY_MAX = 6 };
typedef enum { PARTY_WHOLE, PARTY_VIEWS, PARTY_PAIRS } PartyLayout;

extern PER_VIEW int g_party; // players while a party is on, else 0
extern int g_party_menu; // the title offers "MULTIPLAYER", two to six players, in place of "2 PLAYERS"; else the game is as it was

void party_configure(u8 *rom); // once, with the ROM image as it was loaded
void party_restore(void);      // after a state was loaded or the machine was reset

void party_save(void *dst);    // snes_state_save for a party: a shop or a table of results is saved as it began

// One frame of the machine in g, and of those that show the other pictures, all at the same
// time. The first picture is in g_fb then; each of the others is handed to show, with its
// machine. party_between() is ppu_interpolate() for all of them.
typedef void PartyShow(int k, const Snes *m, const u32 (*picture)[MAX_W]);
void party_frame(const u16 pad[PARTY_MAX], PartyShow *show);
void party_between(double t, PartyShow *show);
void party_forget(void);          // g is another moment now: the other machines are made anew from it
PartyLayout party_layout(void);   // what the last frame left to show:
int party_pictures(void);         // so many pictures: one, a view for each player of a race, or a screen for each two players
bool party_waits(int k);          // the two of screen k are done and wait for the others
int party_mended(void);           // tests: views that had strayed from the race of the first

// Called by the machine.
bool party_hook(u32 pc);          // before the instructions config/*.hooks lists; true: it goes on at g.pc instead
void party_vblank(void);
bool party_hold(void);            // the frame is not over while the game is still working on it
u32 party_race(const Snes *m);    // what the machines of all views have to agree on
bool party_racing(void);          // the machine in g shows a race of the party
void party_follow(int rider);     // whom the view of the machine in g follows
int party_followed(void);
u8 party_read(u32 lo);
void party_write(u32 lo, u8 v);
static inline bool party_window(u32 lo) { return (lo & 0xfe00) == 0x2c00; }
