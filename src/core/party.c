// The party: three to six players in one championship of the game for two.
//
// It begins on the title, where "2 PLAYERS" reads "MULTIPLAYER" and opens a list of two to six.
// Two is the game as it is. With more, the game believes it is played by two, and this file
// steps in where that is not enough (config/*.hooks names the places):
//
// The riders are chosen by everybody at once on the game's own screen, a hand for each player.
// A race is one of the game for one, in which more riders than one are ridden by a pad, and a
// view for each player. The results and the shop are screens for two, so there is one for each
// two players: each a machine of its own that believes its two are players 1 and 2 (pair_up),
// and what they earn and buy is collected in the first machine.
//
// The race. The game has six riders in it and lets one or two of them be players. Its loop of
// the players takes the first riders, as many as it has players, through the code that rides by
// a pad; the others go through the code of the computer. Here the count that loop looks at is
// replaced, at the start of a race too, where riders are set up as players. With six players
// nobody is left for the computer, and its loop, which always takes one, is passed.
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
// the video memory is built up as it moves. So there is a whole machine for each view, and
// they run side by side. They stay the same race as long as nothing in the race depends
// on what a view costs to draw, and two things do: the game drops a frame when its work is
// not done in time, and it stirs its random number while it waits for the next frame. During
// a party neither happens: a frame lasts until its work is done, with more lines if it has
// to, and the random number is set afresh for each frame from where the riders are.
#include <stdlib.h>
#include <string.h>
#include "party.h"
#include "widescreen.h"
#include "crew.h"
#include "party_addr.h"

enum {
  WINDOW = 0x2c00, SPAN = 0x200, // seen from the banks of the code, a hole of the bus
  STORE = 0x1f800,               // what the window shows: the game leaves the last 2 KB of the work memory as they were at power-on
  ROW = 16, OWN = 4,             // a row for each table; so many of its bytes are the game's own two entries
  HELD = 0, PRESSED = 1,         // rows of the buttons
  KEPT = STORE + SPAN - 2,       // the count of players, so that it is part of the machine and of a saved state
  MAX_SITES = 160,
  SCREEN = 0x3a, MENU = 0x3c, STEP = 0x80, SUB = 0x82, DEMO = 0x4c, PLAYERS = 0x90, WORKING = 0x44, COUNT = 0x88, RANDOM = 0x8a,
  FRESH = 0x30, FRESH_ANY = 0x36, TITLE_ROW = 0x5a, CHARACTER = 0x92, BOB = 0x42, LAP_TIME = 0xae,
  SLOT = 0x1ba0, RIDERS = 0x700, MORE = 0x1780, THIRD = 0x8e0, RIDER = 0x50, FLAGS = 0xc4, FINISHED = 0x17c4,
  NUMBER = 0x17ba, RANK = 0x928, PLACE = 0x1af0, PLACE_2 = 0x1b4e, SHOWN_RANKS = 0x1c74, LAPS = 0x17d2, LAP_TABLE = 0x1f1c,
  PATIENCE = 2048,    // so many lines more a frame may take before it is given up

  // What belongs to the championship, by player where it has two entries
  OWNED = 0xfe00, SEATS = OWNED + 2, KIND = OWNED + 0x10, OWNED_SPAN = 0x40,

  // The rest of what a party keeps, behind the store
  PURSE = 0x1fa00,    // bytes 10 to 4F of the block above, for each two players
  OWN_PARTS = 0x28,   // there: where the parts begin
  NOTES = PURSE + 3 * OWNED_SPAN,
  PHASE = NOTES, COUNTING, COUNT_ROW, CHOOSING, PAIR, READY, SEATED, EARNED, THROUGH, BEEP, ASK, // a byte each; ASK has two
  SHOWS = ASK + 2, AT = SHOWS + 2, TAKEN = AT + PARTY_MAX, CALLS = TAKEN + PARTY_MAX,    // of the rider choice
  LATCH = CALLS + PARTY_MAX, SEAT = LATCH + PARTY_MAX * 2,                               // words
  GLIDE = SEAT + PARTY_MAX * 2, NOTES_END = GLIDE + 2, // a word: the frames until every view is at its rider, + 1
  WORDS_KEPT = 0x1fb00, // the words of the title while the count is asked for
};
// PHASE: the game's own screens; a race; about to become screens for two each; these
enum { NONE, SHARED, RACE, SPLIT, PAIRS };
enum { FADING = 0x1f50, HEIGHT_1 = 0x1be0 };
enum { POINTS = 0xfe24, TROPHIES = 0xfe18 }; // of each player in the championship, two bytes: for the races of a round, and for the rounds
enum { SHOP = 3, TRACK = 4, RACING = 6, LAST_RACING = 9, RESULTS = 10 }; // of STEP

PER_VIEW int g_party;
int g_party_menu;
static PER_VIEW u8 *s_rom; // each machine reads an image of its own: point() changes it
static u8 s_offset[MAX_SITES];
static u16 s_named[RIDER_SITES]; // what each of k_rider names in the game as it is
static PER_VIEW int s_follow;
static PER_VIEW u32 s_held;

static int ram16(u32 a) { return g.wram[a] | g.wram[a + 1] << 8; }
static void set16(u32 a, int v) { g.wram[a] = (u8)v; g.wram[a + 1] = (u8)(v >> 8); }

static const Site *sites(int *n) {
  *n = g_pal ? sizeof k_sites_eur / sizeof *k_sites_eur : sizeof k_sites_usa / sizeof *k_sites_usa;
  return g_pal ? k_sites_eur : k_sites_usa;
}

static u8 *image(u32 pc) { return s_rom + (((pc >> 16 & 0x7f) << 15 | (pc & 0x7fff)) & g_rom_mask); }
static u8 *operand(u32 pc) { return image(pc) + 1; }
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

