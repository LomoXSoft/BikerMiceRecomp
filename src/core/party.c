// The party: three to six players in one race of the game for one.
//
// The game has six riders in a race and lets one or two of them be players. Its loop of the
// players takes the first riders, as many as it has players, through the code that rides by a
// pad; the others go through the code of the computer. Here the count that loop looks at is
// replaced (config/*.hooks), at the start of a race too, where riders are set up as players.
// With six players nobody is left for the computer, and its loop, which always takes one, is passed.
//
// What belongs to a player rather than to a rider, the game keeps in tables of two entries,
// indexed by the player's number times two; a third entry would be the next table. So every
// instruction that indexes such a table reads its address from the ROM image (config/*.live,
// found by tools/party_sites.py), and during a party the image points them at a window: a
// hole of the bus, where the machine asks here, one row for each table. The first two entries
// of a row are passed on to the table itself, where the game's code for its own two players
// reads them without an index; the others are kept at the end of the work memory, which the
// game never touches, so they are part of every saved state. The buttons of the players are
// two of these tables.
//
// Each player gets a view of their own. A view is the game's own first view, told to follow
// another rider, and it cannot be had for a frame only: the camera glides, and the picture in
// the video memory is built up as it moves. So the host keeps a whole machine for each view
// and runs them side by side. They stay the same race as long as nothing in the race depends
// on what a view costs to draw, and two things do: the game drops a frame when its work is
// not done in time, and it stirs its random number while it waits for the next frame. During
// a party neither happens: a frame lasts until its work is done, with more lines if it has
// to, and the random number is set afresh for each frame from where the riders are.
#include <string.h>
#include "party.h"
#include "party_addr.h"

enum {
  WINDOW = 0x2c00, SPAN = 0x200, // seen from the banks of the code, a hole of the bus
  STORE = 0x1f800,               // what the window shows: the game leaves the last 2 KB of the work memory as they were at power-on
  ROW = 16, OWN = 4,             // a row for each table; so many of its bytes are the game's own two entries
  HELD = 0, PRESSED = 1,         // rows of the buttons
  KEPT = STORE + SPAN - 2,       // the count of players, so that it is part of the machine and of a saved state
  MAX_SITES = 160,
  SCREEN = 0x3a, STEP = 0x80, DEMO = 0x4c, PLAYERS = 0x90, WORKING = 0x44, COUNT = 0x88, RANDOM = 0x8a,
  SLOT = 0x1ba0, RIDERS = 0x700, MORE = 0x1780, RIDER = 0x50, FLAGS = 0xc4, FINISHED = 0x17c4,
  PATIENCE = 2048,    // so many lines more a frame may take before it is given up
};

int g_party, g_party_wish;
static u8 *s_rom;
static u8 s_offset[MAX_SITES];
static u16 s_named[RIDER_SITES]; // what each of k_rider names in the game as it is
static int s_follow;
static u32 s_held;

static int ram16(u32 a) { return g.wram[a] | g.wram[a + 1] << 8; }

static const Site *sites(int *n) {
  *n = g_pal ? sizeof k_sites_eur / sizeof *k_sites_eur : sizeof k_sites_usa / sizeof *k_sites_usa;
  return g_pal ? k_sites_eur : k_sites_usa;
}

static u8 *operand(u32 pc) { return s_rom + (((pc >> 16 & 0x7f) << 15 | (pc & 0x7fff)) & g_rom_mask) + 1; }
static void put(u32 pc, int v) { u8 *p = operand(pc); p[0] = (u8)v; p[1] = (u8)(v >> 8); }

// Every instruction at the window, or back at its table.
static void point(void) {
  int n;
  const Site *s = sites(&n);
  if (!s_rom) return;
  for (int i = 0; i < n && i < MAX_SITES; i++)
    put(s[i].pc, s_offset[i] + (g_party ? WINDOW + s[i].row * ROW + (s[i].view ? s_follow * 2 : 0) : k_table[s[i].row]));
  for (int i = 0; i < RIDER_SITES; i++) put(k_rider[g_pal][i], s_named[i] + (g_party ? s_follow : 0) * RIDER);
}

void party_configure(u8 *rom) {
  int n;
  const Site *s = sites(&n);
  s_rom = rom;
  g_party = g_party_wish = s_follow = 0;
  for (int i = 0; i < n && i < MAX_SITES; i++) {
    const u8 *p = operand(s[i].pc);
    s_offset[i] = (u8)((p[0] | p[1] << 8) - k_table[s[i].row]);
  }
  for (int i = 0; i < RIDER_SITES; i++) {
    const u8 *p = operand(k_rider[g_pal][i]);
    s_named[i] = (u16)(p[0] | p[1] << 8);
  }
}

// After a state was loaded: it may be of a party, or of none.
void party_restore(void) {
  int players = g.wram[KEPT] >= 3 && g.wram[KEPT] <= PARTY_MAX ? g.wram[KEPT] : 0;
  if (players == g_party) return;
  g_party = players;
  s_follow = 0;
  point();
}

