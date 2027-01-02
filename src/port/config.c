#include "config.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const k_btn[BTN_COUNT] = {"b", "y", "select", "start", "up", "down", "left", "right", "a", "x", "l", "r"};
static const char *const k_do[BIND_COUNT - BTN_COUNT] = {"save_state", "load_state"}; // empty until somebody wants them

typedef struct { const char *name; enum { T_BOOL, T_INT, T_STR } type; size_t ofs, size; int lo, hi; const char *help; } Field;
#define F(n, t, lo, hi, help) {#n, t, offsetof(Config, n), sizeof(((Config *)0)->n), lo, hi, help}
static const Field k_fields[] = {
  F(rom, T_STR, 0, 0, "ROM to start; empty = look for roms/usa.sfc, then roms/eur.sfc"),
  F(aspect, T_STR, 0, 0, "4:3 (original picture), 16:10, 16:9 or 21:9; wide formats extend the track view"),
  F(square_pixels, T_BOOL, 0, 1, "1 = square pixels, 0 = 8:7 pixels as on a television"),
  F(integer_scale, T_BOOL, 0, 1, "only use whole-number scaling"),
  F(smooth, T_INT, 0, 4, "how the picture is made big: 0 = sharp pixels, 1 = smooth, 2 = rounded edges, 3 = 90s television, 4 = the same with stronger lines and curved glass"),
  F(fullscreen, T_BOOL, 0, 1, NULL),
  F(window_scale, T_INT, 1, 10, NULL),
  F(vsync, T_BOOL, 0, 1, NULL),
  F(no_sprite_limit, T_BOOL, 0, 1, "lift the 32 sprites per line limit (less flicker)"),
  F(overhaul, T_BOOL, 0, 1, "F6 toggles artwork, lighting, soft shadows and moving water in either race view. This leaves the camera unchanged."),
  F(night, T_BOOL, 0, 1, "the races are held at night: dark tracks, the street lamps of the city on, headlights to see by; needs overhaul = 1"),
  F(behind, T_BOOL, 0, 1, "F9 switches Camera View between Isometric (Classic) (0) and 3rd Person (1). Both work with overhaul on or off."),
  F(camera_motion, T_INT, 0, 100, "Chase camera motion, 0 = steady, 100 = full speed zoom, banking and jump smoothing"),
  F(camera_height, T_INT, 90, 110, "Chase camera height, distance and field of view in percent. 100 = original framing"),
  F(camera_distance, T_INT, 90, 110, NULL),
  F(camera_fov, T_INT, 90, 110, NULL),
  F(interpolate, T_BOOL, 0, 1, "smooth motion on displays faster than the game (75 Hz and up); adds one frame of delay"),
  F(display_rate, T_INT, 0, 1000, "refresh rate of the display in Hz for smooth motion; 0 = ask the system"),
  F(volume, T_INT, 0, 100, NULL),
  F(music_volume, T_INT, 0, 200, "replacement music, relative to the game's sound"),
  F(auto_resume, T_BOOL, 0, 1, "save on exit and continue there on the next start"),
  F(menu_hint, T_BOOL, 0, 1, "say at the start how to open the settings menu"),
  F(menu_sound, T_BOOL, 0, 1, "guitar in the settings menu"),
  F(rumble, T_BOOL, 0, 1, "controllers shake with crashes, hits, landings, turbos and rough ground"),
  F(player1_device, T_INT, 0, DEVICE_PAD + MAX_PADS - 1, "what player 1 plays with: 0 = a free controller and the keyboard, 1 = keyboard, 2 = first controller, 3 = second controller, ..."),
  F(player2_device, T_INT, 0, DEVICE_PAD + MAX_PADS - 1, "the same for player 2"),
  F(rewind_seconds, T_INT, 0, 120, "0 = off; about 2.7 MB per second"),
  F(fast_forward, T_INT, 2, 16, "speed while fast forward is held"),
  F(net_address, T_STR, 0, 0, "host to join, as ADDRESS or ADDRESS:PORT"),
  F(net_port, T_INT, 1, 65535, "UDP port for hosting online games"),
  F(net_delay, T_INT, 0, 10, "input delay in frames when hosting; raise it if online play jumps around"),
  F(net_upnp, T_BOOL, 0, 1, "while you host, ask the router to send the port to this PC (UPnP); 0 = you set that up in the router yourself"),
};
enum { NFIELDS = sizeof k_fields / sizeof *k_fields };

static void set_str(char *dst, size_t n, const char *src) { snprintf(dst, n, "%s", src); }

