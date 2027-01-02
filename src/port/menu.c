#include "menu.h"
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "font.h"

typedef enum { K_BOOL, K_INT, K_ASPECT, K_LOOK, K_SLOT, K_DEVICE, K_BIND, K_PLAYER, K_ACTION, K_TEXT, K_LESSON } Kind;
typedef struct {
  MenuId id;
  Kind kind;
  const char *label, *help;
  size_t ofs;           // in Config, for K_BOOL and K_INT
  const char *off, *on; // K_BOOL
  int lo, hi, step;     // K_INT
  const char *format;
  int button;           // K_BIND
} Item;
#define SWITCH(id, field, label, off, on, help) {id, K_BOOL, label, help, offsetof(Config, field), off, on, 0, 0, 0, NULL, 0}
#define NUMBER(id, field, label, lo, hi, step, format, help) {id, K_INT, label, help, offsetof(Config, field), NULL, NULL, lo, hi, step, format, 0}
#define OTHER(id, kind, label, help) {id, kind, label, help, 0, NULL, NULL, 0, 0, 0, NULL, 0}
#define BUTTON(b, label, help) {M_BIND, K_BIND, label, help, 0, NULL, NULL, 0, 0, 0, NULL, b}

static const Item k_picture[] = {
  SWITCH(M_FULLSCREEN, fullscreen, "Display", "Window", "Fullscreen", NULL),
  NUMBER(M_WINDOW, window_scale, "Window size", 1, 10, 1, "%dx", NULL),
  OTHER(M_ASPECT, K_ASPECT, "Aspect ratio", "Wide formats show more of the track."),
  SWITCH(M_PIXELS, square_pixels, "Pixel shape", "As on a TV", "Square", NULL),
  OTHER(M_LOOK, K_LOOK, "Picture style", NULL),
  SWITCH(M_INTEGER, integer_scale, "Whole-number scaling", "Off", "On", "Every pixel the same size, with a border."),
  SWITCH(M_VSYNC, vsync, "V-Sync", "Off", "On", NULL),
  SWITCH(M_INTERPOLATE, interpolate, "Smooth motion", "Off", "On", "Extra pictures on displays of 75 Hz and more.\nAdds one frame of delay."),
  SWITCH(M_SPRITES, no_sprite_limit, "Sprite flicker", "As on the console", "Reduced", NULL),
  SWITCH(M_OVERHAUL, overhaul, "Visual overhaul", "Off", "On", "F6 toggles art, lights, shadows and waves.\nYour camera view stays the same."),
  SWITCH(M_NIGHT, night, "Time of day", "Day", "Night", "Night: dark tracks, street lamps on,\nand headlights to see by."),
  SWITCH(M_BEHIND, behind, "Camera View", "Isometric (Classic)", "3rd Person", "F9 switches cameras. Choose 3rd Person\nto adjust motion and framing."),
  NUMBER(M_CAMERA_MOTION, camera_motion, "Chase motion", 0, 100, 5, "%d%%", "Speed zoom, banking and softer landings.\nSet to 0 for a steady chase camera."),
  NUMBER(M_CAMERA_HEIGHT, camera_height, "Camera height", 90, 110, 1, "%d%%", "Raise or lower the chase camera.\n100% is the original height."),
  NUMBER(M_CAMERA_DISTANCE, camera_distance, "Camera distance", 90, 110, 1, "%d%%", "How far behind the bike to ride.\n100% is the original distance."),
  NUMBER(M_CAMERA_FOV, camera_fov, "Field of view", 90, 110, 1, "%d%%", "Increase to see more of the track.\n100% is the original chase view."),
};
static const Item k_sound[] = {
  NUMBER(M_VOLUME, volume, "Volume", 0, 100, 5, "%d", NULL),
  NUMBER(M_MUSIC, music_volume, "Replacement music", 0, 200, 5, "%d", "For your own files in the music folder,\nrelative to the game's sound."),
  SWITCH(M_GUITAR, menu_sound, "Menu guitar", "Off", "On", "Riffs while you are in here."),
};
static const Item k_controls[] = {
  OTHER(M_PLAYER, K_PLAYER, "Controls of", "The rows below are theirs."),
  OTHER(M_DEVICE, K_DEVICE, "Device", NULL),
  BUTTON(BTN_B, "Speed up", "Also confirms in the game's menus."),
  BUTTON(BTN_X, "Brake", NULL),
  BUTTON(BTN_LEFT, "Steer left", NULL), BUTTON(BTN_RIGHT, "Steer right", NULL),
  BUTTON(BTN_Y, "Attack", "Vinnie jumps with it. Also leaves the shop."),
  BUTTON(BTN_A, "Use item", "Stops the item box, then uses what it shows."),
  BUTTON(BTN_L, "Power slide left", "Hold it in a bend, or tap it to ram a rider."),
  BUTTON(BTN_R, "Power slide right", "Hold it in a bend, or tap it to ram a rider."),
  BUTTON(BTN_DOWN, "Lean back", "Jump further. With speed up: a wheelie."),
  BUTTON(BTN_UP, "Lean forward", "Land sooner after a jump."),
  BUTTON(BTN_START, "Pause", "Also confirms in the game's menus."),
  BUTTON(BTN_SELECT, "Select", "Moves the choice at the title, nothing else."),
  BUTTON(DO_SAVE, "Save state", "Like F5. Bind the same again to clear it."),
  BUTTON(DO_LOAD, "Load state", "Like F7. Bind the same again to clear it."),
  OTHER(M_DEFAULTS, K_ACTION, "Restore defaults", "For the keys or buttons listed here."),
};
static const Item k_game[] = {
  OTHER(M_CONTINUE, K_ACTION, "Back to the game", "Crank it up and ride."),
  OTHER(M_SAVE, K_SLOT, "Save state", NULL),
  OTHER(M_LOAD, K_SLOT, "Load state", NULL),
  SWITCH(M_RUMBLE, rumble, "Vibration", "Off", "On", "Crashes, hits, turbos and rough ground\nshake the controller."),
  SWITCH(M_RESUME, auto_resume, "Continue at next start", "Off", "On", "Saves when you quit and goes on from there."),
  SWITCH(M_HINT, menu_hint, "Hint at the start", "Off", "On", "How to open this menu, for a few seconds."),
  OTHER(M_RESET, K_ACTION, "Restart the console", "Goes back to the title. Saved states stay."),
  OTHER(M_QUIT, K_ACTION, "Quit", "Leaving the band already?"),
};
static const Item k_online[] = {
  OTHER(M_HOST, K_ACTION, "Host a game", NULL),
  OTHER(M_JOIN, K_ACTION, "Join a game", NULL),
  OTHER(M_ADDRESS, K_TEXT, "Host's address", NULL),
  NUMBER(M_DELAY, net_delay, "Input delay", 0, 10, 1, "%d frames", "More makes a far connection smoother.\nWhat the host has set counts for both."),
  SWITCH(M_UPNP, net_upnp, "Router port", "By hand", "Automatic", "Your router is asked to let players in."),
  OTHER(M_COPY, K_ACTION, "Copy my address", "To send it to the other player."),
  OTHER(M_LEAVE, K_ACTION, "Leave the online game", NULL),
};
// How to play: a page each, in place of rows.
static const Item k_play[] = {
  OTHER(M_LESSON, K_LESSON, "Riding", NULL), OTHER(M_LESSON, K_LESSON, "Turbos and jumps", NULL),
  OTHER(M_LESSON, K_LESSON, "Attacks and items", NULL), OTHER(M_LESSON, K_LESSON, "The riders", NULL),
  OTHER(M_LESSON, K_LESSON, "How to win", NULL),
};
typedef struct { const char *what, *how; int buttons; char join; int b[2]; } Lesson;
static const Lesson k_lessons[sizeof k_play / sizeof *k_play][7] = {
  {{"Speed up", NULL, 1, 0, {BTN_B}},
   {"Brake", NULL, 1, 0, {BTN_X}},
   {"Steer", NULL, 2, '/', {BTN_LEFT, BTN_RIGHT}},
   {"Power slide", "Hold it while you steer into a bend, and you\ncome out faster.", 2, '/', {BTN_L, BTN_R}},
   {"Side-swipe", "Tap it to slam into the rider beside you.\nNot for Modo, Limburger and Karbunkle.", 2, '/', {BTN_L, BTN_R}},
   {"Wheelie", "Carries you over rough ground and bombs.\nNot for Limburger and Karbunkle.", 2, '+', {BTN_DOWN, BTN_B}}},
  {{"Dash", "Tap speed up quickly for a short burst.", 1, 0, {BTN_B}},
   {"Flying start", "Hold both, then let go of the brake.", 2, '+', {BTN_X, BTN_B}},
   {"Jump further", "Lean back while you are in the air.", 1, 0, {BTN_DOWN}},
   {"Land sooner", "Lean forward while you are in the air.", 1, 0, {BTN_UP}},
   {"Landing", "Tap it all through the jump, and you shoot\noff as soon as you touch the ground.", 1, 0, {BTN_B}}},
  {{"Attack", "All riders have their own. Each lap gives\nyou three, or more with the shop's shots.", 1, 0, {BTN_Y}},
   {"Drop a bomb", "For those behind you. Costs one attack.", 2, '+', {BTN_DOWN, BTN_Y}},
   {"Items", "The box at the top spins after each lap.\nPress to stop it, and again to use what it is:\nnitro, shield, earthquake, clock or money.", 1, 0, {BTN_A}},
   {"Armour", "The red balls at the top right. A hit costs\none, and with none left you blow up.", 0, 0, {0}}},
  {{"Throttle", "Tornado Shot, throws them into the air.", 0, 0, {0}},
   {"Vinnie", "Shooting Star: attack to jump, again to dive.", 0, 0, {0}},
   {"Modo", "Bionic Crash, a tackle that really hurts.", 0, 0, {0}},
   {"Limburger", "Plutarkian Beam, lightning that freezes them.", 0, 0, {0}},
   {"Grease Pit", "Grease Gun. A fast bike, but bad in bends.", 0, 0, {0}},
   {"Dr. Karbunkle", "Mutation Beam, makes them Fred the Mutant.", 0, 0, {0}}},
  {{"Main race", "Five races of five laps make a round.\nThe best three go on to the next one.", 0, 0, {0}},
   {"Battle race", "Be the last one riding, or the first to finish.\nWhoever blows up is out.", 0, 0, {0}},
   {"Money", "For a good place, and for blowing others up.", 0, 0, {0}},
   {"Shop", "Engine for speed, tyres for grip, armour\nagainst hits, shots for more attacks.", 0, 0, {0}}},
};
#define TAB(name, items) {name, items, sizeof items / sizeof *items}
static const struct { const char *name; const Item *items; int count; } k_tabs[] = {
  TAB("PICTURE", k_picture), TAB("SOUND", k_sound), TAB("CONTROLS", k_controls), TAB("GAME", k_game), TAB("ONLINE", k_online), TAB("HOW TO PLAY", k_play)};
