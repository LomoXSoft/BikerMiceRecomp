// Headless runner used by the build and the tests: no window, no audio device.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../core/crew.h"
#include "../core/party.h"
#include "../core/widescreen.h"
#include "rom.h"

static u32 hash(const void *p, size_t n, u32 h) {
  const u8 *b = p;
  while (n--) h = (h ^ *b++) * 16777619u;
  return h;
}

// "frame:mask,frame:mask,...": the last entry at or before this frame is held.
static u16 pad_at(const char *q, int frame) {
  u16 pad = 0;
  while (*q) {
    char *e;
    long at = strtol(q, &e, 0);
    if (e == q || *e != ':') break;
    long mask = strtol(e + 1, &e, 0);
    if (at <= frame) pad = (u16)mask;
    q = *e == ',' ? e + 1 : e;
  }
  return pad;
}

// The picture that was asked for is ready, with its machine.
static int s_picture;
static bool s_hashing;
static u32 s_hash, s_race;
static const char *s_path;
static double s_tween;
static void shown(int k, const Snes *m, const u32 (*fb)[MAX_W]) {
  if (k != s_picture) return;
  if (s_hashing) {
    u32 h = hash(&m->a, 14, 2166136261u);
    h = hash(&m->clk, sizeof m->clk, h); h = hash(m->wram, sizeof m->wram, h); h = hash(m->vram, sizeof m->vram, h);
    h = hash(m->cgram, sizeof m->cgram, h); h = hash(m->oam, sizeof m->oam, h); h = hash(m->apu.ram, sizeof m->apu.ram, h);
    s_hash = hash(fb, sizeof g_fb, h);
    s_race = party_race(m);
  }
  if (s_path && s_tween < 0) {
    int w = SCREEN_W + 2 * g_opt.extra, h = ppu_height();
    FILE *o = fopen(s_path, "wb");
    fprintf(o, "P6 %d %d 255\n", w, h);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { u32 c = fb[y][x]; fputc(c >> 16 & 255, o); fputc(c >> 8 & 255, o); fputc(c & 255, o); }
    fclose(o);
  }
}