static void set_players(int n) {
  g_party = n;
  s_follow = 0;
  point();
}

// ---- where a machine goes on instead -----------------------------------------------------
static bool go(u32 pc) { g.pb = (u8)(pc >> 16); g.pc = (u16)pc; return true; }
static void push(u8 v) { g.wram[g.s--] = v; }
static bool call(u32 sub, u32 back) { push((u8)((back - 1) >> 8)); push((u8)(back - 1)); return go(sub); }              // JSR
static bool call_long(u32 sub, u32 back) { push((u8)(back >> 16)); return call(sub, back); }                             // JSL
static u32 place(int p) { return k_place[g_pal][p]; }

// ---- the title ---------------------------------------------------------------------------
// Words are objects: the address of a list of sprites, and where it stands. A sprite of a list
// is y, x, tile and attributes, of its middle; the large ones take two letters. The letters are
// those of the menu's own words.
enum { WORDS = 0xac0, FIRST = 1, SECOND = 2, CURSOR = 5, WORD_LIST = 0, WORD_BANK = 2, WORD_X = 0xa, WORD_Y = 0xe, WORD_KIND = 0x22, WORD_BLINK = 0x36 };
enum { LISTS = 0x84fe00, LIST_SPAN = 48, SMALL = 0x0f, LARGE = 0x1f, DIGITS = 0xe5, FONT = 0x4000 }; // unused ends of the ROM's bank and of the tiles
static const u8 k_digit_tile[] = {0x20, DIGITS, 0xbf, DIGITS + 1, DIGITS + 2}; // 2 and the 4 of 1994 are there, 3, 5 and 6 are not
static const u8 k_count_place[][2] = {{0x30, 0x8a}, {0x30, 0x96}, {0x30, 0xa2}, {0xa0, 0x8a}, {0xa0, 0x96}};

static void write_words(void) {
  static const u8 k_multi[] = {0x61, 0x46, 0x47, 0x48, 0x41}; // M U L T I
  u8 *p = NULL, *count = NULL;
  for (int n = 0; n <= 5; n++) { // MULTIPLAYER, then 2 PLAYERS to 6 PLAYERS
    int at = n ? 2 : 5, y = n == 5 ? 12 : 0; // where PLAYER begins; the last one goes with the one before, there are too few objects
    if (!y) { count = image(LISTS + n * LIST_SPAN); p = count + 1; }
    #define SPRITE(o, letter, t, a) (*p++ = (u8)((o) + y), *p++ = (u8)((letter) * 8 + (o)), *p++ = (t), *p++ = (a))
    if (n) SPRITE(4, 0, k_digit_tile[n - 1], SMALL);
    else for (int i = 0; i < 5; i++) SPRITE(4, i, k_multi[i], SMALL);
    if (n) SPRITE(8, at + 5, 0x05, LARGE); // RS
    for (int i = 0; i < 3; i++) SPRITE(8, at + i * 2, (u8)(i * 2), LARGE); // PL AY ER
    #undef SPRITE
    *count = (u8)((p - count) / 4);
  }
}

static void set_word(int object, int list, int x, int y) {
  u32 o = WORDS + object * RIDER;
  memset(g.wram + o, 0, RIDER);
  set16(o + WORD_LIST, list); set16(o + WORD_BLINK, list);
  set16(o + WORD_BANK, 0xb000);
  set16(o + WORD_KIND, 0x34);
  set16(o + WORD_X, x); set16(o + WORD_Y, y);
}

static void ask_count(void) {
  memcpy(g.wram + WORDS_KEPT, g.wram + WORDS, 6 * RIDER);
  for (int i = 0; i < 4; i++) set_word(FIRST + i, (u16)(LISTS + (i + 1) * LIST_SPAN), k_count_place[i][0], k_count_place[i][1]);
  u32 tiles = ((u32)(g.obsel & 7) << 13) + ((u32)((g.obsel >> 3 & 3) + 1) << 12); // in words
  for (int i = 0; i < 3; i++) memcpy(g.vram + ((tiles + (DIGITS + i) * 16) & 0x7fff), g.wram + FONT + "356"[i] * 16, 16);
  g.wram[COUNT_ROW] = 0;
}

static bool title(int hook) {
  int pressed = ram16(FRESH_ANY);
  switch (hook) {
    case HOME: // back at the start: no party any more
      memset(g.wram + PURSE, 0, NOTES_END - PURSE);
      g.wram[KEPT] = 0;
      if (g_party) set_players(0);
      return false;
    case MOVE:
      if (!g.wram[COUNTING]) {
        set16(WORDS + SECOND * RIDER + WORD_LIST, LISTS & 0xffff);
        set16(WORDS + SECOND * RIDER + WORD_BLINK, LISTS & 0xffff);
        return false;
      }
      g.fc = 0;
      if (g.wram[COUNTING] == 1) { // not in the frame that opened it
        int row = g.wram[COUNT_ROW], old = row;
        if (pressed & 0x0800) row = (row + 4) % 5;
        else if (pressed & 0x2400) row = (row + 1) % 5;
        else if (pressed & 0x0300) row = row >= 3 ? row - 3 : row == 2 ? 4 : row + 3;
        g.wram[COUNT_ROW] = (u8)row;
        if (row != old) { g.fc = 1; g.y = 1; } // the game makes the sound, and stays where it was
      }
      return false;
    case START:
      if (g.wram[COUNTING] == 2) { g.wram[COUNTING] = 1; g.fc = 0; } // the sound was made
      else if (!g.wram[COUNTING]) {
        if (!g.fc || ram16(TITLE_ROW) != 1) return false;
        ask_count();
        g.wram[COUNTING] = 2;
        set_word(CURSOR, ram16(WORDS + CURSOR * RIDER), k_count_place[0][0] - 0x10, k_count_place[0][1]);
        return call(place(CHIME), g.pb << 16 | g.pc);
      } else if (pressed & 0x4040) { // back
        memcpy(g.wram + WORDS, g.wram + WORDS_KEPT, 6 * RIDER);
        g.wram[COUNTING] = 0;
        g.fc = 0;
        return false;
      } else {
        g.fc = (pressed & 0x9080) != 0;
        if (g.fc) {
          int players = g.wram[COUNT_ROW] + 2;
          g.wram[COUNTING] = 0;
          if (players > 2) {
            memset(g.wram + STORE, 0, SPAN);
            g.wram[KEPT] = (u8)players;
            g.wram[PHASE] = SHARED;
            set_players(players);
          }
        }
      }
      { const u8 *at = k_count_place[g.wram[COUNT_ROW]];
        set16(WORDS + CURSOR * RIDER + WORD_X, at[0] - 0x10);
        set16(WORDS + CURSOR * RIDER + WORD_Y, at[1]); }
      return false;
  }
  return false;
}