enum { TABS = sizeof k_tabs / sizeof *k_tabs, WAIT_MS = 6000 };
static const char *const k_aspects[] = {"4:3", "16:10", "16:9", "21:9"};
const char *const g_look_names[LOOKS] = {"Sharp", "Smooth", "Rounded edges", "90s TV", "90s TV, curved"};
static const char *const k_look_help[LOOKS] = {
  "Every pixel of the console, clean and square.", "Pixels that blend into each other.",
  "Steps become lines, a bit like a cartoon.", "The glow and the lines of a picture tube.",
  "Curved glass, stronger lines and more glow."};

static MenuHost s_host;
static bool s_open, s_waiting;
static MenuOnline s_online;
static char s_status[400];
static bool s_typing;      // the address
static char s_typed[64];
static int s_tab, s_sel[TABS];
static int s_top[TABS];    // the first row in sight, on a page with more rows than room
static int s_player;       // whose controls the page shows
static int s_device;       // and which of them: 0, 1 a layout of the keyboard, 2 the buttons of the controllers
static Uint32 s_wait_until, s_opened, s_moved;
static const Item *s_sure; // an action that asks for a second press
static char s_message[128];
static int s_style;        // names of buttons: 0 Xbox, 1 PlayStation, 2 Nintendo
static bool s_by_pad;      // the last input came from a controller

// Third-person controls follow Camera View at the end of Picture.
static int visible_rows(int tab) {
  int n = k_tabs[tab].count;
  if (k_tabs[tab].items == k_picture && !s_host.cfg->behind)
    while (n && k_picture[n - 1].id != M_BEHIND) n--;
  return n;
}

static const Item *selected(void) {
  // F9 can hide the selected slider even while the menu is open.
  int n = visible_rows(s_tab);
  if (s_sel[s_tab] >= n) s_sel[s_tab] = n - 1;
  return &k_tabs[s_tab].items[s_sel[s_tab]];
}

static bool locked(const Item *it) {
  switch (it->id) {
    case M_WINDOW: return s_host.cfg->fullscreen;
    case M_NIGHT: return !s_host.cfg->overhaul;
    case M_ASPECT: case M_PIXELS: case M_SPRITES: case M_SAVE: case M_LOAD: case M_RESET:
    case M_HOST: case M_JOIN: case M_ADDRESS: case M_DELAY: case M_UPNP: return s_online != ONLINE_NOT;
    case M_COPY: return s_online != ONLINE_WAITING;
    case M_LEAVE: return s_online == ONLINE_NOT;
    default: return false;
  }
}

void menu_init(const MenuHost *host) { s_host = *host; }
bool menu_is_open(void) { return s_open; }
void menu_message(const char *text) { snprintf(s_message, sizeof s_message, "%s", text); }
void menu_open(void) {
  s_open = true;
  s_waiting = s_typing = false;
  s_sure = NULL;
  s_message[0] = 0;
  s_opened = s_moved = SDL_GetTicks();
  s_host.sound(RIFF_OPEN);
}
void menu_close(void) {
  s_open = s_waiting = s_typing = false;
}