int main(int argc, char **argv) {
  const char *rom_path = NULL, *cov = NULL, *shots = NULL, *script[2] = {"", ""}, *pcm = NULL, *wram = NULL;
  int frames = 600, every = 0, hash_every = 0;
  int burst_first = 0, burst_last = 0;
  int extra = 0, behind_from = 0;
  double tween = -1;
  bool interp = false, stats = false;
  for (int i = 1; i < argc; i++) {
    #define OPT(n) !strcmp(argv[i], n) && i + 1 < argc
    if (OPT("--frames")) frames = atoi(argv[++i]);
    else if (OPT("--coverage")) cov = argv[++i];
    else if (OPT("--input")) script[0] = argv[++i];
    else if (OPT("--input2")) script[1] = argv[++i];
    else if (OPT("--shots")) shots = argv[++i];
    else if (OPT("--every")) every = atoi(argv[++i]);
    else if (OPT("--burst")) { // extra consecutive shots around a turn or impact
      if (sscanf(argv[++i], "%d,%d", &burst_first, &burst_last) != 2 || burst_first < 1 || burst_last < burst_first) {
        fprintf(stderr, "expected --burst first,last frame numbers\n");
        return 2;
      }
    }
    else if (OPT("--hash")) hash_every = atoi(argv[++i]);
    else if (OPT("--pcm")) pcm = argv[++i];
    else if (OPT("--wram")) wram = argv[++i];
    else if (OPT("--extra")) extra = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--multiplayer")) g_party_menu = 1; // the title offers it; in a party the others do as the first, a little later
    else if (OPT("--picture")) s_picture = atoi(argv[++i]); // of a party: hashes and shots are of this one
    else if (!strcmp(argv[i], "--no-sprite-limit")) g_opt.no_sprite_limit = true;
    else if (!strcmp(argv[i], "--new-art")) g_opt.new_art = true;
    else if (!strcmp(argv[i], "--lights")) g_opt.lights = true;
    else if (!strcmp(argv[i], "--in-turn")) g_crew_in_turn = true; // serial views and rendering for comparison
    else if (!strcmp(argv[i], "--behind")) g_opt.chase = true;
    else if (OPT("--camera")) {
      int motion, height, distance, fov;
      if (sscanf(argv[++i], "%d,%d,%d,%d", &motion, &height, &distance, &fov) != 4 ||
          motion < 0 || motion > 100 || height < 90 || height > 110 ||
          distance < 90 || distance > 110 || fov < 90 || fov > 110) {
        fprintf(stderr, "expected --camera motion,height,distance,fov in percent\n");
        return 2;
      }
      g_opt.camera_motion = motion;
      g_opt.camera_height = height - 100;
      g_opt.camera_distance = distance - 100;
      g_opt.camera_fov = fov - 100;
    }
    else if (OPT("--behind-from")) behind_from = atoi(argv[++i]); // like pressing F9 during a race
    else if (!strcmp(argv[i], "--night")) g_opt.lights = g_opt.night = true;
    else if (OPT("--mute-song")) g_opt.mute_song[strtol(argv[++i], NULL, 16) & 255] = true;
    else if (OPT("--tween")) { tween = atof(argv[++i]); g_opt.interpolate = true; }
    else if (!strcmp(argv[i], "--interp")) interp = true;
    else if (!strcmp(argv[i], "--stats")) stats = true;
    else rom_path = argv[i];
  }
  if (!rom_path) { fprintf(stderr, "usage: headless ROM [--frames N] [--interp] [--input f:mask,...] [--hash N]\n"); return 2; }
  u8 *rom;
  u32 size;
  char err[512];
  const RomInfo *info = rom_load(rom_path, &rom, &size, err, sizeof err);
  if (!info) { fprintf(stderr, "%s\n", err); return 1; }
  if (cov) g_coverage = calloc(1, 1 << 24);
  snes_init(rom, size, info->pal);
  wide_configure(rom, extra);
  const RecompImage *image = interp ? NULL : rom_image(info);
  if (!interp && !image) { fprintf(stderr, "this build has no recompiled code for %s\n", info->name); return 1; }
  exec_init(image);
  party_configure(rom);
  FILE *au = pcm ? fopen(pcm, "wb") : NULL;
  char path[1024];
  for (int n = 0; n < frames; n++) {
    if (behind_from && n + 1 == behind_from) g_opt.chase = true;
    u16 pad[PARTY_MAX];
    for (int p = 0; p < PARTY_MAX; p++) pad[p] = p && g_party && !(p < 2 && *script[p]) ? pad_at(script[0], n - 9 * p) : p < 2 ? pad_at(script[p], n) : 0;
    s_hashing = hash_every && n % hash_every == hash_every - 1;
    s_path = NULL;
    if (shots && ((every && n % every == every - 1) || (n + 1 >= burst_first && n + 1 <= burst_last))) {
      snprintf(path, sizeof path, "%s_%05d.ppm", shots, n + 1);
      s_path = path;
    }
    s_tween = tween;
    party_frame(pad, shown);
    #define FIRST() if (s_picture == 0 || party_pictures() == 1) shown(s_picture, &g, (const u32 (*)[MAX_W])g_fb)
    FIRST();
    if (tween >= 0) { // after hashing: must not influence the machine
      bool hashed = s_hashing;
      s_hashing = false;
      s_tween = -1;
      party_between(tween, shown);
      FIRST();
      s_hashing = hashed;
    }
    s16 buf[2048 * 2];
    for (int k; (k = audio_read(buf, 2048)) > 0;) if (au) fwrite(buf, 4, k, au);
    if (s_hashing && g_party_menu) printf("%d %08x %08x %d\n", n + 1, s_hash, s_race, party_layout() == PARTY_WHOLE ? 0 : party_pictures() + 10 * party_layout());
    else if (s_hashing) printf("%d %08x\n", n + 1, s_hash);
  }
  if (au) fclose(au);
  if (wram) { FILE *o = fopen(wram, "wb"); fwrite(g.wram, 1, sizeof g.wram, o); fclose(o); }
  if (cov) { // merge with an existing file so several play-throughs can be accumulated
    static u8 seen[1 << 24];
    FILE *o = fopen(cov, "r");
    unsigned a, m;
    if (o) { while (fscanf(o, "%x %x", &a, &m) == 2) seen[a & 0xffffff] |= m; fclose(o); }
    o = fopen(cov, "w");
    for (u32 i = 0; i < 1 << 24; i++) if ((g_coverage[i] |= seen[i])) fprintf(o, "%06x %x\n", i, g_coverage[i]);
    fclose(o);
  }
  if (stats) fprintf(stderr, "interpreted instructions: %llu, recompiled calls: %llu, frames: %d, song %02x\n",
                     (unsigned long long)g_interp_steps, (unsigned long long)g_recomp_calls, frames, g.music.song);
  return 0;
}