// ---- the choice of the riders --------------------------------------------------------------
// A hand for each player over the rider they point at, all in the game's row of six. Several
// may point at the same one; who presses first has it, and the hands of the others go on to the
// next that is free. The two panels show whoever moved last, of players 1, 3, 5 and of 2, 4, 6.
enum { HANDS_FROM = 0xac0, HANDS_TO = 0xd40, HAND_KIND = 0x14, HAND_PLAYER = 0x38, HAND_HELD = 0x3c, OBJECT_KIND = 0x22,
       LIST_1P = 0x5278, LIST_2P = 0x527c, HAND_LISTS = 0x57c0, LABELS = 0x1e4, LABEL_1P = 0xc4, LABEL_2P = 0xe4,
       PANEL_AT = 0x1c5c, DONE = 0x1c2c, PICKING = 0xbfd7 };

static bool taken(int rider) {
  for (int p = 0; p < g_party; p++) if (g.wram[TAKEN + p] == rider + 1) return true;
  return false;
}
static int next_free(int rider, int way) {
  for (int i = 0; i < 6; i++) { rider = (rider + way + 6) % 6; if (!taken(rider)) break; }
  return rider;
}
static void show_choice(int p) { g.wram[SHOWS + (p & 1)] = (u8)(p + 1); g.wram[ASK + (p & 1)] = 1; }

// "3P" to "6P": the game's P behind a digit, in the colour of each player. The rows of a digit are bits, the left one first.
static void draw_label(u32 like, u32 to_tiles, int n) { // n: 0 for "2P", like: the tiles of "1P"
  static const u8 k_shape[5][11] = {
    {0x3f, 0x3f, 0x03, 0x03, 0x3f, 0x3f, 0x30, 0x30, 0x30, 0x3f, 0x3f},
    {0x3f, 0x3f, 0x03, 0x03, 0x1f, 0x1f, 0x03, 0x03, 0x03, 0x3f, 0x3f}, {0x33, 0x33, 0x33, 0x33, 0x3f, 0x3f, 0x03, 0x03, 0x03, 0x03, 0x03},
    {0x3f, 0x3f, 0x30, 0x30, 0x3f, 0x3f, 0x03, 0x03, 0x03, 0x3f, 0x3f}, {0x3f, 0x3f, 0x30, 0x30, 0x3f, 0x3f, 0x33, 0x33, 0x33, 0x3f, 0x3f}};
  static const u8 k_colour[5] = {9, 15, 13, 7, 10}; // blue, yellow, orange, white, light blue; 1P is red
  for (int part = 0; part < 4; part++) {
    u32 from = like + ((part & 1) + (part >> 1) * 16) * 16, to = to_tiles + ((part & 1) + (part >> 1) * 16) * 16;
    for (int y = 0; y < 8; y++) {
      int line[2] = {g.vram[(from + y) & 0x7fff], g.vram[(from + y + 8) & 0x7fff]};
      if (!(part & 1)) { // the left half: a digit with a line around it
        line[0] = line[1] = 0;
        for (int x = 0; x < 8; x++) {
          int row = y + (part >> 1) * 8, c = 0;
          #define INK(i, j) ((i) >= 1 && (i) <= 6 && (j) >= 1 && (j) <= 11 && (k_shape[n][(j) - 1] >> (6 - (i)) & 1))
          for (int j = -1; j <= 1 && !c; j++) for (int i = -1; i <= 1; i++) if (INK(x + i, row + j)) { c = 1; break; }
          if (INK(x, row)) c = k_colour[n];
          #undef INK
          for (int b = 0; b < 4; b++) if (c >> b & 1) line[b >> 1] |= (b & 1 ? 0x8000 : 0x80) >> x;
        }
      }
      g.vram[(to + y) & 0x7fff] = (u16)line[0];
      g.vram[(to + y + 8) & 0x7fff] = (u16)line[1];
    }
  }
}
static u32 own_tiles(void) { return (u32)(g.obsel & 7) << 13; }
static void draw_labels(void) {
  u32 bank = own_tiles() + ((u32)((g.obsel >> 3 & 3) + 1) << 12);
  for (int n = 1; n < 5; n++) draw_label(own_tiles() + LABEL_1P * 16, bank + ((LABELS & 0xff) + (n - 1) * 2) * 16, n);
}