static void select_item(MenuId id) {
  for (int t = 0; t < TABS; t++)
    for (int i = 0; i < k_tabs[t].count; i++)
      if (k_tabs[t].items[i].id == id) { s_tab = t; s_sel[t] = i; s_moved = SDL_GetTicks(); return; }
}
void menu_open_at(MenuId id) {
  menu_open();
  select_item(id);
}

void menu_online(MenuOnline state, const char *status) {
  if (state != s_online) {
    s_sure = NULL;
    s_typing = false;
    // the action that just became impossible gives way to its counterpart
    if (s_open && k_tabs[s_tab].items == k_online) select_item(state == ONLINE_NOT ? M_HOST : M_LEAVE);
  }
  s_online = state;
  snprintf(s_status, sizeof s_status, "%s", status);
}

void menu_pad_type(SDL_GameControllerType type) {
  s_by_pad = true;
  switch (type) {
    case SDL_CONTROLLER_TYPE_PS3: case SDL_CONTROLLER_TYPE_PS4: case SDL_CONTROLLER_TYPE_PS5: s_style = 1; break;
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO: case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT: case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: s_style = 2; break;
    default: s_style = 0;
  }
}

// ---- controls ----------------------------------------------------------------------------
// The page lists what the chosen player plays with: keys, or the buttons that all controllers
// share. "Automatic" is both, and shows those of what was used last. Player 2 has the second
// layout of the keyboard while player 1 is on it as well.
static void find_device(void) {
  if (s_waiting) return; // not under the feet of a new key
  int device = s_player ? s_host.cfg->player2_device : s_host.cfg->player1_device;
  if (device >= DEVICE_PAD || (device == DEVICE_AUTO && s_by_pad)) s_device = 2;
  else s_device = s_player && s_host.cfg->player1_device < DEVICE_PAD;
}

static char *binding(int device, int button) {
  return device == 2 ? s_host.cfg->pad[button] : s_host.cfg->key[button < BTN_COUNT ? device : 0][button];
}

static const char *button_name(const char *name) {
  static const char *const k[][4] = {
    {"a", "A", "Cross", "A"}, {"b", "B", "Circle", "B"}, {"x", "X", "Square", "X"}, {"y", "Y", "Triangle", "Y"},
    {"back", "Back", "Share", "Minus"}, {"start", "Start", "Options", "Plus"}, {"guide", "Guide", "PS", "Home"},
    {"leftshoulder", "LB", "L1", "L"}, {"rightshoulder", "RB", "R1", "R"},
    {"lefttrigger", "LT", "L2", "ZL"}, {"righttrigger", "RT", "R2", "ZR"}, {"leftstick", "L3", "L3", "L3"}, {"rightstick", "R3", "R3", "R3"},
    {"dpup", "D-pad up", "D-pad up", "D-pad up"}, {"dpdown", "D-pad down", "D-pad down", "D-pad down"},
    {"dpleft", "D-pad left", "D-pad left", "D-pad left"}, {"dpright", "D-pad right", "D-pad right", "D-pad right"}};
  for (size_t i = 0; i < sizeof k / sizeof *k; i++) if (!strcmp(name, k[i][0])) return k[i][1 + s_style];
  return name;
}

// The new key or button. Whatever used it before gets the old one in exchange. What the
// program does itself can also go without: the key or button it has takes it away again,
// it never takes one from the game, and it loses its own to the game without an exchange.
static void bind_to(const char *name) {
  int button = selected()->button, first = s_device == 2 ? 2 : 0, last = s_device == 2 ? 2 : 1;
  char old[32], *mine = binding(s_device, button);
  snprintf(old, sizeof old, "%s", mine);
  if (button >= BTN_COUNT && !SDL_strcasecmp(old, name)) name = "";
  for (int d = first; *name && button >= BTN_COUNT && d <= last; d++)
    for (int b = 0; b < BTN_COUNT; b++)
      if (!SDL_strcasecmp(binding(d, b), name)) { menu_message("The game already uses that one."); return; }
  for (int d = first; *name && d <= last; d++)
    for (int b = 0; b < BIND_COUNT; b++)
      if (!SDL_strcasecmp(binding(d, b), name)) snprintf(binding(d, b), 32, "%s", b < BTN_COUNT ? old : "");
  s_message[0] = 0;
  snprintf(mine, 32, "%s", name);
  s_waiting = false;
  s_host.apply(M_BIND);
}

// Keys that already do something else while playing.
static bool reserved(SDL_Keycode k) {
  return (k >= SDLK_F1 && k <= SDLK_F12) || (k >= SDLK_0 && k <= SDLK_9) || k == SDLK_p || k == SDLK_o || k == SDLK_TAB
      || k == SDLK_BACKSPACE;
}

bool menu_pad_button(const char *name) {
  find_device();
  if (!s_waiting) return false;
  if (s_device == 2) bind_to(name);
  else if (!strcmp(name, "b")) s_waiting = false;
  return true;
}

static void restore_defaults(void) {
  static Config d;
  config_defaults(&d);
  if (s_device == 2) memcpy(s_host.cfg->pad, d.pad, sizeof d.pad);
  else {
    memcpy(s_host.cfg->key[s_device], d.key[s_device], BTN_COUNT * sizeof d.key[0][0]);
    memcpy(s_host.cfg->key[0][BTN_COUNT], d.key[0][BTN_COUNT], (BIND_COUNT - BTN_COUNT) * sizeof d.key[0][0]);
  }
  // a key of the defaults may have moved to the other player
  if (s_device < 2)
    for (int b = 0; b < BTN_COUNT; b++)
      for (int o = 0; o < BTN_COUNT; o++) {
        char *other = s_host.cfg->key[!s_device][o];
        if (*other && !SDL_strcasecmp(other, d.key[s_device][b])) *other = 0;
      }
  menu_message("Restored.");
  s_host.apply(M_DEFAULTS);
}

// ---- the address ---------------------------------------------------------------------------
static bool in_address(char c) { return SDL_isalnum((unsigned char)c) || c == '.' || c == ':' || c == '-'; }
void menu_text(const char *utf8) {
  if (!s_typing) return;
  size_t n = strlen(s_typed);
  for (; *utf8 && n + 1 < sizeof s_typed; utf8++) if (in_address(*utf8)) s_typed[n++] = *utf8;
  s_typed[n] = 0;
}
static void type_done(bool keep) {
  s_typing = false;
  if (!keep) return;
  snprintf(s_host.cfg->net_address, sizeof s_host.cfg->net_address, "%s", s_typed);
  s_host.apply(M_ADDRESS);
  if (s_typed[0]) select_item(M_JOIN);
}
// With a controller: up and down turn the last character, right adds one, left takes it away.
static void type_by_pad(MenuInput in) {
  static const char wheel[] = "0123456789.:-abcdefghijklmnopqrstuvwxyz";
  enum { N = sizeof wheel - 1 };
  size_t n = strlen(s_typed);
  switch (in) {
    case MENU_UP: case MENU_DOWN: {
      if (!n) { menu_text("1"); break; }
      const char *at = strchr(wheel, SDL_tolower((unsigned char)s_typed[n - 1]));
      int i = at ? (int)(at - wheel) : 0;
      s_typed[n - 1] = wheel[(i + (in == MENU_UP ? 1 : N - 1)) % N];
      break;
    }
    case MENU_RIGHT: menu_text("0"); break;
    case MENU_LEFT: if (n) s_typed[n - 1] = 0; break;
    case MENU_OK: type_done(true); break;
    case MENU_BACK: type_done(false); break;
    default: break;
  }
}
static void type_key(SDL_Keycode key, Uint16 mod) {
  size_t n = strlen(s_typed);
  if (key == SDLK_RETURN || key == SDLK_KP_ENTER) type_done(true);
  else if (key == SDLK_ESCAPE || key == SDLK_F1) type_done(false);
  else if (key == SDLK_BACKSPACE && n) s_typed[(mod & KMOD_CTRL) ? 0 : n - 1] = 0;
  else if (key == SDLK_DELETE) s_typed[0] = 0;
  else if ((key == SDLK_v && (mod & KMOD_CTRL)) || (key == SDLK_INSERT && (mod & KMOD_SHIFT))) {
    char *clip = SDL_GetClipboardText();
    s_typed[0] = 0;
    if (clip) menu_text(clip);
    SDL_free(clip);
  }
}

