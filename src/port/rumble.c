#include "rumble.h"
#include <string.h>

// The game keeps two records of 0x50 bytes for each of the six riders; the players come first.
enum { RIDERS = 6, BODY = 0x700, BIKE = 0x1780, RECORD = 0x50 };
enum { SCREEN = 0x3a, STEP = 0x80, SECOND_PLAYER = 0x90, RACE = 6, GO = 8 }; // the title's demo runs on other screens
enum { GROUND = 1, AIR = 2, SPIN = 4, THROWN = 6, BLOWN_UP = 9 }; // what a rider does; 5, 7 and 8 are other hits
enum { BUMP = 2, MUTATED = 0x24 }; // who or what touches: another rider, on and off while they rub; Karbunkle's beam
enum { QUAKE = 3 };  // the item
enum { ROUGH = 4 };  // how far the game lifts a bike that rattles over rough ground; 1 is the engine

typedef struct { int act, touch, fall, speed, attacks, item, lift; } Rider;

static Rider s_before[RIDERS];
static bool s_known;
static int s_calm[2]; // frames since the last bump
static struct { int strength, frames; } s_now[2];

void rumble_forget(void) { s_known = false; }

static int word(const uint8_t *p) { return (int16_t)(p[0] | p[1] << 8); }

static Rider look(const uint8_t *wram, int k) {
  const uint8_t *body = wram + BODY + k * RECORD, *bike = wram + BIKE + k * RECORD;
  return (Rider){.act = word(body + 0x24), .touch = word(body + 0x44), .lift = word(body + 0x4e), .fall = -(word(body + 0x20) * 256 + body[0x1f]),
                 .speed = word(bike + 0x10), .attacks = word(bike + 0x46), .item = word(bike + 0x4e)};
}

// Motors in percent. The strongest of a frame counts, and it is not cut short by a weaker one.
static void shake(int p, Rumble *out, int low, int high, int ms) {
  int strength = low * 2 + high;
  if (s_now[p].frames > 0 && strength < s_now[p].strength) return;
  s_now[p].strength = strength;
  s_now[p].frames = ms * 60 / 1000;
  *out = (Rumble){(uint16_t)(low * 65535 / 100), (uint16_t)(high * 65535 / 100), ms};
}

static int limit(int v, int hi) { return v < hi ? v : hi; }

// The higher the jump, the harder. 256 is one pixel per frame.
static void land(int p, Rumble *out, int fall) {
  if (fall > 256) shake(p, out, limit(fall * 18 / 256, 80), limit(fall * 8 / 256, 40), 160);
}

// After a high jump the bike hits the ground and bounces, all in the air for the game: from
// one frame to the next it rises again, with one of a few round speeds.
static bool bounces(const Rider *was, const Rider *is) {
  return was->act == AIR && is->act == AIR && was->fall > 0 && is->fall < 0 && is->fall % 256 == 0;
}

static void feel(int p, const Rider *was, const Rider *is, Rumble *out) {
  s_calm[p]++;
  if (is->act != was->act) {
    if (is->act == BLOWN_UP) shake(p, out, 100, 100, 800);
    else if (is->act == THROWN) shake(p, out, 85, 70, 400);
    else if (is->act == SPIN) shake(p, out, 55, 40, 400);
    else if (is->act > SPIN) shake(p, out, 90, 75, 500);
    else if (is->act == GROUND && was->act == AIR) land(p, out, is->fall > was->fall ? is->fall : was->fall);
  }
  if (bounces(was, is)) land(p, out, was->fall);
  if (is->touch == BUMP) {
    if (s_calm[p] > 15) shake(p, out, 35, 45, 130);
    s_calm[p] = 0;
  }
  if (is->touch == MUTATED && was->touch != MUTATED) shake(p, out, 85, 80, 500); // the only hit that lets them ride on
  if (is->act == GROUND && was->act == GROUND) {
    // rough ground: a knock each time the game throws the bike up, harder the faster it goes
    if (is->lift == ROUGH && was->lift != ROUGH && is->speed > 200) shake(p, out, 18 + limit(is->speed / 100, 26), 25, 70);
    int gain = is->speed - was->speed;
    if (was->speed > 300 && is->speed < -50) shake(p, out, 40 + limit(was->speed / 40, 60), 30 + limit(was->speed / 60, 40), 260); // a wall
    else if (gain < -350) shake(p, out, 40, 35, 180);        // along a wall, or into something slow
    else if (gain > 550 && is->speed > 3400) shake(p, out, 45, 90, 900); // nitro, or a charge
    else if (gain > 550) shake(p, out, 20, 60, 250);         // a dash or a power slide
  }
  if (is->attacks == was->attacks - 1) shake(p, out, 15, 45, 110); // their own attack
}

void rumble_frame(const uint8_t *wram, Rumble out[2]) {
  memset(out, 0, 2 * sizeof *out);
  for (int p = 0; p < 2; p++) if (s_now[p].frames > 0) s_now[p].frames--;
  if (wram[SCREEN] != RACE || wram[STEP] != GO) { s_known = false; return; }
  Rider now[RIDERS];
  for (int k = 0; k < RIDERS; k++) now[k] = look(wram, k);
  if (s_known) {
    int players = word(wram + SECOND_PLAYER) ? 2 : 1;
    for (int k = 0; k < RIDERS; k++)
      if (s_before[k].item == QUAKE && !now[k].item) for (int p = 0; p < players; p++) shake(p, &out[p], 90, 30, 900);
    for (int p = 0; p < players; p++) feel(p, &s_before[p], &now[p], &out[p]);
  } else memset(s_now, 0, sizeof s_now);
  memcpy(s_before, now, sizeof now);
  s_known = true;
}