static void begin_choice(void) {
  memset(g.wram + BEEP, 0, SEAT - BEEP);
  g.wram[CHOOSING] = 1;
  for (int p = 0; p < g_party; p++) g.wram[AT + p] = (u8)p;
  g.wram[SHOWS] = 1; g.wram[SHOWS + 1] = 2;
  for (int r = 0; r < 6; r++) set16(RIDERS + r * RIDER + HAND_HELD, r < g_party);
  draw_labels();
  u32 like = HANDS_FROM;
  while (like < HANDS_TO && ram16(like + OBJECT_KIND) != HAND_KIND) like += RIDER;
  if (like == HANDS_TO) return;
  // Lists of sprites in this screen are four tables side by side: size, x, y, tile. Each player
  // gets one like that of player 1, and players 4 and 6 also the mirrored one of player 2.
  for (int n = 0; n < 8; n++) {
    int list = HAND_LISTS + n * 4, from = n < 6 ? LIST_1P : LIST_2P, p = n < 6 ? n : n == 6 ? 3 : 5;
    for (int t = 0; t < 4; t++) memcpy(g.wram + list + t * 0x1800, g.wram + from + t * 0x1800, 4);
    for (int i = 0; i < 2; i++) {
      u8 *tile = g.wram + list + 3 * 0x1800 + i * 2;
      if (tile[0] != LABEL_1P && tile[0] != LABEL_2P) continue;
      tile[0] = (u8)(p == 0 ? LABEL_1P : p == 1 ? LABEL_2P : LABELS + (p - 2) * 2);
      if (p >= 2) tile[1] |= LABELS >> 8;
    }
  }
  for (int p = 2, o = HANDS_FROM; p < g_party && o < HANDS_TO; o += RIDER) {
    if (ram16(o + OBJECT_KIND) || ram16(o)) continue;
    memcpy(g.wram + o, g.wram + like, RIDER);
    set16(o + HAND_PLAYER, p++ * 2);
  }
}

// Each frame, before the game would look at the buttons of its two players.
static bool choose(void) {
  u32 here = (u32)g.pb << 16 | g.pc;
  if (!g.wram[CHOOSING]) begin_choice();
  if (g.wram[CHOOSING] == 1) {
    bool all = true;
    for (int p = 0; p < g_party; p++) {
      int pressed = p < 2 ? ram16(FRESH + p * 2) : ram16(LATCH + p * 2), at = g.wram[AT + p];
      set16(LATCH + p * 2, 0);
      if (g.wram[TAKEN + p]) continue;
      if (pressed & 0x9000) {
        g.wram[TAKEN + p] = (u8)(at + 1);
        g.wram[CALLS + p] = 1;
        set16(RIDERS + at * RIDER + HAND_HELD, wide_leave());
        for (int q = 0; q < g_party; q++) // the others have to look for another one
          if (!g.wram[TAKEN + q] && g.wram[AT + q] == at) {
            g.wram[AT + q] = (u8)next_free(at, 1);
            if (g.wram[SHOWS + (q & 1)] == q + 1) show_choice(q);
          }
        continue;
      }
      all = false;
      if (pressed & 0x2f30) {
        g.wram[AT + p] = (u8)next_free(at, pressed & 0x0a20 ? -1 : 1);
        g.wram[BEEP] = 1;
        show_choice(p);
      }
    }
    for (int r = 0; r < 6; r++) {
      if (taken(r)) continue;
      int hands = 0;
      for (int p = 0; p < g_party; p++) hands |= g.wram[AT + p] == r;
      set16(RIDERS + r * RIDER + HAND_HELD, hands);
    }
    int done = ram16(DONE);
    done = !all ? 0 : !done ? PICKING : done < 0xc000 ? done + 1 : done;
    set16(DONE, done); set16(DONE + 2, done);
    g.wram[CHOOSING] = 2; // sounds bring the game back here
  }
  for (int p = 0; p < g_party; p++)
    if (g.wram[CALLS + p]) {
      g.wram[CALLS + p] = 0;
      const u8 *voice = image(place(VOICES) + ram16(RIDERS + g.wram[AT + p] * RIDER + OBJECT_KIND));
      g.a = (u16)(voice[0] | voice[1] << 8);
      return call_long(place(SPEAK), here);
    }
  if (g.wram[BEEP]) {
    g.wram[BEEP] = 0;
    g.a = 0x3b;
    return call_long(place(PLAY), here);
  }
  g.wram[CHOOSING] = 1;
  for (int k = 0; k < 2; k++)
    if (g.wram[ASK + k]) {
      g.wram[ASK + k] = 0;
      g.x = (u16)(k * 2);
      g.a = (u16)(g.wram[AT + g.wram[SHOWS + k] - 1] * 2);
      set16(PANEL_AT + k * 2, g.a);
      return call(place(DRAW), place(DRAWN));
    }
  return false;
}

static void move_hand(void) {
  int p = ram16(g.x + HAND_PLAYER) / 2, n = 0, i = 0;
  if (p >= g_party || !g.wram[CHOOSING]) return;
  for (int q = 0; q < g_party; q++) if (g.wram[AT + q] == g.wram[AT + p]) { i += q < p; n++; }
  int rider = RIDERS + g.wram[AT + p] * RIDER, aside = (2 * i - (n - 1)) * 5; // the ground is seen from a corner: as much of x as of y is to the right
  set16(g.x, n == 1 && p == 1 ? LIST_2P : HAND_LISTS + (n == 1 && p >= 2 && p & 1 ? 6 + p / 4 : p) * 4); // mirrored for every other one, but not in a crowd
  set16(g.x + 4, 0x3000);
  g.wram[g.x + 0x24] = 1;
  set16(g.x + WORD_X, ram16(rider + WORD_X) - 1 + aside);
  set16(g.x + WORD_Y, ram16(rider + WORD_Y) + 1 + aside);
  set16(g.x + 0x14, ram16(rider + 0x14) + 0x1c + ((ram16(BOB) & 0xe) >> 1));
}