// ---- input -------------------------------------------------------------------------------
static int step_to(int v, int dir, int lo, int hi, int step, bool around) {
  v += dir * step;
  if (around) return v > hi ? lo : v < lo ? hi : v;
  return SDL_clamp(v, lo, hi);
}

// dir is -1 or 1 for left and right; "around" when the confirm button steps through the values.
static void change(const Item *it, int dir, bool around) {
  char *field = (char *)s_host.cfg + it->ofs;
  switch (it->kind) {
    case K_BOOL: *(bool *)field = !*(bool *)field; break;
    case K_INT: {
      int before = *(int *)field;
      *(int *)field = step_to(before, dir, it->lo, it->hi, it->step, around);
      if (*(int *)field == before) return;
      break;
    }
    case K_ASPECT: {
      enum { N = sizeof k_aspects / sizeof *k_aspects };
      int i = 0;
      while (i < N && strcmp(k_aspects[i], s_host.cfg->aspect)) i++;
      i = i == N ? 0 : step_to(i, dir, 0, N - 1, 1, true); // the file may name another one
      snprintf(s_host.cfg->aspect, sizeof s_host.cfg->aspect, "%s", k_aspects[i]);
      break;
    }
    case K_LOOK: s_host.cfg->smooth = step_to(s_host.cfg->smooth, dir, 0, LOOKS - 1, 1, true); break;
    case K_SLOT: *s_host.slot = step_to(*s_host.slot, dir, 0, 9, 1, true); return;
    case K_PLAYER: s_player ^= 1; return;
    case K_DEVICE: {
      int *device = s_player ? &s_host.cfg->player2_device : &s_host.cfg->player1_device, pads = 2; // two are always offered
      for (int k = pads; k < MAX_PADS; k++) if (s_host.controller(k)) pads = k + 1;
      *device = step_to(*device, dir, 0, DEVICE_PAD + pads - 1, 1, true);
      break;
    }
    case K_LESSON: s_sel[s_tab] = step_to(s_sel[s_tab], dir, 0, k_tabs[s_tab].count - 1, 1, true); s_moved = SDL_GetTicks(); return;
    default: return;
  }
  s_host.apply(it->id);
}

static void confirm(const Item *it) {
  if (it->kind == K_BIND) {
    s_waiting = true;
    s_wait_until = SDL_GetTicks() + WAIT_MS;
  } else if (it->id == M_DEFAULTS) restore_defaults();
  else if (it->id == M_CONTINUE) menu_close();
  else if (it->kind == K_TEXT) {
    s_typing = true;
    snprintf(s_typed, sizeof s_typed, "%s", s_host.cfg->net_address);
  } else if (it->id == M_JOIN && !s_host.cfg->net_address[0]) {
    select_item(M_ADDRESS);
    menu_message("First the address of the host.");
  } else if (it->id == M_HOST || it->id == M_JOIN || it->id == M_COPY) s_host.apply(it->id);
  else if (it->id == M_LEAVE) {
    if (s_online == ONLINE_PLAYING && s_sure != it) { s_sure = it; return; }
    s_sure = NULL;
    s_host.apply(it->id);
  } else if (it->id == M_RESET || it->id == M_QUIT) {
    if (s_sure != it) { s_sure = it; return; }
    menu_close();
    s_host.apply(it->id);
  } else if (it->kind == K_SLOT) s_host.apply(it->id);
  else change(it, 1, true);
}

void menu_input(MenuInput in) {
  find_device();
  if (s_waiting) return;
  if (s_typing) { type_by_pad(in); return; }
  const Item *it = selected();
  int n = visible_rows(s_tab), *sel = &s_sel[s_tab];
  s_message[0] = 0;
  if (in != MENU_OK) s_sure = NULL;
  if (in <= MENU_DOWN || in >= MENU_PREV_TAB) s_moved = SDL_GetTicks();
  bool volume = (it->id == M_VOLUME || it->id == M_MUSIC) && (in == MENU_LEFT || in == MENU_RIGHT || in == MENU_OK);
  if (!volume) s_host.sound(in <= MENU_DOWN ? RIFF_MOVE : RIFF_PICK); // volumes are heard when they change
  switch (in) {
    case MENU_UP: *sel = (*sel + n - 1) % n; break;
    case MENU_DOWN: *sel = (*sel + 1) % n; break;
    case MENU_PREV_TAB: s_tab = (s_tab + TABS - 1) % TABS; break;
    case MENU_NEXT_TAB: s_tab = (s_tab + 1) % TABS; break;
    case MENU_BACK: menu_close(); break;
    case MENU_LEFT: case MENU_RIGHT: case MENU_OK:
      if (locked(it)) menu_message(it->id == M_WINDOW ? "Only for the window." : it->id == M_LEAVE ? "There is none at the moment." : it->id == M_COPY ? "Only while you wait for player 2." : it->id == M_NIGHT ? "Needs Visual overhaul." : "Not during an online game.");
      else if (in == MENU_OK) confirm(it);
      else change(it, in == MENU_LEFT ? -1 : 1, false);
  }
}

bool menu_key(SDL_Keycode key, Uint16 mod) {
  s_by_pad = false;
  find_device();
  if (s_waiting) {
    if (key == SDLK_ESCAPE || key == SDLK_F1) s_waiting = false;
    else if (s_device != 2) {
      const char *name = SDL_GetKeyName(key);
      if (reserved(key)) menu_message("That key already does something else.");
      else if (*name && strlen(name) < 32) { s_message[0] = 0; bind_to(name); }
    }
    return true;
  }
  if (key == SDLK_RETURN && (mod & KMOD_ALT)) return false;
  if (s_typing) { type_key(key, mod); return true; }
  switch (key) {
    case SDLK_UP: menu_input(MENU_UP); break;
    case SDLK_DOWN: menu_input(MENU_DOWN); break;
    case SDLK_LEFT: menu_input(MENU_LEFT); break;
    case SDLK_RIGHT: menu_input(MENU_RIGHT); break;
    case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: menu_input(MENU_OK); break;
    case SDLK_ESCAPE: case SDLK_F1: menu_input(MENU_BACK); break;
    case SDLK_PAGEUP: menu_input(MENU_PREV_TAB); break;
    case SDLK_PAGEDOWN: menu_input(MENU_NEXT_TAB); break;
    case SDLK_TAB: menu_input(mod & KMOD_SHIFT ? MENU_PREV_TAB : MENU_NEXT_TAB); break;
    default: return !(key >= SDLK_F2 && key <= SDLK_F12);
  }
  return true;
}

