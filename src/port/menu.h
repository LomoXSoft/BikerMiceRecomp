// The settings menu over the game: F1, or L3 and R3 held together.
#pragma once
#include <SDL.h>
#include <stdbool.h>
#include "config.h"
#include "looks.h"
#include "riff.h"

enum { MENU_W = 256, MENU_H = 224, SHOT_W = 184, SHOT_H = 80 };

typedef enum {
  M_FULLSCREEN, M_WINDOW, M_ASPECT, M_PIXELS, M_LOOK, M_INTEGER, M_VSYNC, M_INTERPOLATE, M_SPRITES, M_OVERHAUL, M_NIGHT, M_BEHIND,
  M_CAMERA_MOTION, M_CAMERA_HEIGHT, M_CAMERA_DISTANCE, M_CAMERA_FOV,
  M_VOLUME, M_MUSIC, M_GUITAR,
  M_DEVICE, M_BIND, M_DEFAULTS, M_PLAYER,
  M_CONTINUE, M_SAVE, M_LOAD, M_RUMBLE, M_RESUME, M_HINT, M_RESET, M_QUIT,
  M_HOST, M_JOIN, M_ADDRESS, M_DELAY, M_UPNP, M_COPY, M_LEAVE,
  M_LESSON
} MenuId;

typedef struct { // what a slot of save states holds
  bool used;
  char when[32];     // the day and time it was saved
  int w;             // the picture of that moment is this wide and SHOT_H high
  const Uint32 *px;  // NULL: saved without one
} MenuSlot;

typedef struct {
  Config *cfg;
  int *slot;                 // of save states
  void (*apply)(MenuId id);  // a setting has changed, or an action was chosen
  const MenuSlot *(*slot_info)(int slot);
  void (*sound)(Riff id);
  const char *(*controller)(int n);                         // name of the controller plugged in as number n, from 0; NULL: none
  void (*plays_with)(int player, char *text, size_t size);  // what that comes to at the moment, in one line
} MenuHost;

typedef enum { MENU_UP, MENU_DOWN, MENU_LEFT, MENU_RIGHT, MENU_OK, MENU_BACK, MENU_PREV_TAB, MENU_NEXT_TAB } MenuInput;

void menu_init(const MenuHost *host);
void menu_open(void);
void menu_open_at(MenuId id);
// Where an online game stands. During one, what belongs to both players cannot be changed.
typedef enum { ONLINE_NOT, ONLINE_WAITING, ONLINE_CALLING, ONLINE_PLAYING } MenuOnline;
#define MENU_MARK "\1" // around a word of the status: shown in another color
void menu_online(MenuOnline state, const char *status); // status: up to six lines for the page, broken as needed
void menu_close(void);
bool menu_is_open(void);
void menu_input(MenuInput in);
// A key was pressed. False when it means nothing here and may do its usual work.
bool menu_key(SDL_Keycode key, Uint16 mod);
void menu_text(const char *utf8);                // typed characters, for the address
// While the menu waits for a new button: the name of one that was pressed. False when it does not wait.
bool menu_pad_button(const char *name);
void menu_pad_type(SDL_GameControllerType type); // of the controller in use, for the names of its buttons
void menu_message(const char *text);             // shown in place of the help until the next input
const Uint32 *menu_logo(int *w, int *h);         // the logo of the game as ARGB, or NULL in a build without a ROM
void menu_draw(Uint32 *argb);                    // MENU_W * MENU_H pixels
extern const char *const g_look_names[LOOKS];
void menu_draw_hint(Uint32 *argb);               // how to open the menu, for the first seconds
void menu_draw_note(Uint32 *argb, const char *text); // one line over the game