static void end_choice(void) {
  int n = 0;
  for (int p = 0; p < g_party; p++) set16(SEAT + n++ * 2, ram16(RIDERS + (g.wram[TAKEN + p] ? g.wram[TAKEN + p] - 1 : g.wram[AT + p]) * RIDER + OBJECT_KIND));
  for (int r = 0; r < 6 && n < 6; r++) if (!taken(r)) set16(SEAT + n++ * 2, ram16(RIDERS + r * RIDER + OBJECT_KIND));
  memcpy(g.wram + SEATS, g.wram + SEAT, 12);
  set16(CHARACTER, ram16(SEAT));
  set16(CHARACTER + 2, ram16(SEAT + 2));
  g.wram[CHOOSING] = 0;
  g.wram[SEATED] = 1;
  g.wram[EARNED] = 0; // a new championship: nobody has anything yet
}

// ---- screens for two each ---------------------------------------------------------------------
static const u8 k_owned[] = {0x30, 0x34, 0x38, 0x3c, 0x40, 0x44}; // the tables by player in the block of the championship

static void collect(Snes *into, const Snes *from, int pair) { memcpy(into->wram + PURSE + pair * OWNED_SPAN, from->wram + KIND, OWNED_SPAN); }

static void swap(u32 a, u32 b, int n) { while (n--) { u8 t = g.wram[a]; g.wram[a++] = g.wram[b]; g.wram[b++] = t; } }

// The machine in g was that of the first two players: now it is that of others.
static void pair_up(int pair) {
  int first = pair * 2, lone = first + 1 >= g_party;
  for (int i = 0; i < 2 && first + i < 6 && pair; i++) {
    int k = first + i;
    swap(RIDERS + i * RIDER, RIDERS + k * RIDER, RIDER);
    swap(MORE + i * RIDER, MORE + k * RIDER, RIDER);
    swap(RANK + i * RIDER, RANK + k * RIDER, 2);
    swap(PLACE + i * 2, PLACE + k * 2, 2);
    swap(PLACE_2 + i * 2, PLACE_2 + k * 2, 2);
    swap(SEATS + i * 2, SEATS + k * 2, 2);
    swap(POINTS + i * 2, POINTS + k * 2, 2);
    swap(TROPHIES + i * 2, TROPHIES + k * 2, 2);
    set16(CHARACTER + i * 2, ram16(SEATS + i * 2));
    for (int r = 0; r < 6 && ram16(STEP) == RESULTS; r++) { // the table: player number * 2 by place, with the points above it
      int entry = ram16(SHOWN_RANKS + r * 2), who = (entry & 0xe) / 2;
      if (who == i || who == k) set16(SHOWN_RANKS + r * 2, (entry & ~0xe) | (who == i ? k : i) * 2);
    }
    for (u32 row = PRESSED + 1; row < sizeof k_table / sizeof *k_table; row++) memcpy(g.wram + k_table[row] + i * 2, g.wram + STORE + row * ROW + k * 2, 2);
  }
  for (u32 t = 0; t < sizeof k_owned; t++) memcpy(g.wram + OWNED + k_owned[t], g.wram + PURSE + pair * OWNED_SPAN + k_owned[t] - (KIND - OWNED), 4);
  for (int k = 0; k < 6; k++) set16(NUMBER + k * RIDER, k < (lone ? 1 : 2) ? k * 2 : 0x8000 | k * 2);
  set16(PLAYERS, lone ? 0 : 2);
  set16(OWNED, ram16(PLAYERS)); // from where the game takes it back after the results
  g.wram[PAIR] = (u8)pair;
  g.wram[PHASE] = PAIRS;
  g.wram[READY] = 0;
}

// The lap times are for one, the table is for two. In the game of 60 Hz no picture of the winner
// comes between: it is dark, and the table is made.
static bool at_table(void) {
  int sub = ram16(SUB), table = g_pal ? 11 : 5;
  return ram16(STEP) == RESULTS && (sub > table || (sub == table && (g_pal || !ram16(FADING))));
}

// Each frame of a championship, before its step: true, and it does nothing in this one.
static bool wait_for_others(void) {
  int step = ram16(STEP);
  switch (g.wram[PHASE]) {
    case SHARED: case RACE:
      if (step == SHOP || at_table()) {
        g.wram[THROUGH] = 0;
        for (int k = 0; k < g_party; k++) g.wram[THROUGH] += ram16(PLACE + k * 2) < 3;
        g.wram[PHASE] = SPLIT;
        return true;
      }
      if (step >= TRACK && step <= RESULTS && g.wram[PHASE] == SHARED) { g.wram[PHASE] = RACE; set16(PLAYERS, 0); }
      else if (step > RESULTS && g.wram[PHASE] == RACE) { g.wram[PHASE] = SHARED; set16(PLAYERS, 2); }
      return false;
    case PAIRS:
      if (step == SHOP || at_table()) return false;
      g.wram[READY] = 1;
      return true;
    default: return true;
  }
}

// The player with the least, or the most, in a table of words.
static int best_player(u32 table, bool most) {
  int best = 0;
  for (int p = 1; p < g_party; p++) {
    int a = ram16(table + p * 2), b = ram16(table + best * 2);
    if (most ? a > b : a < b) best = p;
  }
  return best;
}

// ---- hooks -------------------------------------------------------------------------------------
void party_configure(u8 *rom) {
  int n;
  const Site *s = sites(&n);
  s_rom = rom;
  g_party = s_follow = 0;
  for (int i = 0; i < n && i < MAX_SITES; i++) {
    const u8 *p = operand(s[i].pc);
    s_offset[i] = (u8)((p[0] | p[1] << 8) - k_table[s[i].row]);
  }
  for (int i = 0; i < RIDER_SITES; i++) {
    const u8 *p = operand(k_rider[g_pal][i]);
    s_named[i] = (u16)(p[0] | p[1] << 8);
  }
  write_words();
}

