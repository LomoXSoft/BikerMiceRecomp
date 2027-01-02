#pragma once
#include <stdbool.h>

// The buttons of the game, then what the program does itself at a key or button.
enum { BTN_B, BTN_Y, BTN_SELECT, BTN_START, BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_A, BTN_X, BTN_L, BTN_R, BTN_COUNT,
       DO_SAVE = BTN_COUNT, DO_LOAD, BIND_COUNT };

enum { DEVICE_AUTO, DEVICE_KEYBOARD, DEVICE_PAD, MAX_PADS = 8 }; // DEVICE_PAD + n: the controller that was plugged in as number n

typedef struct {
  char rom[1024];
  char net_address[64]; // of the host of the last online game
  char aspect[8];       // 4:3, 16:10, 16:9 or 21:9
  bool square_pixels;   // false: 8:7 pixels like on a CRT
  bool integer_scale, fullscreen, vsync, no_sprite_limit, interpolate, auto_resume, menu_hint, menu_sound, rumble;
  bool net_upnp;        // a hosted game asks the router to open its port
  bool night;           // with the overhaul: the races are held at night
  bool behind;          // the races are seen from behind the bike
  int camera_motion, camera_height, camera_distance, camera_fov;
  bool overhaul;        // artwork, lights, shadows and water in either race view
  int smooth;           // LOOK_* in looks.h; the name is from when it was a switch
  int player1_device, player2_device; // DEVICE_*: what each player plays with
  int window_scale, volume, music_volume, net_port, net_delay, display_rate, rewind_seconds, fast_forward;
  char key[2][BIND_COUNT][32]; // SDL key names; the second layout is for two players on one keyboard. DO_* are in the first only.
  char pad[BIND_COUNT][32];    // SDL game controller button names
} Config;

void config_defaults(Config *c);
bool config_load(Config *c, const char *path); // false when the file does not exist
bool config_save(const Config *c, const char *path);