// ---- drawing -----------------------------------------------------------------------------
// The look is that of the game's world, all but the logo drawn here: a garage wall in a steel frame,
// kerbs like those of the tracks, tyre marks, and a wheel that shows where you are.
static Uint32 *s_px;
enum { C_SHADOW = 0xff48104c, C_STEEL = 0xff8890a8, C_STEEL_LIGHT = 0xffd8e0f0, C_STEEL_DARK = 0xff383c54, C_TYRE = 0xff181420,
       C_ROAD = 0xff50485c, C_GOLD = 0xfff8b828, C_RED = 0xffc82020 };
// letters shine from top to bottom
typedef const Uint32 Ink[8];
static Ink k_white = {0xffffffff, 0xffffffff, 0xffffffff, 0xfff8ecff, 0xfff0d4fc, 0xffe8bcf4, 0xffe0a8ec, 0xffd898e4};
static Ink k_gold = {0xfff8f090, 0xfff8e868, 0xfff8d840, 0xfff8c030, 0xfff8a828, 0xfff89020, 0xfff07818, 0xffe86818};
static Ink k_plain = {0xffc8bcd4, 0xffc8bcd4, 0xffc4b4d0, 0xffbcaccc, 0xffb4a0c4, 0xffac98bc, 0xffa890b8, 0xffa088b0};
static Ink k_dim = {0xff70647c, 0xff70647c, 0xff70647c, 0xff686074, 0xff686074, 0xff60586c, 0xff60586c, 0xff585064};

static void box(int x, int y, int w, int h, Uint32 c) {
  for (int j = SDL_max(y, 0); j < SDL_min(y + h, MENU_H); j++)
    for (int i = SDL_max(x, 0); i < SDL_min(x + w, MENU_W); i++) s_px[j * MENU_W + i] = c;
}

static Uint32 mix(Uint32 a, Uint32 b, int t) { // t of 256, colours only
  Uint32 c = 0xff000000;
  for (int k = 0; k < 24; k += 8) c |= (Uint32)(((int)(a >> k & 255) * (256 - t) + (int)(b >> k & 255) * t) >> 8) << k;
  return c;
}

// The next letter of a UTF-8 text as a place in the font.
static int letter(const char **s) {
  static const char extra[] = FONT_EXTRA;
  const char *t = *s;
  int n = 1;
  while ((t[n] & 0xc0) == 0x80) n++;
  *s += n;
  if (n == 1) return *t >= 32 && *t < 127 ? *t - 32 : '?' - 32;
  for (int i = 0; n == 2 && extra[i * 2]; i++) if (!memcmp(extra + i * 2, t, 2)) return 95 + i;
  return '?' - 32;
}
static bool dot(int g, int x, int y) { return k_font[g / FONT_ROW][y][g % FONT_ROW * 6 + x] == '#'; }
static int letter_width(int g) {
  if (!g) return 3;
  for (int x = 4; x > 0; x--) for (int y = 0; y < 8; y++) if (dot(g, x, y)) return x + 1;
  return 1;
}
static int text_width(const char *s) {
  int w = 0;
  while (*s)
    if (*s == *MENU_MARK) s++; // takes no room
    else w += letter_width(letter(&s)) + 1;
  return w ? w - 1 : 0;
}
// MENU_MARK before and after a part of the text shows it in gold: what the reader has to find.
static int text(int x, int y, const char *s, Ink ink) {
  const Uint32 *now = ink;
  while (*s) {
    if (*s == *MENU_MARK) { now = now == ink ? k_gold : ink; s++; continue; }
    int g = letter(&s), w = letter_width(g);
    for (int pass = 0; pass < 2; pass++) // the shadow first
      for (int j = 0; j < 8; j++) for (int i = 0; i < w; i++) if (dot(g, i, j)) box(x + i + !pass, y + j + !pass, 1, 1, pass ? now[j] : C_SHADOW);
    x += w + 1;
  }
  return x;
}
static void text_middle(int y, const char *s, Ink ink) { text((MENU_W - text_width(s)) / 2, y, s, ink); }

static void title(int x, int y, const char *s) { // twice the size and leaning forward
  for (int pass = 0; pass < 2; pass++) {
    int at = x;
    for (const char *t = s; *t;) {
      int g = letter(&t), w = letter_width(g);
      for (int j = 0; j < 14; j++)
        for (int i = 0; i < w; i++)
          if (dot(g, i, j / 2)) {
            int px = at + i * 2 + (13 - j) / 3;
            if (pass) box(px, y + j, 3, 1, k_gold[j / 2]);
            else box(px - 1, y + j - 1, 6, 4, C_SHADOW);
          }
      at += w * 2 + 4;
    }
  }
}

static int cap(int x, int y, const char *s) { // a key or button
  int w = text_width(s);
  box(x, y - 2, w + 6, 11, C_STEEL);
  box(x + 1, y - 1, w + 4, 9, C_STEEL_DARK);
  text(x + 3, y, s, k_white);
  return x + w + 6 + 3;
}

static void kerb(int y) { // the striped edge of the tracks
  static const Uint32 stripe[] = {0xfff0e8f0, 0xffb040c0, 0xfff0e8f0, 0xfff8a028};
  for (int j = 0; j < 4; j++) for (int x = 6; x < MENU_W - 6; x++) s_px[(y + j) * MENU_W + x] = mix(stripe[(x + j) / 6 % 4], 0, j * 28);
}

// A shape with an outline, turned by some angle, sprayed over what is there (strength of 256).
static void shape(const float (*p)[2], int n, float ox, float oy, float angle, float size, Uint32 fill, Uint32 line, int strength) {
  float q[32][2], c = cosf(angle) * size, s = sinf(angle) * size, x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
  for (int i = 0; i < n; i++) {
    q[i][0] = ox + p[i][0] * c - p[i][1] * s;
    q[i][1] = oy + p[i][0] * s + p[i][1] * c;
    x0 = fminf(x0, q[i][0]); x1 = fmaxf(x1, q[i][0]); y0 = fminf(y0, q[i][1]); y1 = fmaxf(y1, q[i][1]);
  }
  for (int y = SDL_max((int)y0 - 2, 0); y < SDL_min(y1 + 3, MENU_H); y++)
    for (int x = SDL_max((int)x0 - 2, 0); x < SDL_min(x1 + 3, MENU_W); x++) {
      bool in = false;
      float near = 1e9f;
      for (int i = 0, j = n - 1; i < n; j = i++) {
        float ax = q[i][0], ay = q[i][1], bx = q[j][0] - ax, by = q[j][1] - ay;
        if ((ay > y) != (q[j][1] > y) && x < bx * (y - ay) / by + ax) in = !in;
        float t = SDL_clamp(((x - ax) * bx + (y - ay) * by) / (bx * bx + by * by + 1e-6f), 0, 1);
        near = fminf(near, hypotf(x - ax - t * bx, y - ay - t * by));
      }
      Uint32 *to = &s_px[y * MENU_W + x];
      if (near < 1.1f) *to = mix(*to, line, strength);
      else if (in && fill) *to = mix(*to, fill, strength);
    }
}