// After a state was loaded: it may be of a party, or of none.
void party_restore(void) {
  int players = g.wram[KEPT] >= 3 && g.wram[KEPT] <= PARTY_MAX && g.wram[PHASE] >= SHARED && g.wram[PHASE] <= PAIRS ? g.wram[KEPT] : 0;
  if (!players && s_rom && g.wram[KEPT] == 0x55) memset(g.wram + PURSE, 0, NOTES_END - PURSE); // power-on
  if (players != g_party) set_players(players);
}

bool party_racing(void) {
  int step = ram16(STEP);
  return g_party && g.wram[PHASE] == RACE && ram16(SCREEN) == 6 &&
         ((step >= RACING && step <= LAST_RACING) || (step == RESULTS && ram16(SUB) <= (g_pal ? 4 : 5)));
}


void party_follow(int rider) {
  rider = g_party && rider > 0 && rider < g_party ? rider : 0;
  if (rider == s_follow) return;
  s_follow = rider;
  point();
}

int party_followed(void) { return s_follow; }

// ---- before the start of a race -------------------------------------------------------------
// The picture sweeps over the track and then glides to the first rider, over whom a hand with
// "1P" shows who that is. In every view it is the rider of its player, and their number. The
// race starts when the picture has come to rest, which has to be at the same time in all of them.
enum { GLIDE_X = 4, GLIDE_Y = 2, PICTURE = 0x1c10, SPEED = 0x1c14, START_HAND = 0x30, POINTS_AT = 0x16, OBJECTS_END = 0x1790 };
static void aim(int p, int *x, int *y) { // where the picture is when rider p is in its middle, from where it is now
  const u32 r = (u32)(RIDERS + p * RIDER);
  *x = (s16)(ram16(r + 0xa) + ram16(r + 0xe) - 0x80 - ram16(PICTURE));
  *y = (s16)(((0x700 + ram16(r + 0xe) - ram16(r + 0xa)) >> 1) - ram16(r + 0x14) - ram16(PICTURE + 2));
}
static void glide(void) {
  int left = ram16(GLIDE), x, y;
  if (!left) // the first frame of it: all views show the same still
    for (int p = 0; p < g_party; p++) {
      aim(p, &x, &y);
      const int most = 2 + (abs(x) / GLIDE_X > abs(y) / GLIDE_Y ? abs(x) / GLIDE_X : abs(y) / GLIDE_Y);
      if (most > left) left = most;
    }
  aim(s_follow, &x, &y);
  if (left > 1) x /= left - 1, y /= left - 1, left--;
  else x = y = 0;
  set16(SPEED, x);
  set16(SPEED + 2, y);
  set16(GLIDE, left);
  g.z = left > 1; // not equal: not there yet
}
static void own_hand(void) {
  for (u32 o = HANDS_FROM; s_follow && o < OBJECTS_END; o += RIDER) {
    if (ram16(o + OBJECT_KIND) != START_HAND || ram16(o + POINTS_AT) != RIDERS) continue;
    set16(o + POINTS_AT, RIDERS + s_follow * RIDER);
    draw_label(own_tiles() + LABEL_1P * 16, own_tiles() + LABEL_1P * 16, s_follow - 1);
  }
}

bool party_hook(u32 pc) {
  int hook = 0;
  while (hook < HOOKS && k_hook[g_pal][hook] != pc) hook++;
  if (hook == HOOKS) return false;
  g.pb = (u8)(pc >> 16); // the machine may be in the middle of a function
  g.pc = (u16)pc;
  if (hook == HOME || (hook <= START && g_party_menu)) return title(hook);
  if (!g_party || ram16(DEMO)) return false;
  switch (hook) {
    case MODES: // a party has the championship: on to its difficulty
      set16(KIND, 0);
      set16(MENU, 5);
      memset(g.wram + WORDS, 0, 6 * RIDER);
      break;
    case HANDS: return choose();
    case CHOICE: return go(place(NOTHING));
    case HAND: move_hand(); return go(pc + 0x3b);
    case CHOSEN: end_choice(); return go(place(CHOSEN_END));
    case TURN: return wait_for_others() && go(place(IDLE));
    case DEAL: if (g.wram[SEATED]) memcpy(g.wram + SEATS, g.wram + SEAT, 12); break; // the row to choose from is dealt too
    case PASSED: g.y = g.wram[THROUGH]; break;
    case BEST: g.x = (u16)(RIDERS + best_player(PLACE, false) * RIDER); break; // while that one is among the first three, all go on
    case AWARD: g.x = (u16)((g_party - 1) * 2); return go(place(AWARD_LOOP));
    case FINALE: g.x = (u16)(best_player(TROPHIES, true) * 2); break;
    case SETUP:
      if (!ram16(SLOT)) { memset(g.wram + STORE, 0, SPAN - 2); set16(GLIDE, 0); } // the first rider of a new race
      g.y = (u16)((g_party - 1) * 2);
      break;
    case CENTRE: glide(); break;
    case HEIGHT: if (g.y) g.a = (u16)ram16(HEIGHT_1); break; // that of the first player for all
    case BOUND: g.a = (u16)((g_party - 1) * 2); break;
    case PARTS: // from what the player owns; the address runs over into the next bank, where that is kept
      if (g.y < g_party * 2) g.y = (u16)(PURSE + g.y / 4 * OWNED_SPAN + OWN_PARTS - (OWNED + 0x38) + (g.y & 2));
      else g.y = 0;
      break;
    case ALONE: if (g.x >= RIDERS + 6 * RIDER) g.z = 1; break; // not equal: the branch is taken
    case SOUND: g.a = 0; break; // as the game for one plays it
    case SPIN: g.a = (u16)ram16((g.d + 8) & 0xffff); break; // the first player's row
    case LAP: // each view has the times of its own player, as player 1
      if (g.x == RIDERS + s_follow * RIDER) {
        u32 lap = LAP_TABLE + (g.wram[LAPS + s_follow * RIDER] & 7) * 4;
        memcpy(g.wram + lap, g.wram + LAP_TIME, 4);
        memset(g.wram + LAP_TIME, 0, 4);
      }
      return go(place(LAP_END) + 1);
    case OVER: // the race goes on until every player is through; who is, rides on by the game's hand
      g.fn = 1;
      for (int k = 0; k < g_party; k++) g.fn &= g.wram[FINISHED + k * RIDER + 1] >> 7;
      break;
  }
  return false;
}