void party_set(int players) { g_party_wish = players >= 3 && players <= PARTY_MAX ? players : 0; }

bool party_racing(void) {
  int step = ram16(STEP);
  return g_party && ram16(SCREEN) == 6 && step >= 6 && step <= 9;
}

void party_pad(int player, u16 buttons) {
  if (!g_party || player < 2 || player >= PARTY_MAX) return;
  u8 *held = g.wram + STORE + HELD * ROW + player * 2, *pressed = g.wram + STORE + PRESSED * ROW + player * 2;
  u16 fresh = buttons & ~(held[0] | held[1] << 8);
  held[0] = (u8)buttons; held[1] = buttons >> 8;
  pressed[0] = (u8)fresh; pressed[1] = fresh >> 8;
}

void party_follow(int rider) {
  rider = g_party && rider > 0 && rider < g_party ? rider : 0;
  if (rider == s_follow) return;
  s_follow = rider;
  point();
}

// The game has its count of players, or the number of one, in a register.
void party_hook(u32 pc) {
  int hook = 0;
  while (hook < HOOKS && k_hook[g_pal][hook] != pc) hook++;
  if (hook == SETUP && !ram16(SLOT)) { // the first rider of a new race: now the count may change
    int players = ram16(PLAYERS) || ram16(DEMO) ? 0 : g_party_wish; // only the game for one, and not when it plays by itself
    if (players != g_party) {
      g_party = players;
      s_follow = 0;
      point();
    }
    memset(g.wram + STORE, 0, SPAN);
    g.wram[KEPT] = (u8)g_party;
  }
  if (!g_party) return;
  switch (hook) {
    case SETUP: g.y = (u16)((g_party - 1) * 2); break;
    case BOUND: g.a = (u16)((g_party - 1) * 2); break;
    case PARTS: g.y = 0; break; // everybody rides with what the first player bought: the same bike for all
    case ALONE: if (g.x >= RIDERS + 6 * RIDER) g.z = 1; break; // not equal: the branch is taken
    case SOUND: g.a = 0; break; // as the game for one plays it
    case SPIN: g.a = (u16)ram16((g.d + 8) & 0xffff); break; // the first player's row
    case OVER: // the race goes on until every player is through; who is, rides on by the game's hand
      g.fn = 1;
      for (int k = 0; k < g_party; k++) g.fn &= g.wram[FINISHED + k * RIDER + 1] >> 7;
      break;
  }
}

void party_vblank(void) {
  u32 h = 2166136261u ^ g.wram[COUNT];
  s_held = 0;
  if (!party_racing()) return;
  for (int k = 0; k < 6; k++)
    for (int i = 8; i < 16; i++) h = (h ^ g.wram[RIDERS + k * RIDER + i]) * 16777619u; // where the rider is
  h ^= h >> 15;
  g.wram[RANDOM] = (u8)h;
  g.wram[RANDOM + 1] = (u8)(h >> 8);
}

bool party_hold(void) { return g.wram[WORKING] && party_racing() && ++s_held < PATIENCE; }

// Where a byte of the window is kept. The counters on the screen are drawn by what the first
// player's entry of FLAGS says has changed, so in the view of another player that entry and
// theirs change places.
static u8 *cell(u32 lo) {
  u32 row = (lo - WINDOW) / ROW, i = lo % ROW, theirs = (u32)s_follow * 2;
  if (row >= sizeof k_table / sizeof *k_table) return g.wram + STORE + lo - WINDOW;
  if (k_table[row] == FLAGS && theirs) {
    if (i < 2) i += theirs;
    else if (i - theirs < 2) i -= theirs;
  }
  return g.wram + (i < OWN ? k_table[row] + i : STORE + row * ROW + i);
}

u8 party_read(u32 lo) { return *cell(lo); }
void party_write(u32 lo, u8 v) { *cell(lo) = v; }

// What the machines of every view have to agree on: the step of the race and its count of
// frames, and of each rider the place, the height, the speed, the way made and whether it is through.
u32 party_race(const Snes *m) {
  static const u8 k_field[][2] = {{0x0a, 6}, {0x14, 2}}, k_more[][2] = {{0x10, 2}, {0x32, 4}, {0x44, 2}};
  u32 h = 2166136261u;
  #define MIX(p, n) for (u32 i = 0; i < (n); i++) h = (h ^ (p)[i]) * 16777619u
  MIX(m->wram + STEP, 2);
  MIX(m->wram + COUNT, 2);
  for (int k = 0; k < 6; k++) {
    for (u32 f = 0; f < sizeof k_field / 2; f++) MIX(m->wram + RIDERS + k * RIDER + k_field[f][0], k_field[f][1]);
    for (u32 f = 0; f < sizeof k_more / 2; f++) MIX(m->wram + MORE + k * RIDER + k_more[f][0], k_more[f][1]);
  }
  #undef MIX
  return h;
}

// A machine that was copied from the one of another view: every counter is drawn anew.
void party_redraw(Snes *view) {
  view->wram[FLAGS] |= 0x07;
  view->wram[FLAGS + 1] |= 0x80;
}