#ifdef LOGO // taken from the player's own ROM by icon.c; a cross build has none
extern const int g_logo_w, g_logo_h;
extern const uint32_t g_logo[];
static void logo(int y, int strength) {
  for (int i = 0; i < g_logo_w * g_logo_h; i++) {
    int at = (MENU_W - g_logo_w) / 2 + i % g_logo_w, down = y + i / g_logo_w;
    if (g_logo[i] >> 24 && at >= 0 && at < MENU_W && down < MENU_H) {
      Uint32 *to = &s_px[down * MENU_W + at];
      *to = mix(*to, g_logo[i], strength) & 0xf0ffffff;
    }
  }
}
const Uint32 *menu_logo(int *w, int *h) { *w = g_logo_w; *h = g_logo_h; return g_logo; }
#else
const Uint32 *menu_logo(int *w, int *h) { *w = *h = 0; return NULL; }
#endif

static void bolt(int x, int y) {
  box(x + 1, y, 3, 5, C_STEEL);
  box(x, y + 1, 5, 3, C_STEEL);
  box(x + 1, y + 1, 2, 2, C_STEEL_LIGHT);
  box(x + 1, y + 4, 3, 1, C_STEEL_DARK);
  box(x + 4, y + 1, 1, 3, C_STEEL_DARK);
}

static void wall(void) {
  for (int y = 0; y < MENU_H; y++)
    for (int x = 0; x < MENU_W; x++) {
      int course = y / 8, at = x + course % 2 * 8, brick = at / 16 + course * 37;
      bool gap = y % 8 == 7 || at % 16 == 15;
      Uint32 c = gap ? 0x100a1c : mix(0x2c1838, 0x3c2040, brick * 73 % 256);
      if (!gap && (y % 8 == 0 || at % 16 == 0)) c = mix(c, 0x60406c, 70);
      s_px[y * MENU_W + x] = (mix(c, 0x08041c, y * 150 / MENU_H) & 0xffffff) | 0xf0000000; // darker towards the floor
    }
  for (int y = 100; y < MENU_H; y++) // dots like those of a printed comic, growing towards the floor
    for (int x = 0; x < MENU_W; x++) {
      int i = (x + y) % 8 - 4, j = (x - y + 800) % 8 - 4;
      if ((i * i + j * j) * 130 < (y - 100) * 11) { Uint32 *to = &s_px[y * MENU_W + x]; *to = mix(*to, 0x7828a0, 90) & 0xf0ffffff; }
    }
#ifdef LOGO
  logo(70, 48); // faint: the text over it comes first
#endif
  float burst[28][2]; // behind the title
  for (int i = 0; i < 28; i++) {
    float r = i % 2 ? .74f : 1 + .12f * (i * 5 % 7) / 7, a = i * 6.2832f / 28 + .1f;
    burst[i][0] = cosf(a) * r * 72;
    burst[i][1] = sinf(a) * r * 15;
  }
  shape(burst, 28, 74, 23, -.05f, 1, 0x20b8c0, 0x100818, 256);
  shape(burst, 28, 71, 20, -.05f, .93f, 0xe01880, 0xf8f0ff, 256);
  for (int j = 0; j < 12; j++) box(6, 31 + j, MENU_W - 12, 1, 0xf0180c28); // behind the names of the pages
  for (int i = 0; i < 6; i++) { // the frame
    Uint32 c = i == 0 || i == 5 ? C_STEEL_DARK : i == 1 ? C_STEEL_LIGHT : C_STEEL;
    box(i, i, MENU_W - 2 * i, 1, c);
    box(i, i, 1, MENU_H - 2 * i, c);
    c = i == 0 || i == 5 ? C_STEEL_DARK : mix(C_STEEL, C_STEEL_DARK, 100);
    box(i, MENU_H - 1 - i, MENU_W - 2 * i, 1, c);
    box(MENU_W - 1 - i, i, 1, MENU_H - 2 * i, c);
  }
  for (int i = 0; i < 4; i++) bolt(i % 2 ? MENU_W - 9 : 4, i / 2 ? MENU_H - 9 : 4);
}

// The flag of the finish, waving in the corner and fading towards the title.
static void flag(void) {
  enum { X = 150, Y = 10, W = 90, H = 18, SQUARE = 6 };
  double t = SDL_GetTicks() % 1000000 / 260.0;
  for (int x = 0; x < W; x++) {
    double wave = sin(x / 11.0 - t);
    int dy = (int)lround(wave * 2.4 * x / W), light = (int)(200 + 56 * cos(x / 11.0 - t)), strong = x * 256 / W;
    for (int y = 0; y < H; y++) {
      Uint32 *to = &s_px[(Y + y + dy) * MENU_W + X + x], c = (x / SQUARE + y / SQUARE) % 2 ? 0xf8f0ff : 0x201830;
      *to = mix(*to, mix(0x180c28, c, light), strong);
    }
  }
}

// A wheel of 13 pixels around x, y; turn in radians.
static void wheel(int x, int y, double turn) {
  for (int j = -6; j <= 6; j++)
    for (int i = -6; i <= 6; i++) {
      double r = sqrt(i * i + j * j), a = atan2(j, i) - turn;
      if (r > 6.4) continue;
      Uint32 c = r > 5.4 ? (cos(a * 8) > 0 ? 0xff686078 : C_TYRE) : r > 4.2 ? C_TYRE : r > 3.2 ? C_STEEL_LIGHT
               : r < 1.2 || cos(a * 3) > 0.55 ? C_GOLD : C_TYRE;
      box(x + i, y + j, 1, 1, c);
    }
}

// The chosen row: a red streak with the marks of a tyre, fading out behind the wheel.
static void streak(int y, int h, double turn) {
  static const int teeth[] = {0, 3, 6, 9, 5, 1, 4, 8, 12, 7, 3, 0};
  int reach = SDL_min((int)(SDL_GetTicks() - s_moved) * 3, MENU_W - 20); // it shoots out
  for (int j = 0; j < h; j++)
    for (int x = 10; x < 10 + reach - teeth[j % 12]; x++) {
      int from = x - 10, light = j < 2 ? 40 : 0;
      Uint32 c = mix(mix(C_RED, 0xfff06818, light), 0xff48104c, SDL_min(from * 256 / (MENU_W - 20), 255));
      int tread = (from + (j < h / 2 ? j : h - 1 - j) * 2 + (int)(turn * 6)) % 9;
      if (tread < 3) c = mix(c, C_TYRE, 90);
      s_px[(y + j) * MENU_W + x] = c;
    }
}

