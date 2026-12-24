// One side of a scripted online session over a bad simulated line.
//   nettest ROM host|join PORT FRAMES LOSS% LATENCY_MS   or   nettest ROM offline 0 FRAMES 0 0
// Prints the hash of the final state; all three must agree.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/core/widescreen.h"
#include "../src/port/net.h"
#include "../src/port/rom.h"
#ifdef _WIN32
#include <windows.h>
#define sleep_ms(n) Sleep(n)
#else
#include <unistd.h>
#define sleep_ms(n) usleep((n) * 1000)
#endif

enum { DELAY = 2, EXTRA = 46 };

// What the player presses at a frame: walk through the menus into a race, then erratic driving.
static u16 pad(int player, int n) {
  if (g_pal) n -= 100; // the European intro takes longer
  if (n < 1000) return 0;
  if (n < 1070) return player ? 0 : n < 1004 ? 0x400 : n >= 1060 && n < 1064 ? 0x1000 : 0;
  if (n < 3000) return (n - 1150) % 80 < 4 ? 0x8000 : 0;
  u32 h = (u32)(n / 7 + player * 7919) * 2654435761u;
  return 0x8000 | (h >> 28 & 3) << 8 | (h >> 26 & 1) << 14;
}

int main(int argc, char **argv) {
  if (argc < 7) return 2;
  u8 *rom;
  u32 size;
  char err[512];
  const RomInfo *info = rom_load(argv[1], &rom, &size, err, sizeof err);
  if (!info) { fprintf(stderr, "%s\n", err); return 1; }
  snes_init(rom, size, info->pal);
  exec_init(rom_image(info));
  int frames = atoi(argv[4]);
  s16 drop[1024];
  if (!strcmp(argv[2], "offline")) {
    wide_configure(rom, EXTRA);
    snes_reset();
    for (int n = 0; n < frames; n++) {
      for (int p = 0; p < 2; p++) snes_set_input(p, n < DELAY ? 0 : pad(p, n - DELAY));
      snes_run_frame();
      while (audio_read(drop, 512) > 0) {}
    }
    u8 *st = malloc(snes_state_size());
    snes_state_save(st);
    u64 h = 1469598103934665603ull, w;
    for (size_t i = 0; i + 8 <= snes_state_size(); i += 8) { memcpy(&w, st + i, 8); h = (h ^ w) * 1099511628211ull; h ^= h >> 29; }
    if (g.music.song != 0x43) { fprintf(stderr, "the script did not reach a race\n"); return 1; }
    printf("%016llx\n", (unsigned long long)h);
    return 0;
  }
  bool join = !strcmp(argv[2], "join");
  NetConfig cfg = {.join = join ? "127.0.0.1" : NULL, .port = atoi(argv[3]), .delay = DELAY, .extra = EXTRA, .rom = rom,
                   .test_loss = atoi(argv[5]), .test_latency = atoi(argv[6])};
  if (!net_open(&cfg, err, sizeof err)) { fprintf(stderr, "%s\n", err); return 1; }
  u64 hash = 0;
  bool done = false;
  int linger = 0, idle = 0;
  while (linger < 300) { // stay a little so that the other side gets our last inputs
    NetState s = net_poll();
    if (s != NET_CONNECTING && s != NET_RUNNING) {
      if (done) break;
      fprintf(stderr, "%s: session ended with state %d at frame %d\n", argv[2], s, net_frame());
      return 1;
    }
    if (!done && net_state_hash(frames, &hash)) done = true;
    if (done) linger++;
    int n = net_frame();
    if (n < frames + 6 || !done) {
      if (net_advance(pad(join, n))) idle = 0; else { idle++; sleep_ms(1); }
      while (audio_read(drop, 512) > 0) {}
    } else sleep_ms(1);
    if (idle > 20000) { fprintf(stderr, "%s: stuck at frame %d\n", argv[2], n); return 1; }
  }
  printf("%016llx\n", (unsigned long long)hash);
  fprintf(stderr, "%s: %d frames, %d rollbacks\n", argv[2], net_frame(), net_rollbacks());
  return 0;
}