void party_vblank(void) {
  u32 h = 2166136261u ^ g.wram[COUNT];
  s_held = 0;
  if (!party_racing()) return;
  own_hand();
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
static void redraw(Snes *view) {
  view->wram[FLAGS] |= 0x07;
  view->wram[FLAGS + 1] |= 0x80;
}

// ---- machines -----------------------------------------------------------------------------------
static Snes s_machine[PARTY_MAX]; // those of the other pictures; [0] keeps the first while they run
static Snes s_moment; // of screens for two each: the one they all began from
static int s_count;               // so many pictures: of the first machine only, 0
static PartyLayout s_layout;
static int s_mended;
static int s_drew[PARTY_MAX]; // so many frames of this picture have been run: from the first on there is something to show, from the second on moments between

PartyLayout party_layout(void) { return s_layout; }
int party_pictures(void) { return s_count ? s_count : 1; }
int party_mended(void) { return s_mended; }
void party_save(void *dst) {
  static Snes now;
  if (s_layout != PARTY_PAIRS) { snes_state_save(dst); return; }
  now = g; // each two are in a machine of their own, and a state is of one: that from before they went apart
  g = s_moment;
  snes_state_save(dst);
  g = now;
}
bool party_waits(int k) { return s_layout == PARTY_PAIRS && k < s_count && (k ? &s_machine[k] : &g)->wram[READY]; }
void party_forget(void) { s_count = 0; s_layout = PARTY_WHOLE; }

static void press(int player, u16 buttons) {
  u8 *held = g.wram + STORE + HELD * ROW + player * 2, *pressed = g.wram + STORE + PRESSED * ROW + player * 2;
  u16 fresh = buttons & ~(held[0] | held[1] << 8);
  held[0] = (u8)buttons; held[1] = buttons >> 8;
  pressed[0] = (u8)fresh; pressed[1] = fresh >> 8;
  if (ram16(SCREEN) == 5) set16(LATCH + player * 2, ram16(LATCH + player * 2) | fresh); // the game may take two frames for one of its own
}

// The screens for two say PLAYER 1 and PLAYER 2, whoever they are: here are the other numbers, for
// the sign in the shop. b and a are the yellows, e the outline, a point the green sign itself.
static const char *const k_number[4][14] = {
  {".eeeeeee.", "eabbbbbae", "ebbeeabbe", "eee.eebbe", "....eebbe", "..eeabbae", "..ebbbae.", "..eeabbae", "....eebbe", "eee..ebbe", "ebbe.ebbe", "ebbeeabbe", "eabbbbbae", ".eeeeeee."},
  {"....eeeee", "...eabbbe", "...ebbbbe", "..eabbbbe", "..ebbebbe", ".eabaebbe", ".ebbeebbe", "eabaeebbe", "ebbbbbbbe", "ebbbbbbbe", "eeeeeebbe", ".....ebbe", ".....ebbe", ".....eeee"},
  {"eeeeeeeee", "ebbbbbbbe", "ebbbbbbbe", "ebbeeeeee", "ebbeeeee.", "ebbbbbbae", "eabbbbbbe", "eeeeeabbe", "....eebbe", "eee..ebbe", "ebbe.ebbe", "ebbeeabbe", "eabbbbbae", ".eeeeeee."},
  {"..eeeeee.", ".eabbbbae", "eabbeeabe", "ebbae.eee", "ebbe.....", "ebbeeeee.", "ebbbbbbae", "ebbaeabbe", "ebbe.ebbe", "ebbe.ebbe", "ebbe.ebbe", "ebbaeabbe", "eabbbbbae", ".eeeeeee."},
};
enum { SIGN = 0x2000, SIGN_WORD = SIGN + 0x5b * 16, SIGN_SUM = 2879077, TEXT = 0x5c00 }; // in video memory, both games; the sum of the tiles that say PLAYER

static void number_signs(int pair) {
  static const u16 k_first[4] = {0x59, 0x5a, 0x5e, 0x5f}, k_second[4] = {0x167, 0x168, 0x169, 0x16a}; // tiles of the 1 and the 2: two above two
  u32 sum = 0;
  if (ram16(STEP) == RESULTS) {
    for (int i = TEXT; i < TEXT + 0x3ff; i++)
      if ((g.vram[i + 1] & 0x1ff) == 'P' && ((g.vram[i] & 0x1ff) == '1' || (g.vram[i] & 0x1ff) == '2')) g.vram[i] += (u16)(pair * 2);
    return;
  }
  for (int i = 0; i < 3 * 16; i++) sum += g.vram[SIGN_WORD + i];
  if (ram16(STEP) != SHOP || sum != SIGN_SUM) return;
  for (int n = 0; n < 2; n++)
    for (int y = 2; y < 16; y++)
      for (int x = 1; x < 10; x++) {
        const char c = k_number[pair * 2 - 2 + n][y - 2][x - 1];
        int color = c == '.' ? (y == 2 ? 0xb : 0xf) : c - 'a' + 10, bit = 7 - x % 8;
        u16 *row = g.vram + SIGN + (n ? k_second : k_first)[y / 8 * 2 + x / 8] * 16 + y % 8;
        for (int plane = 0; plane < 4; plane++) {
          u16 *w = row + plane / 2 * 8, mask = (u16)(1 << (bit + plane % 2 * 8));
          *w = (u16)(color >> plane & 1 ? *w | mask : *w & ~mask);
        }
      }
}

// The buttons for the machine in g: its two players have the pads of the console.
static void feed(const u16 *pad, int k) {
  u16 one = pad[0], two = pad[1];
  if (g_party) {
    if (g.wram[PHASE] == PAIRS) {
      one = pad[k * 2];
      two = k * 2 + 1 < g_party ? pad[k * 2 + 1] : 0;
      if (k) number_signs(k);
    } else if (ram16(SCREEN) != 5 && !party_racing()) { // a screen for all
      one |= pad[2] | pad[4];
      two |= pad[3] | pad[5];
    }
    for (int p = 2; p < g_party; p++) press(p, pad[p]);
  }
  snes_set_input(0, one);
  snes_set_input(1, two);
}

// After a frame of the first machine: what the next one is shown by.
static void follow_up(PartyShow *show) {
  const int pairs = (g_party + 1) / 2;
  int views = party_racing() ? g_party : 0;
  if (g_party && g.wram[PHASE] == SPLIT) {
    if (!g.wram[EARNED]) { // everybody begins with what the first player has
      for (int k = 0; k < 3; k++) {
        collect(&g, &g, k);
        for (u32 t = 0; t < sizeof k_owned; t++) { u8 *own = g.wram + PURSE + k * OWNED_SPAN + k_owned[t] - (KIND - OWNED); memcpy(own + 2, own, 2); }
      }
      g.wram[EARNED] = 1;
    } else collect(&g, &g, 0);
    s_count = 0;
    g.wram[PHASE] = PAIRS;
  }
  if (g_party && g.wram[PHASE] == PAIRS) {
    bool ready = g.wram[READY];
    if (s_layout != PARTY_PAIRS || s_count != pairs) { // just begun, or a state of it was loaded
      s_machine[0] = s_moment = g;
      for (int k = 1; k < pairs; k++) {
        g = s_machine[0];
        pair_up(k);
        s_machine[k] = g;
        if (show) show(k, &s_machine[k], (const u32 (*)[MAX_W])g_fb);
      }
      g = s_machine[0];
      u8 waits = g.wram[READY];
      pair_up(0);
      g.wram[READY] = waits;
      memset(s_drew, 0, sizeof s_drew);
      s_layout = PARTY_PAIRS;
      s_count = pairs;
      return;
    }
    collect(&g, &g, 0);
    for (int k = 1; k < pairs; k++) { collect(&g, &s_machine[k], k); ready &= s_machine[k].wram[READY]; }
    if (!ready) return;
    for (int k = 0; k < 6; k++) if (k < g_party) set16(NUMBER + k * RIDER, k * 2);
    g.wram[READY] = 0;
    g.wram[PHASE] = SHARED;
    set16(PLAYERS, 2);
    party_forget();
    return;
  }
  if (s_layout == PARTY_VIEWS && views == s_count) {
    for (int k = 1; k < views; k++)
      if (party_race(&s_machine[k]) != party_race(&g)) { s_machine[k] = g; redraw(&s_machine[k]); s_mended++; } // it starts again from the first one's race
    return;
  }
  party_forget();
  if (!views) return;
  for (int k = 1; k < views; k++) { s_machine[k] = g; redraw(&s_machine[k]); if (show) show(k, &s_machine[k], (const u32 (*)[MAX_W])g_fb); }
  memset(s_drew, 0, sizeof s_drew);
  s_layout = PARTY_VIEWS;
  s_count = views;
}

// What the thread of picture k has to do. Its machine is in s_machine[k] between two frames,
// where the others can look at it.
static struct { const u16 *pad; const u8 *rom; int players, version; bool views, between; double t; } s_work;
static const u32 (*s_picture[PARTY_MAX])[MAX_W];

static void work(int k) {
  static PER_VIEW u8 *image;
  static PER_VIEW int version;
  if (!image) {
    snes_make_room();
    image = malloc((size_t)g_rom_mask + 1);
    if (!image) abort();
    g_unheard = true; // only the first machine is heard
    s_picture[k] = (const u32 (*)[MAX_W])g_fb;
  }
  if (version != s_work.version) {
    memcpy(image, s_work.rom, (size_t)g_rom_mask + 1);
    version = s_work.version;
  }
  g_rom = s_rom = image;
  if (s_work.between) { ppu_interpolate(s_drew[k] > 1 ? s_work.t : 1); return; }
  g_party = s_work.players;
  s_follow = s_work.views ? k : 0;
  point();
  g = s_machine[k];
  feed(s_work.pad, k);
  snes_run_frame();
  s_machine[k] = g;
  if (s_drew[k] < 2) s_drew[k]++;
}

static void set_to_work(void) {
  s_work.rom = s_rom;
  s_work.players = g_party;
  s_work.version = wide_version();
  s_work.views = s_layout == PARTY_VIEWS;
  if (!crew_begin(s_count - 1, work)) abort(); // no thread to be had: the system is out of everything
}

void party_frame(const u16 pad[PARTY_MAX], PartyShow *show) {
  const int others = s_count > 1 ? s_count : 0;
  party_follow(0);
  if (others) {
    s_work.pad = pad;
    s_work.between = false;
    set_to_work();
  }
  feed(pad, 0);
  snes_run_frame();
  if (others) crew_end();
  for (int k = 1; k < others && show && !g_opt.skip_render; k++) show(k, &s_machine[k], s_picture[k]);
  follow_up(show);
}

void party_between(double t, PartyShow *show) {
  const int others = s_count > 1 && s_drew[1] ? s_count : 0;
  if (others) {
    s_work.between = true;
    s_work.t = t;
    set_to_work();
  }
  ppu_interpolate(t);
  if (others) crew_end();
  for (int k = 1; k < s_count && show; k++) show(k, &s_machine[k], others ? s_picture[k] : (const u32 (*)[MAX_W])g_fb);
}