static const char *value_of(const Item *it, char *buf, size_t n) {
  const char *field = (const char *)s_host.cfg + it->ofs;
  switch (it->kind) {
    case K_BOOL: return *(const bool *)field ? it->on : it->off;
    case K_INT: snprintf(buf, n, it->format, *(const int *)field); return buf;
    case K_ASPECT: return s_host.cfg->aspect;
    case K_LOOK: return g_look_names[s_host.cfg->smooth];
    case K_SLOT: snprintf(buf, n, "Slot %d%s", *s_host.slot, s_host.slot_info(*s_host.slot)->used ? "" : ", empty"); return buf;
    case K_PLAYER: return s_player ? "Player 2" : "Player 1";
    case K_DEVICE: {
      int device = s_player ? s_host.cfg->player2_device : s_host.cfg->player1_device;
      if (device < DEVICE_PAD) return device == DEVICE_AUTO ? "Automatic" : "Keyboard";
      snprintf(buf, n, "Controller %d", device - DEVICE_PAD + 1);
      return buf;
    }
    case K_BIND: {
      if (s_waiting && it == selected()) return s_device == 2 ? "Press a button" : "Press a key";
      const char *name = binding(s_device, it->button);
      return !*name ? "-" : s_device == 2 ? button_name(name) : name;
    }
    case K_ACTION: return it == s_sure ? "Sure? Press again" : "";
    case K_TEXT: {
      const char *t = s_typing ? s_typed : s_host.cfg->net_address;
      while (text_width(t) > 118) t++; // the end is where one types
      snprintf(buf, n, "%s%s", t, s_typing ? SDL_GetTicks() / 400 % 2 ? "_" : " " : *t ? "" : "-");
      return buf;
    }
    case K_LESSON: snprintf(buf, n, "%d of %d", s_sel[s_tab] + 1, k_tabs[s_tab].count); return buf;
  }
  return "";
}

static void row(const Item *it, int y, int h) {
  enum { LEFT = 28, RIGHT = MENU_W - 16, LEN = 60 };
  bool on = it == selected(), off = locked(it);
  char buf[64];
  const char *value = value_of(it, buf, sizeof buf);
  double turn = SDL_GetTicks() % 100000 / 160.0;
  if (on) {
    streak(y - 2, SDL_min(h, 12), turn);
    wheel(17, y + 3, turn);
  }
  text(LEFT, y, it->id == M_LEAVE && (s_online == ONLINE_WAITING || s_online == ONLINE_CALLING) ? "Stop waiting" : it->label, off ? k_dim : on ? k_gold : k_white);
  int x = RIGHT - 8 - text_width(value);
  text(x, y, value, off ? k_dim : on ? k_white : k_plain);
  if (on && it->kind != K_ACTION && it->kind != K_BIND && it->kind != K_TEXT && !off)
    for (int i = 0; i < 4; i++) { // arrows on both sides
      box(x - 9 + i, y + 3 - i, 1, 1 + 2 * i, C_GOLD);
      box(RIGHT - 1 - i, y + 3 - i, 1, 1 + 2 * i, C_GOLD);
    }
  if (it->kind == K_INT && it->id != M_WINDOW && it->id != M_DELAY) { // a road, and how far the wheel has come
    int at = RIGHT - 8 - 20 - 18 - LEN, full = LEN * (*(const int *)((const char *)s_host.cfg + it->ofs) - it->lo) / (it->hi - it->lo);
    box(at - 1, y, LEN + 2, 7, C_STEEL);
    box(at, y + 1, LEN, 5, C_ROAD);
    for (int i = 3; i < LEN; i += 8) box(at + i, y + 3, 4, 1, 0xfff0e8f0);
    box(at, y + 1, full, 5, on ? C_GOLD : 0xffa85820);
    wheel(at + full, y + 3, full / 6.0);
  }
}

// What to press comes from the settings, for whatever the player holds.
static void lessons(const Lesson *l) {
  const int device = s_by_pad ? 2 : 0;
  for (int y = 66; l->what; l++) {
    text(18, y, l->what, k_gold);
    int x = MENU_W - 15;
    for (int i = l->buttons - 1; i >= 0; i--) {
      const char *name = binding(device, l->b[i]);
      if (device == 2) name = button_name(name);
      if (!*name) name = "-";
      x -= text_width(name) + 6;
      cap(x, y, name);
      if (i) {
        char join[2] = {l->join, 0};
        x -= text_width(join) + 4;
        text(x + 1, y, join, k_plain);
        x -= 3;
      }
    }
    y += 11;
    for (const char *how = l->how; how;) {
      char line[64];
      const char *end = strchr(how, '\n');
      snprintf(line, sizeof line, "%.*s", end ? (int)(end - how) : 63, how);
      text(18, y, line, k_plain);
      y += 9;
      how = end ? end + 1 : NULL;
    }
    y += 3;
  }
}

// Text from y down, broken between words where the frame ends.
static void paragraph(int y, const char *s, Ink ink) {
  char line[128] = "";
  size_t n = 0;
  while (*s) {
    size_t word = strcspn(s, " \n");
    char with[256];
    snprintf(with, sizeof with, "%s%s%.*s", line, n ? " " : "", (int)SDL_min(word, 100), s);
    if (n && text_width(with) > MENU_W - 2 * 18) {
      text(18, y, line, ink);
      y += 10;
      n = 0;
      line[0] = 0;
      continue;
    }
    snprintf(line, sizeof line, "%s", with);
    n = strlen(line);
    s += word;
    if (*s == '\n' || !*s) { text(18, y, line, ink); y += 10; n = 0; line[0] = 0; }
    if (*s) s++;
  }
}

// The names of the pages. Only some fit with enough room between them; arrows show where there are more.
static void tabs(void) {
  enum { LEFT = 20, ROOM = MENU_W - 2 * LEFT, GAP = 12 };
  int first = 0, last, used, need = SDL_min(s_tab + 1, TABS - 1); // the next page is in sight too
  for (;; first++) {
    used = text_width(k_tabs[first].name);
    for (last = first; last + 1 < TABS && used + GAP + text_width(k_tabs[last + 1].name) <= ROOM; last++) used += GAP + text_width(k_tabs[last + 1].name);
    if (last >= need) break;
  }
  int x = LEFT, count = last - first;
  for (int t = first; t <= last; t++) {
    int w = text_width(k_tabs[t].name);
    bool on = t == s_tab;
    if (on) for (int j = 0; j < 12; j++) box(x - 5 + (11 - j) / 3, 31 + j, w + 7, 1, mix(0xfff06818, 0xffa01828, j * 23));
    text(x, 33, k_tabs[t].name, on ? k_white : k_plain);
    x += w + GAP + (count ? (ROOM - used) / count : 0);
  }
  // They nudge twice towards the pages out of sight, then rest.
  static const signed char k_nudge[] = {0, 1, 2, 3, 4, 3, 2, 1, 0, 1, 2, 3, 4, 3, 2, 1};
  Uint32 step = SDL_GetTicks() / 45 % 34;
  int out = step < SDL_arraysize(k_nudge) ? k_nudge[step] : 0;
  for (int i = 0; i < 4; i++) {
    if (first > 0) box(11 - out + i, 36 - i, 1, 1 + 2 * i, C_GOLD);
    if (last < TABS - 1) box(MENU_W - 12 + out - i, 36 - i, 1, 1 + 2 * i, C_GOLD);
  }
}