void config_defaults(Config *c) {
  static const char *const keys[BTN_COUNT] = {"Z", "A", "Right Shift", "Return", "Up", "Down", "Left", "Right", "X", "S", "Q", "W"};
  static const char *const keys2[BTN_COUNT] = {"F", "R", "Y", "U", "I", "K", "J", "L", "T", "G", "V", "B"};
  static const char *const pads[BTN_COUNT] = {"a", "x", "back", "start", "dpup", "dpdown", "dpleft", "dpright", "b", "y", "leftshoulder", "rightshoulder"};
  memset(c, 0, sizeof *c);
  set_str(c->aspect, sizeof c->aspect, "16:9");
  c->vsync = c->no_sprite_limit = c->interpolate = c->menu_hint = c->menu_sound = c->rumble = c->net_upnp = c->overhaul = true;
  c->window_scale = 3;
  c->camera_motion = 65;
  c->camera_height = c->camera_distance = c->camera_fov = 100;
  c->volume = 80;
  c->music_volume = 100;
  c->net_port = 7245;
  c->net_delay = 2;
  c->rewind_seconds = 20;
  c->fast_forward = 4;
  for (int b = 0; b < BTN_COUNT; b++) {
    set_str(c->key[0][b], sizeof c->key[0][b], keys[b]);
    set_str(c->key[1][b], sizeof c->key[1][b], keys2[b]);
    set_str(c->pad[b], sizeof c->pad[b], pads[b]);
  }
}

static char *trim(char *s) {
  while (*s == ' ' || *s == '\t') s++;
  char *e = s + strlen(s);
  while (e > s && strchr(" \t\r\n", e[-1])) *--e = 0;
  return s;
}

static void assign(Config *c, const char *name, const char *value) {
  if (!strcmp(name, "new_art")) name = "overhaul"; // its name up to 0.0.6, when the artwork was the only change
  for (int i = 0; i < NFIELDS; i++) {
    const Field *f = &k_fields[i];
    if (strcmp(name, f->name)) continue;
    void *p = (char *)c + f->ofs;
    if (f->type == T_STR) { set_str(p, f->size, value); return; }
    int v = atoi(value);
    v = v < f->lo ? f->lo : v > f->hi ? f->hi : v;
    if (f->type == T_BOOL) *(bool *)p = v; else *(int *)p = v;
    return;
  }
  for (int b = 0; b < BTN_COUNT; b++) {
    if (!strncmp(name, "p1.", 3) && !strcmp(name + 3, k_btn[b])) set_str(c->key[0][b], sizeof c->key[0][b], value);
    if (!strncmp(name, "p2.", 3) && !strcmp(name + 3, k_btn[b])) set_str(c->key[1][b], sizeof c->key[1][b], value);
    if (!strncmp(name, "pad.", 4) && !strcmp(name + 4, k_btn[b])) set_str(c->pad[b], sizeof c->pad[b], value);
  }
  for (int b = BTN_COUNT; b < BIND_COUNT; b++) {
    if (!strncmp(name, "key.", 4) && !strcmp(name + 4, k_do[b - BTN_COUNT])) set_str(c->key[0][b], sizeof c->key[0][b], value);
    if (!strncmp(name, "pad.", 4) && !strcmp(name + 4, k_do[b - BTN_COUNT])) set_str(c->pad[b], sizeof c->pad[b], value);
  }
}

bool config_load(Config *c, const char *path) {
  FILE *f = fopen(path, "r");
  if (!f) return false;
  char line[1200];
  while (fgets(line, sizeof line, f)) {
    char *s = trim(line), *eq = strchr(s, '=');
    if (*s == '#' || !eq) continue;
    *eq = 0;
    assign(c, trim(s), trim(eq + 1));
  }
  fclose(f);
  // the second layout was empty before it had keys of its own
  bool none = true;
  for (int b = 0; b < BTN_COUNT; b++) none &= !c->key[1][b][0];
  if (none) {
    static Config d;
    config_defaults(&d);
    for (int b = 0; b < BTN_COUNT; b++) {
      bool free = true;
      for (int o = 0; o < BIND_COUNT; o++) free &= strcmp(c->key[0][o], d.key[1][b]) != 0;
      if (free) set_str(c->key[1][b], sizeof c->key[1][b], d.key[1][b]);
    }
  }
  return true;
}

bool config_save(const Config *c, const char *path) {
  FILE *f = fopen(path, "w");
  if (!f) return false;
  for (int i = 0; i < NFIELDS; i++) {
    const Field *d = &k_fields[i];
    const void *p = (const char *)c + d->ofs;
    if (d->help) fprintf(f, "# %s\n", d->help);
    if (d->type == T_STR) fprintf(f, "%s = %s\n", d->name, (const char *)p);
    else fprintf(f, "%s = %d\n", d->name, d->type == T_BOOL ? *(const bool *)p : *(const int *)p);
  }
  fprintf(f, "\n# keyboard, SDL key names; p2 is the second layout, for two players on one keyboard\n");
  for (int p = 0; p < 2; p++) for (int b = 0; b < BTN_COUNT; b++) fprintf(f, "p%d.%s = %s\n", p + 1, k_btn[b], c->key[p][b]);
  fprintf(f, "\n# game controllers, SDL button names, the same for all of them\n");
  for (int b = 0; b < BTN_COUNT; b++) fprintf(f, "pad.%s = %s\n", k_btn[b], c->pad[b]);
  fprintf(f, "\n# a key and a button of your own for the save state of the chosen slot; F5 and F7 do it as well\n");
  for (int b = BTN_COUNT; b < BIND_COUNT; b++) fprintf(f, "key.%s = %s\npad.%s = %s\n", k_do[b - BTN_COUNT], c->key[0][b], k_do[b - BTN_COUNT], c->pad[b]);
  return fclose(f) == 0;
}