// What is in the slot, so that nobody saves over the wrong one: the picture of that moment.
static void slot_picture(int y) {
  const MenuSlot *s = s_host.slot_info(*s_host.slot);
  int w = s->px ? s->w : SHOT_H * 4 / 3, x = (MENU_W - w) / 2;
  box(x - 2, y - 2, w + 4, SHOT_H + 4, C_STEEL);
  box(x - 1, y - 1, w + 2, SHOT_H + 2, C_STEEL_DARK);
  box(x, y, w, SHOT_H, C_TYRE);
  if (s->px) for (int j = 0; j < SHOT_H; j++) memcpy(s_px + (y + j) * MENU_W + x, s->px + j * w, w * sizeof *s_px);
  else text_middle(y + SHOT_H / 2 - 4, s->used ? "No picture" : "Empty", k_dim);
}

void menu_draw(Uint32 *argb) {
  s_px = argb;
  if (s_waiting && SDL_TICKS_PASSED(SDL_GetTicks(), s_wait_until)) s_waiting = false;
  find_device();
  static Uint32 back[MENU_W * MENU_H]; // never changes
  if (!back[0]) { s_px = back; wall(); s_px = argb; }
  memcpy(argb, back, sizeof back);
  flag();
  int slam = (int)(SDL_GetTicks() - s_opened); // the title flies in and shakes
  title(16 + (slam < 120 ? (120 - slam) * 2 : slam < 300 ? slam / 30 % 2 * 2 - 1 : 0), 12, "OPTIONS");
  kerb(43);

  tabs();

  int n = visible_rows(s_tab), area = n > 12 ? 144 : 136; // a help of two lines needs the rest
  int h = k_tabs[s_tab].items == k_online ? 10 : SDL_clamp(area / n, 9, 14), room = SDL_min(n, area / h), *top = &s_top[s_tab];
  *top = SDL_clamp(SDL_clamp(*top, s_sel[s_tab] + 2 - room, s_sel[s_tab] - 1), 0, n - room); // a row beyond the chosen one stays in sight
  const bool play = k_tabs[s_tab].items == k_play, slot = selected()->kind == K_SLOT;
  if (play) { row(selected(), 51, 12); lessons(k_lessons[s_sel[s_tab]]); }
  else if (slot) { // the rows up to those of the slot, and its picture in place of the rest
    int last = 0;
    for (int i = 0; i < n; i++) if (k_tabs[s_tab].items[i].kind == K_SLOT) last = i;
    for (int i = 0; i <= last; i++) row(&k_tabs[s_tab].items[i], 51 + i * h, h);
    slot_picture(51 + (last + 1) * h + 6);
  } else {
    for (int i = 0; i < room; i++) row(&k_tabs[s_tab].items[*top + i], 51 + i * h, h);
    for (int i = 0; i < 4; i++) { // more rows that way
      if (*top > 0) box(MENU_W - 10 - i, 50 + i, 1 + 2 * i, 1, C_GOLD);
      if (*top + room < n) box(MENU_W - 10 - i, 51 + room * h - 3 - i, 1 + 2 * i, 1, C_GOLD);
    }
  }

  if (k_tabs[s_tab].items == k_online) paragraph(51 + n * h + 6, s_status, k_plain);

  char help[128] = "";
  const Item *it = selected();
  if (s_message[0]) snprintf(help, sizeof help, "%s", s_message);
  else if (s_waiting) snprintf(help, sizeof help, "Esc%s: leave it as it is.", s_device == 2 ? " or wait" : "");
  else if (s_typing) snprintf(help, sizeof help, "%s", s_by_pad ? "Up, down: change   Right: add   Left: delete" : "Type it, or paste it with Ctrl+V.");
  else if (it->kind == K_LOOK) snprintf(help, sizeof help, "%s", k_look_help[s_host.cfg->smooth]);
  else if (it->kind == K_DEVICE) s_host.plays_with(s_player, help, sizeof help);
  else if (slot) {
    const MenuSlot *s = s_host.slot_info(*s_host.slot);
    if (s->used) snprintf(help, sizeof help, "Saved on %s\n%s", s->when, it->id == M_SAVE ? "Saving here replaces it." : "Left and right choose the slot.");
    else snprintf(help, sizeof help, "This slot is empty.\nLeft and right choose the slot.");
  }
  else if (it->help) snprintf(help, sizeof help, "%s", it->help);
  char *second = strchr(help, '\n');
  if (second) *second++ = 0;
  if (n > 12) text_middle(198, help, k_plain); // no room for more
  else {
    text_middle(second ? 188 : 193, help, k_plain);
    if (second) text_middle(198, second, k_plain);
  }

  int x = 14;
  if (s_by_pad) {
    x = cap(x, 209, button_name("leftshoulder"));
    x = cap(x, 209, button_name("rightshoulder"));
    x = text(x, 209, "Page", k_plain) + 8;
    x = cap(x, 209, button_name("a"));
    x = text(x, 209, play ? "Next" : "Change", k_plain) + 8;
    x = cap(x, 209, button_name("b"));
  } else if (s_typing) {
    x = cap(x, 209, "Enter");
    x = text(x, 209, "Done", k_plain) + 8;
    x = cap(x, 209, "Esc");
  } else {
    x = cap(x, 209, "Tab");
    x = text(x, 209, "Page", k_plain) + 8;
    x = cap(x, 209, "Enter");
    x = text(x, 209, play ? "Next" : "Change", k_plain) + 8;
    x = cap(x, 209, "Esc");
  }
  text(x, 209, "Back", k_plain);
}

void menu_draw_note(Uint32 *argb, const char *s) {
  s_px = argb;
  memset(argb, 0, MENU_W * MENU_H * sizeof *argb);
  int w = text_width(s), x = (MENU_W - w) / 2, y = MENU_H - 20;
  box(x - 8, y - 7, w + 16, 21, C_STEEL);
  box(x - 7, y - 6, w + 14, 19, 0xff1c1030);
  text(x, y, s, k_white);
}

void menu_draw_hint(Uint32 *argb) {
  static const char *const parts[] = {"F1", "or hold", "L3", "+", "R3", "for options"};
  s_px = argb;
  memset(argb, 0, MENU_W * MENU_H * sizeof *argb);
  int w = 0;
  for (int i = 0; i < 6; i++) w += text_width(parts[i]) + (i == 0 || i == 2 || i == 4 ? 9 : 4);
  int x = (MENU_W - w) / 2, y = MENU_H - 20;
  box(x - 24, y - 7, w + 32, 21, C_STEEL);
  box(x - 23, y - 6, w + 30, 19, 0xff1c1030);
  wheel(x - 12, y + 3, SDL_GetTicks() % 100000 / 160.0);
  for (int i = 0; i < 6; i++) x = i == 0 || i == 2 || i == 4 ? cap(x, y, parts[i]) : text(x, y, parts[i], k_white) + 3;
}
