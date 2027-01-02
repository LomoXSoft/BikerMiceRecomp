// SDL2 frontend: window, sound, input, save states, rewind.
#define SDL_MAIN_HANDLED // plain main() everywhere, no SDL2main
#include <SDL.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../core/party.h"
#include "../core/widescreen.h"
#include "config.h"
#include "looks.h"
#include "menu.h"
#include "music.h"
#include "net.h"
#include "rom.h"
#include "rumble.h"
#include "upnp.h"
#include <sys/stat.h>
#include <time.h>
#ifdef _WIN32
#include <direct.h>
#define mkdir(path, mode) _mkdir(path)
#endif

enum { OUT_RATE = 48000, REWIND_STEP = 6, MAX_FRAME_AUDIO = 2048 };

static Config s_cfg;
static SDL_Window *s_win;
static SDL_Renderer *s_ren;
static SDL_Texture *s_tex, *s_menu_tex;
static SDL_Texture *s_big_tex[2], *s_glass_tex[2], *s_glow_tex; // made when a look needs them; two, for views of two sizes
static SDL_AudioDeviceID s_audio;
static SDL_GameController *s_pads[MAX_PADS]; // as they were plugged in
static SDL_GameController *s_pad[PARTY_MAX]; // the one of each player, if any
static int s_layout[PARTY_MAX];              // the keys of each player: a layout of the keyboard, or -1
static PartyLayout s_layout_now;              // a party has more pictures than one: a view for each player, or a screen for each two
static int s_views;                          // so many; else 0
static char s_dir[1024], s_ini[1100];
static const RomInfo *s_info;
static u8 *s_rom;
static int s_slot;
#define TITLE "Biker Mice from Mars Recomp v" VERSION
static char s_title[128];
static Uint32 s_title_until, s_hint_until;
static bool s_quit;
static bool s_net;          // there is a session, or we wait for one
static NetState s_net_state; // as of the last pass of the main loop
static char s_note[96];     // over the game
static Uint32 s_note_until;

static void notify(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(s_title, sizeof s_title, fmt, ap);
  va_end(ap);
  SDL_SetWindowTitle(s_win, s_title);
  menu_message(s_title);
  s_title_until = SDL_GetTicks() + 2000;
}

// ---- picture ------------------------------------------------------------------------
static double pixel_aspect(void) { return s_cfg.square_pixels ? 1.0 : 8.0 / 7.0; }

static void apply_aspect(void) {
  int w = 4, h = 3;
  sscanf(s_cfg.aspect, "%d:%d", &w, &h);
  int extra = 0;
  if (h > 0 && w * 3 > h * 4) extra = (int)lround((224.0 * w / h / pixel_aspect() - SCREEN_W) / 2);
  if (s_views && s_ren) { // each view of a party as wide as its place in the window, where the format allows it
    int ow, oh;
    SDL_GetRendererOutputSize(s_ren, &ow, &oh);
    double place = s_layout_now == PARTY_PAIRS ? (double)ow / s_views / oh : s_views == 3 ? ow / 1.5 / oh : (double)(ow / (s_views > 4 ? 3 : 2)) / (oh / 2.0); // see view_place
    int fits = (int)floor((224.0 * place / pixel_aspect() - SCREEN_W) / 2);
    extra = SDL_clamp(fits, 0, extra);
  }
  wide_configure(s_rom, extra);
}

// Over the picture, in whole steps of its own size so that every letter is even.
static void present_menu(int ow, int oh) {
  static Uint32 px[MENU_W * MENU_H];
  if (menu_is_open()) { s_hint_until = 0; menu_draw(px); }
  else if (s_net && s_net_state != NET_RUNNING) menu_draw_note(px, net_player() ? "Calling the host... (F1: options)" : "Waiting for player 2... (F1: options)");
  else if (s_note_until && !SDL_TICKS_PASSED(SDL_GetTicks(), s_note_until)) menu_draw_note(px, s_note);
  else if (s_hint_until && !SDL_TICKS_PASSED(SDL_GetTicks(), s_hint_until)) menu_draw_hint(px);
  else return;
  SDL_UpdateTexture(s_menu_tex, NULL, px, MENU_W * sizeof *px);
  double scale = SDL_min((double)ow / MENU_W, (double)oh / MENU_H);
  if (scale > 1) scale = floor(scale);
  SDL_Rect dst = {0, 0, (int)(MENU_W * scale), (int)(MENU_H * scale)};
  dst.x = (ow - dst.w) / 2;
  dst.y = (oh - dst.h) / 2;
  SDL_RenderCopy(s_ren, s_menu_tex, NULL, &dst);
}

// A texture of at least this size, kept until another size is needed.
static bool need_texture(SDL_Texture **t, int w, int h, int access) {
  int tw = 0, th = 0;
  if (*t) SDL_QueryTexture(*t, NULL, NULL, &tw, &th);
  if (tw == w && th == h) return false;
  if (*t) SDL_DestroyTexture(*t);
  *t = SDL_CreateTexture(s_ren, SDL_PIXELFORMAT_RGB888, access, w, h);
  return true;
}

// Like SDL_RenderCopy, but bent like the glass of a tube.
static void copy_curved(SDL_Texture *t, const SDL_Rect *src, const SDL_Rect *dst, Uint8 light) {
  enum { NX = 20, NY = 12 }; // less than a tenth of a pixel off
  static SDL_Vertex v[(NX + 1) * (NY + 1)];
  static int order[NX * NY * 6];
  int tw, th;
  SDL_QueryTexture(t, NULL, NULL, &tw, &th);
  for (int j = 0, n = 0; j <= NY; j++)
    for (int i = 0; i <= NX; i++, n++) {
      float x = 2.0f * i / NX - 1, y = 2.0f * j / NY - 1;
      v[n].tex_coord = (SDL_FPoint){(x + 1) / 2 * src->w / tw, (y + 1) / 2 * src->h / th};
      look_curve(&x, &y);
      v[n].position = (SDL_FPoint){dst->x + (x + 1) / 2 * dst->w, dst->y + (y + 1) / 2 * dst->h};
      v[n].color = (SDL_Color){light, light, light, 255};
      if (i < NX && j < NY) {
        int *o = &order[(j * NX + i) * 6], corners[6] = {n, n + 1, n + NX + 1, n + 1, n + NX + 2, n + NX + 1};
        memcpy(o, corners, sizeof corners);
      }
    }
  SDL_RenderGeometry(s_ren, t, v, SDL_arraysize(v), order, SDL_arraysize(order));
}

// A picture of the game, which is in px0 and in the texture t, in the chosen look. small: a view beside a larger one.
static void draw_picture(SDL_Texture *t, const u32 *px0, bool small, const SDL_Rect *src, const SDL_Rect *dst) {
  SDL_Texture **big_tex = &s_big_tex[small], **glass_tex = &s_glass_tex[small];
  int look = s_cfg.smooth, pitch;
  if (look >= LOOK_TV && dst->h < 2 * src->h) look = LOOK_SMOOTH; // no room for lines
  SDL_SetTextureScaleMode(t, look == LOOK_SHARP ? SDL_ScaleModeNearest : SDL_ScaleModeLinear);
  void *px;
  if (look == LOOK_ROUND) {
    need_texture(big_tex, MAX_W * ROUND_SCALE, MAX_H * ROUND_SCALE, SDL_TEXTUREACCESS_STREAMING);
    const int scale = 2 * dst->h > 5 * src->h ? ROUND_SCALE : 2; // more than a small view can show takes too long for six
    SDL_Rect big = {0, 0, src->w * scale, src->h * scale};
    if (*big_tex && !SDL_LockTexture(*big_tex, &big, &px, &pitch)) {
      look_round(scale, px, pitch / 4, px0, MAX_W, src->w, src->h);
      SDL_UnlockTexture(*big_tex);
      SDL_SetTextureScaleMode(*big_tex, SDL_ScaleModeLinear);
      SDL_RenderCopy(s_ren, *big_tex, &big, dst);
      return;
    }
  }
  if (look >= LOOK_TV) {
    static bool bent[2];
    const bool curved = look == LOOK_CURVED;
    need_texture(big_tex, MAX_W, dst->h, SDL_TEXTUREACCESS_STREAMING);
    bool new_glass = need_texture(glass_tex, dst->w, dst->h, SDL_TEXTUREACCESS_STREAMING) || bent[small] != curved;
    if (new_glass && *glass_tex && !SDL_LockTexture(*glass_tex, NULL, &px, &pitch)) {
      bent[small] = curved;
      look_tv_glass(curved, px, pitch / 4, dst->w, dst->h);
      SDL_UnlockTexture(*glass_tex);
      SDL_SetTextureBlendMode(*glass_tex, SDL_BLENDMODE_MOD);
    }
    SDL_Rect part = {0, 0, src->w, dst->h};
    if (*big_tex && *glass_tex && !SDL_LockTexture(*big_tex, &part, &px, &pitch)) {
      look_tv(curved, px, pitch / 4, dst->h, px0, MAX_W, src->w, src->h);
      SDL_UnlockTexture(*big_tex);
      SDL_SetTextureScaleMode(*big_tex, SDL_ScaleModeLinear);
      SDL_SetTextureBlendMode(t, SDL_BLENDMODE_ADD); // the glow, between the lines too
      if (curved) {
        copy_curved(*big_tex, &part, dst, 255);
        copy_curved(t, src, dst, 24);
        need_texture(&s_glow_tex, MAX_W / GLOW_SCALE, MAX_H / GLOW_SCALE + 1, SDL_TEXTUREACCESS_STREAMING);
        SDL_Rect glow = {0, 0, src->w / GLOW_SCALE, src->h / GLOW_SCALE};
        if (s_glow_tex && !SDL_LockTexture(s_glow_tex, &glow, &px, &pitch)) {
          look_glow(px, pitch / 4, px0, MAX_W, src->w, src->h);
          SDL_UnlockTexture(s_glow_tex);
          SDL_SetTextureScaleMode(s_glow_tex, SDL_ScaleModeLinear);
          SDL_SetTextureBlendMode(s_glow_tex, SDL_BLENDMODE_ADD);
          copy_curved(s_glow_tex, &glow, dst, 125);
        }
      } else {
        SDL_RenderCopy(s_ren, *big_tex, &part, dst);
        SDL_SetTextureColorMod(t, 36, 36, 36);
        SDL_RenderCopy(s_ren, t, src, dst);
        SDL_SetTextureColorMod(t, 255, 255, 255);
      }
      SDL_SetTextureBlendMode(t, SDL_BLENDMODE_NONE);
      SDL_RenderCopy(s_ren, *glass_tex, NULL, dst);
      return;
    }
  }
  SDL_RenderCopy(s_ren, t, src, dst);
}

static const char *s_shot; // tests: a file for the picture of the window, and after how many of them
static int s_shot_in;

// Small letters on black, for what the game has no words for: who a view belongs to, and who is ready.
static void draw_word(int x, int y, int dot, const char *word) {
  static const char k_letters[] = "P123456READY";
  static const u16 k_glyph[] = {075744, 026227, 071747, 071717, 055711, 074717, 074757, 075765, 074647, 025755, 065556, 055222}; // five rows of three
  int n = (int)strlen(word);
  SDL_SetRenderDrawColor(s_ren, 0, 0, 0, 255);
  SDL_RenderFillRect(s_ren, &(SDL_Rect){x - dot, y - dot, (n * 4 + 1) * dot, 7 * dot});
  SDL_SetRenderDrawColor(s_ren, 255, 214, 64, 255);
  for (int c = 0; c < n; c++)
    for (int b = 0; b < 15; b++)
      if (k_glyph[strchr(k_letters, word[c]) - k_letters] >> (14 - b) & 1) SDL_RenderFillRect(s_ren, &(SDL_Rect){x + (c * 4 + b % 3) * dot, y + b / 3 * dot, dot, dot});
}
static void draw_tag(int x, int y, int dot, int player) { draw_word(x, y, dot, (char[]){'P', (char)('1' + player), 0}); }

// Where the view of a player goes. Three: the first one large, the other two half its size
// beside it. More: two rows, the first one full, the second in the middle below it. The
// screens for two players each: side by side.
static SDL_Rect view_place(int k, int w, int h, int ow, int oh) {
  if (s_layout_now == PARTY_PAIRS) {
    double dw = w * pixel_aspect(), scale = SDL_min(ow / s_views / dw, (double)oh / h);
    if (s_cfg.integer_scale && scale > 1) scale = floor(scale);
    int tw = (int)lround(dw * scale), th = (int)lround(h * scale);
    return (SDL_Rect){(ow - s_views * tw) / 2 + k * tw, (oh - th) / 2, tw, th};
  }
  int cols = s_views == 3 ? 3 : s_views > 4 ? 3 : 2; // of the small size
  double dw = w * pixel_aspect(), scale = SDL_min(ow / cols / dw, oh / 2.0 / h);
  if (s_cfg.integer_scale && scale > 1) scale = floor(scale);
  int tw = (int)lround(dw * scale), th = (int)lround(h * scale), y = (oh - 2 * th) / 2;
  if (s_views == 3) return k ? (SDL_Rect){(ow - 3 * tw) / 2 + 2 * tw, y + (k - 1) * th, tw, th} : (SDL_Rect){(ow - 3 * tw) / 2, y, 2 * tw, 2 * th};
  int row = k / cols, in_row = row ? s_views - cols : cols;
  return (SDL_Rect){(ow - in_row * tw) / 2 + k % cols * tw, y + row * th, tw, th};
}

static SDL_Texture *s_view_tex[PARTY_MAX]; // [0] is not used: the first view is the picture itself
static u32 s_view_px[PARTY_MAX][MAX_H][MAX_W];
static void present_views(int w, int h, int ow, int oh) {
  for (int k = 0; k < s_views; k++) {
    SDL_Rect src = {0, 0, w, h}, dst = view_place(k, w, h, ow, oh);
    int dot = SDL_max(1, dst.h / 90);
    dst = (SDL_Rect){dst.x + 1, dst.y + 1, dst.w - 2, dst.h - 2}; // a line between them
    draw_picture(k ? s_view_tex[k] : s_tex, k ? s_view_px[k][0] : g_fb[0], s_views == 3 && k, &src, &dst);
    if (s_layout_now == PARTY_VIEWS) draw_tag(dst.x + dst.w - 10 * dot, dst.y + dst.h - 8 * dot, dot, k);
    else if (party_waits(k)) draw_word(dst.x + dst.w / 2 - 19 * dot, dst.y + dst.h / 2 - 5 * dot, 2 * dot, "READY");
  }
}

static void present(void) {
  int w = SCREEN_W + 2 * g_opt.extra, h = ppu_height(), ow, oh;
  SDL_UpdateTexture(s_tex, NULL, g_fb, MAX_W * sizeof(u32));
  SDL_GetRendererOutputSize(s_ren, &ow, &oh);
  double dw = w * pixel_aspect(), scale = SDL_min(ow / dw, (double)oh / h);
  if (s_cfg.integer_scale && scale > 1) scale = floor(scale);
  SDL_Rect src = {0, 0, w, h}, dst = {0, 0, (int)lround(dw * scale), (int)lround(h * scale)};
  dst.x = (ow - dst.w) / 2;
  dst.y = (oh - dst.h) / 2;
  SDL_SetRenderDrawColor(s_ren, 0, 0, 0, 255);
  SDL_RenderClear(s_ren);
  if (s_views) present_views(w, h, ow, oh);
  else draw_picture(s_tex, g_fb[0], false, &src, &dst);
  present_menu(ow, oh);
  if (s_shot && s_shot_in && !--s_shot_in) { // a test wants to see what the window shows
    SDL_Surface *shot = SDL_CreateRGBSurfaceWithFormat(0, ow, oh, 32, SDL_PIXELFORMAT_ARGB8888);
    if (shot && !SDL_RenderReadPixels(s_ren, NULL, SDL_PIXELFORMAT_ARGB8888, shot->pixels, shot->pitch)) SDL_SaveBMP(shot, s_shot);
    SDL_FreeSurface(shot);
  }
  SDL_RenderPresent(s_ren);
}

static void fit_window(void) {
  int w = SCREEN_W + 2 * g_opt.extra;
  SDL_SetWindowSize(s_win, (int)lround(w * pixel_aspect() * s_cfg.window_scale), 224 * s_cfg.window_scale);
}

// ---- sound ---------------------------------------------------------------------------
static s16 *s_riff; // the last sound of the menu, up to the end of the queue
static int s_riff_len;

// Resamples 32 kHz to the device rate. The ratio follows the queue length by up to
// half a percent, which hides the difference between the display and console clocks.
static void push_audio(bool mute) {
  static s16 in[MAX_FRAME_AUDIO + 4][2];
  static double pos;
  static s16 out[MAX_FRAME_AUDIO * 2][2];
  int n = 3 + audio_read(in[3], MAX_FRAME_AUDIO); // three frames of history for the interpolator
  if (!s_audio) return;
  const int target = OUT_RATE * 4 / 1000 * (s_views ? 80 : 50); // ms; several views take longer to make, and not always the same
  int queued = (int)SDL_GetQueuedAudioSize(s_audio);
  double adjust = (double)(queued - target) / target * 0.005;
  double step = (double)AUDIO_RATE / OUT_RATE * (1 + SDL_clamp(adjust, -0.005, 0.005));
  int m = 0;
  for (; pos + 3 < n && m < MAX_FRAME_AUDIO * 2; pos += step, m++) {
    int i = (int)pos;
    double t = pos - i;
    for (int c = 0; c < 2; c++) { // Catmull-Rom
      double a = in[i][c], b = in[i + 1][c], d = in[i + 2][c], e = in[i + 3][c];
      double v = b + 0.5 * t * (d - a + t * (2 * a - 5 * b + 4 * d - e + t * (3 * (b - d) + e - a)));
      out[m][c] = (s16)SDL_clamp(v * s_cfg.volume / 100, -32768, 32767);
    }
  }
  pos -= n - 3;
  if (pos < 0) pos = 0;
  memmove(in[0], in[n - 3], 3 * sizeof *in);
  if (!mute) music_mix(out[0], m, OUT_RATE, s_cfg.volume * s_cfg.music_volume / 100);
  s_riff_len = 0; // the queue is the game's now
  if (!mute && queued < target * 4) SDL_QueueAudio(s_audio, out, m * sizeof *out);
}

// ---- input ----------------------------------------------------------------------------
static SDL_Scancode s_key[2][BTN_COUNT];
enum { PAD_LT = SDL_CONTROLLER_BUTTON_MAX, PAD_RT, PAD_COUNT }; // the triggers count as buttons
static int s_btn[BIND_COUNT];
static SDL_Keycode s_do_key[BIND_COUNT]; // of what the program does itself
static u16 s_ignore[PARTY_MAX]; // held since the menu closed: not meant for the game
static bool s_in_hand[PARTY_MAX]; // the player last used the controller, not the keyboard

static const char *pad_name(int b) {
  return b < PAD_LT ? SDL_GameControllerGetStringForButton((SDL_GameControllerButton)b)
                    : SDL_GameControllerGetStringForAxis(b == PAD_LT ? SDL_CONTROLLER_AXIS_TRIGGERLEFT : SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
}
static bool pad_down(SDL_GameController *pad, int b) {
  if (!pad || b < 0) return false;
  if (b < PAD_LT) return SDL_GameControllerGetButton(pad, (SDL_GameControllerButton)b);
  return SDL_GameControllerGetAxis(pad, b == PAD_LT ? SDL_CONTROLLER_AXIS_TRIGGERLEFT : SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 12000;
}

static void bind_inputs(void) {
  for (int b = 0; b < BTN_COUNT; b++) {
    for (int p = 0; p < 2; p++) {
      SDL_Keycode k = s_cfg.key[p][b][0] ? SDL_GetKeyFromName(s_cfg.key[p][b]) : SDLK_UNKNOWN;
      if (s_cfg.key[p][b][0] && k == SDLK_UNKNOWN) SDL_Log("unknown key name: %s", s_cfg.key[p][b]);
      s_key[p][b] = SDL_GetScancodeFromKey(k);
    }
  }
  for (int b = 0; b < BIND_COUNT; b++) {
    s_btn[b] = -1;
    for (int i = 0; i < PAD_COUNT; i++) if (!strcmp(s_cfg.pad[b], pad_name(i))) s_btn[b] = i;
    s_do_key[b] = b >= BTN_COUNT && s_cfg.key[0][b][0] ? SDL_GetKeyFromName(s_cfg.key[0][b]) : SDLK_UNKNOWN;
  }
}

// Who plays with what. A player who asks for a controller by its number has it alone. "Automatic"
// is one that nobody asked for, and the keyboard as well. Player 2 has the second layout of the
// keyboard while player 1 is on it too; the menu shows the same. The further players of a party
// each get a controller that is left, in the order they were plugged in.
static void deal_devices(void) {
  const int want[2] = {s_cfg.player1_device, s_cfg.player2_device};
  bool taken[MAX_PADS] = {false};
  memset(s_pad, 0, sizeof s_pad);
  for (int p = 0; p < 2; p++) {
    int k = want[p] - DEVICE_PAD;
    if (k >= 0 && k < MAX_PADS && s_pads[k] && !taken[k]) { s_pad[p] = s_pads[k]; taken[k] = true; }
  }
  for (int p = 0; p < 2; p++)
    for (int k = 0; want[p] == DEVICE_AUTO && !s_pad[p] && k < MAX_PADS; k++)
      if (s_pads[k] && !taken[k]) { s_pad[p] = s_pads[k]; taken[k] = true; }
  s_layout[0] = want[0] < DEVICE_PAD ? 0 : -1;
  s_layout[1] = want[1] >= DEVICE_PAD ? -1 : s_layout[0] == 0 ? 1 : 0;
  for (int p = 2; p < PARTY_MAX; p++) {
    s_layout[p] = -1;
    for (int k = 0; !s_pad[p] && k < MAX_PADS; k++)
      if (s_pads[k] && !taken[k]) { s_pad[p] = s_pads[k]; taken[k] = true; }
  }
}
static const char *controller_name(int n) { return s_pads[n] ? SDL_GameControllerName(s_pads[n]) : NULL; }
static void plays_with(int p, char *text, size_t size) {
  int device = p ? s_cfg.player2_device : s_cfg.player1_device, l = s_layout[p];
  const char *name = s_pad[p] ? SDL_GameControllerName(s_pad[p]) : NULL;
  if (name && l >= 0) snprintf(text, size, "Now: %.20s + %s", name, l ? "second layout" : "keyboard");
  else if (name) snprintf(text, size, "Now: %.36s", name);
  else if (l >= 0 && device == DEVICE_AUTO) snprintf(text, size, "Now: %s. No controller is free.", l ? "second layout" : "keyboard");
  else if (l >= 0) snprintf(text, size, "Now: %s", l ? "second layout of the keyboard" : "keyboard");
  else snprintf(text, size, "That controller is not connected.");
}

static void pad_added(int index) {
  if (!SDL_IsGameController(index)) return;
  SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(index);
  for (int k = 0; k < MAX_PADS; k++)
    if (s_pads[k] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(s_pads[k])) == id) return;
  for (int k = 0; k < MAX_PADS; k++)
    if (!s_pads[k] && (s_pads[k] = SDL_GameControllerOpen(index))) {
      deal_devices();
      int p = PARTY_MAX;
      while (p && s_pad[p - 1] != s_pads[k]) p--;
      if (p > 2 && g_party < p) p = 0; // dealt, but nobody plays there
      if (p) notify("Player %d: %s", p, SDL_GameControllerName(s_pads[k]));
      else notify("Controller %d: %s", k + 1, SDL_GameControllerName(s_pads[k]));
      return;
    }
}
static void pad_removed(SDL_JoystickID id) {
  for (int k = 0; k < MAX_PADS; k++)
    if (s_pads[k] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(s_pads[k])) == id) {
      SDL_GameControllerClose(s_pads[k]);
      s_pads[k] = NULL;
    }
  deal_devices();
}

static u16 read_player(int p) {
  if (menu_is_open()) return 0; // online the game goes on behind it
  const Uint8 *keys = SDL_GetKeyboardState(NULL);
  u16 v = 0;
  int l = s_layout[p];
  for (int b = 0; b < BTN_COUNT; b++) {
    bool down = l >= 0 && s_key[l][b] != SDL_SCANCODE_UNKNOWN && keys[s_key[l][b]], held = pad_down(s_pad[p], s_btn[b]);
    if (down || held) { v |= 0x8000 >> b; s_in_hand[p] = held; }
  }
  if (s_pad[p]) {
    const int dead = 12000;
    int x = SDL_GameControllerGetAxis(s_pad[p], SDL_CONTROLLER_AXIS_LEFTX), y = SDL_GameControllerGetAxis(s_pad[p], SDL_CONTROLLER_AXIS_LEFTY);
    if (x < -dead) v |= 0x8000 >> BTN_LEFT;
    if (x > dead) v |= 0x8000 >> BTN_RIGHT;
    if (y < -dead) v |= 0x8000 >> BTN_UP;
    if (y > dead) v |= 0x8000 >> BTN_DOWN;
    if (abs(x) > dead || abs(y) > dead) s_in_hand[p] = true;
  }
  // a real pad cannot press opposite directions; the game does not expect it
  if ((v & 0x0300) == 0x0300) v &= ~0x0300;
  if ((v & 0x0c00) == 0x0c00) v &= ~0x0c00;
  s_ignore[p] &= v;
  return v & ~s_ignore[p];
}

static bool s_rumbling;
// Once per frame that is shown. A controller that lies on the table stays quiet.
static void rumble_pads(void) {
  Rumble r[2];
  rumble_frame(g.wram, r);
  for (int p = 0; p < 2; p++) {
    int rider = s_net ? net_player() : p; // online there is one player here
    if (s_net && p) break;
    if (s_cfg.rumble && r[rider].ms && s_pad[p] && s_in_hand[p] && !menu_is_open())
      SDL_GameControllerRumble(s_pad[p], r[rider].low, r[rider].high, r[rider].ms);
  }
  s_rumbling = true;
}
static void rumble_stop(void) {
  rumble_forget();
  if (!s_rumbling) return;
  s_rumbling = false;
  for (int k = 0; k < MAX_PADS; k++) if (s_pads[k]) SDL_GameControllerRumble(s_pads[k], 0, 0, 0);
}

// ---- states and rewind -------------------------------------------------------------------
static void state_path(char *out, size_t n, const char *slot) { snprintf(out, n, "%s%s-%s.state", s_dir, s_info->id, slot); }

static bool save_state(const char *slot) {
  char path[1200], tmp[1210];
  state_path(path, sizeof path, slot);
  snprintf(tmp, sizeof tmp, "%s.tmp", path);
  size_t n = snes_state_size();
  void *buf = malloc(n);
  if (!buf) return false;
  party_save(buf);
  FILE *f = fopen(tmp, "wb");
  bool ok = f && fwrite(buf, 1, n, f) == n;
  if (f) ok &= fclose(f) == 0;
  free(buf);
  if (!ok) return false;
#ifdef _WIN32
  remove(path);
#endif
  return rename(tmp, path) == 0;
}
static bool load_state(const char *slot) {
  char path[1200];
  state_path(path, sizeof path, slot);
  size_t size = 0;
  void *buf = SDL_LoadFile(path, &size);
  bool ok = buf && snes_state_load(buf, size);
  party_forget();
  rumble_forget();
  SDL_free(buf);
  return ok;
}

// A slot has a small picture of its moment next to the state, for the menu.
static void shot_path(char *out, size_t n, int slot) { snprintf(out, n, "%s%s-%d.bmp", s_dir, s_info->id, slot); }
static int s_slot_known = -1; // the one whose picture is in memory

static void save_shot(int slot) {
  static Uint32 px[SHOT_W * SHOT_H];
  char path[1200];
  shot_path(path, sizeof path, slot);
  remove(path);
  s_slot_known = -1;
  int sw = SCREEN_W + 2 * g_opt.extra, sh = ppu_height();
  int w = SDL_clamp((int)lround(sw * pixel_aspect() * SHOT_H / sh), 1, SHOT_W);
  for (int y = 0; y < SHOT_H; y++)
    for (int x = 0; x < w; x++) { // the average of what falls into it
      int x0 = x * sw / w, x1 = SDL_max(x0 + 1, (x + 1) * sw / w), y0 = y * sh / SHOT_H, y1 = SDL_max(y0 + 1, (y + 1) * sh / SHOT_H);
      unsigned r = 0, g = 0, b = 0, n = (x1 - x0) * (y1 - y0);
      for (int j = y0; j < y1; j++)
        for (int i = x0; i < x1; i++) { r += g_fb[j][i] >> 16 & 255; g += g_fb[j][i] >> 8 & 255; b += g_fb[j][i] & 255; }
      px[y * w + x] = 0xff000000 | r / n << 16 | g / n << 8 | b / n;
    }
  SDL_Surface *s = SDL_CreateRGBSurfaceWithFormatFrom(px, w, SHOT_H, 32, w * 4, SDL_PIXELFORMAT_RGB888);
  if (s) SDL_SaveBMP(s, path);
  SDL_FreeSurface(s);
}
static bool save_slot(int slot) {
  char name[4] = {(char)('0' + slot), 0};
  if (!save_state(name)) return false;
  save_shot(slot);
  return true;
}
static const MenuSlot *slot_info(int slot) {
  static MenuSlot info;
  static Uint32 px[SHOT_W * SHOT_H];
  if (slot == s_slot_known) return &info;
  char path[1200], name[4] = {(char)('0' + slot), 0};
  struct stat state, shot;
  state_path(path, sizeof path, name);
  info = (MenuSlot){.used = stat(path, &state) == 0};
  s_slot_known = slot;
  if (!info.used) return &info;
  strftime(info.when, sizeof info.when, "%d %b %Y, %H:%M", localtime(&state.st_mtime));
  shot_path(path, sizeof path, slot);
  if (stat(path, &shot) || shot.st_mtime + 2 < state.st_mtime) return &info; // none, or of a state that was here before
  SDL_Surface *file = SDL_LoadBMP(path), *s = file ? SDL_ConvertSurfaceFormat(file, SDL_PIXELFORMAT_ARGB8888, 0) : NULL;
  if (s && s->h == SHOT_H && s->w > 0 && s->w <= SHOT_W) {
    for (int y = 0; y < SHOT_H; y++) memcpy(px + y * s->w, (u8 *)s->pixels + y * s->pitch, s->w * sizeof *px);
    info.w = s->w;
    info.px = px;
  }
  SDL_FreeSurface(s);
  SDL_FreeSurface(file);
  return &info;
}

static u8 *s_ring;
static int s_ring_len, s_ring_head, s_ring_count, s_ring_tick;
static void rewind_init(void) {
  s_ring_len = (int)(s_cfg.rewind_seconds * 60 / REWIND_STEP);
  s_ring = s_ring_len ? malloc(s_ring_len * snes_state_size()) : NULL;
  if (!s_ring) s_ring_len = 0;
}
static void rewind_record(void) {
  if (!s_ring_len || ++s_ring_tick % REWIND_STEP) return;
  party_save(s_ring + s_ring_head * snes_state_size());
  s_ring_head = (s_ring_head + 1) % s_ring_len;
  if (s_ring_count < s_ring_len) s_ring_count++;
}
static bool rewind_step(void) {
  if (!s_ring_count) return false;
  s_ring_head = (s_ring_head + s_ring_len - 1) % s_ring_len;
  s_ring_count--;
  party_forget();
  return snes_state_load(s_ring + s_ring_head * snes_state_size(), snes_state_size());
}

// ---- settings menu --------------------------------------------------------------------------

// Shows the current moment with new picture settings while the game stands still.
static void redraw(void) {
  static s16 drop[MAX_FRAME_AUDIO][2];
  void *now = malloc(snes_state_size());
  if (!now) return;
  snes_state_save(now);
  for (int i = 0; i < 3; i++) { snes_run_frame(); while (audio_read(drop[0], MAX_FRAME_AUDIO)) {} }
  snes_state_load(now, snes_state_size());
  free(now);
}

// The game is silent behind the menu, except online, where its own sound goes on. A sound that
// still plays is damped, and the next one comes after a moment of silence: glued together, quick
// presses would sound like a single one.
static void play_riff(Riff id, int volume) {
  enum { DAMP = OUT_RATE * 4 / 1000, GAP = DAMP + OUT_RATE * 12 / 1000 };
  int n;
  const s16 *in = riff_get(id, OUT_RATE, &n);
  s16 *out = in && s_audio && s_net_state != NET_RUNNING ? calloc(GAP + n, 2 * sizeof *out) : NULL;
  if (!out) return;
  for (int i = 0; i < n * 2; i++) out[GAP * 2 + i] = (s16)SDL_clamp(in[i] * volume / 100, -32768, 32767);
  SDL_LockAudioDevice(s_audio);
  int left = SDL_GetQueuedAudioSize(s_audio) / (2 * sizeof *out), damp = SDL_min(left, DAMP), skip = GAP;
  if (left && s_riff && left <= s_riff_len) {
    const s16 *rest = s_riff + (s_riff_len - left) * 2;
    for (int i = 0; i < damp * 2; i++) out[i] = (s16)(rest[i] * (damp - i / 2) / damp);
    skip = 0;
  }
  SDL_ClearQueuedAudio(s_audio);
  SDL_QueueAudio(s_audio, out + skip * 2, (GAP - skip + n) * 2 * sizeof *out);
  SDL_UnlockAudioDevice(s_audio);
  free(s_riff);
  s_riff = out;
  s_riff_len = GAP + n;
}
static void menu_sound(Riff id) { if (s_cfg.menu_sound) play_riff(id, s_cfg.volume); }

// ---- online games -------------------------------------------------------------------------------
static u8 *s_own_game; // of this player: it waits during an online game
static Uint32 s_net_since;
static char s_own_address[64];

static bool net_start(const char *join, char *err, size_t err_size) {
  if (!s_own_game && !(s_own_game = malloc(snes_state_size()))) { snprintf(err, err_size, "Out of memory"); return false; }
  NetConfig nc = {.join = join, .port = s_cfg.net_port, .delay = s_cfg.net_delay, .extra = g_opt.extra,
                  .no_sprite_limit = g_opt.no_sprite_limit, .rom = s_rom, .version = VERSION};
  if (!net_open(&nc, err, err_size)) return false;
  snes_state_save(s_own_game);
  bool known = net_own_address(s_own_address, sizeof s_own_address);
  if (!known) snprintf(s_own_address, sizeof s_own_address, "not known");
  if (!join && known && s_cfg.net_upnp) upnp_open(s_cfg.net_port, s_own_address, NULL);
  s_net = true;
  s_net_state = NET_CONNECTING;
  s_net_since = SDL_GetTicks();
  s_note_until = 0;
  return true;
}

// Back to the player's own game, as it was.
static void net_finish(void) {
  upnp_close(false);
  net_close();
  s_net = false;
  s_net_state = NET_OFF;
  apply_aspect();
  g_opt.no_sprite_limit = s_cfg.no_sprite_limit;
  snes_state_load(s_own_game, snes_state_size());
  if (s_audio) SDL_ClearQueuedAudio(s_audio);
  redraw();
}

// What the menu says about it.
static void net_status(void) {
  char text[400];
  int dots = 1 + SDL_GetTicks() / 500 % 3;
  if (!s_net) {
    menu_online(ONLINE_NOT, "Race a friend on another PC. One of you hosts, the other one joins with the host's address. "
                            "Both need the same version of this program and a dump of the same region.\nYour own game waits until you are back.");
  } else if (s_net_state == NET_RUNNING) {
    snprintf(text, sizeof text, "Connected. You are player %d.\nChoose a game for two at the title. The picture format of the host counts for both.", net_player() + 1);
    menu_online(ONLINE_PLAYING, text);
  } else if (!net_player()) {
    char far_address[80], port[16] = "";
    UpnpState router = upnp_state(far_address, sizeof far_address);
    if (s_cfg.net_port != NET_DEFAULT_PORT) snprintf(port, sizeof port, ":%d", s_cfg.net_port); // the other player has to add it
    int n = snprintf(text, sizeof text, "Waiting for player 2%.*s\n", dots, "...");
    #define GOLD(what) MENU_MARK what MENU_MARK
    if (router == UPNP_OPEN)
      snprintf(text + n, sizeof text - n, "Your router lets players in. Over the internet your address is " GOLD("%s%s") ", in your own network " GOLD("%s%s") ".",
               far_address, port, s_own_address, port);
    else if (router == UPNP_BEHIND)
      snprintf(text + n, sizeof text - n, "In your network your address is " GOLD("%s%s") ". Your router opened the port, but it is behind another router or "
               "shares its address%s%s%s: players from the internet may not get in.", s_own_address, port, far_address[0] ? " (" : "", far_address, far_address[0] ? ")" : "");
    else if (router == UPNP_ASKING)
      snprintf(text + n, sizeof text - n, "In your network your address is " GOLD("%s%s") ". Asking your router to let players from the internet in%.*s",
               s_own_address, port, dots, "...");
    else
      snprintf(text + n, sizeof text - n, "In your network your address is " GOLD("%s%s") ". Over the internet it is your public one, and %s UDP port " GOLD("%d")
               " to this PC.", s_own_address, port, router == UPNP_OFF ? "your router has to forward" : "your router did not open it by itself: forward", s_cfg.net_port);
    #undef GOLD
    n = (int)strlen(text);
    snprintf(text + n, sizeof text - n, "\nIf Windows asks about the network, allow it.");
    menu_online(ONLINE_WAITING, text);
  } else {
    bool slow = SDL_TICKS_PASSED(SDL_GetTicks(), s_net_since + 6000);
    snprintf(text, sizeof text, "Calling the host%.*s%s", dots, "...", !slow ? "" : "\nNo answer yet. Is the address right, and is the host waiting? Over the internet the "
             "host's router has to forward the UDP port. Both need the same version of this program.");
    menu_online(ONLINE_CALLING, text);
  }
}

static void refresh_picture(void) {
  if (menu_is_open() && !s_net) redraw();
}

static void notify_picture(void) {
  notify("%s  /  Visual overhaul %s", s_cfg.behind ? "3rd Person" : "Isometric (Classic)",
         !s_cfg.overhaul ? "off" : s_cfg.night ? "on (night)" : "on");
}

// Puts a changed setting into effect, whether it came from the menu or from a key.
static void apply(MenuId id) {
  static bool sized; // a program that starts in fullscreen has no window size yet
  switch (id) {
    case M_FULLSCREEN:
      sized |= !(SDL_GetWindowFlags(s_win) & SDL_WINDOW_FULLSCREEN);
      SDL_SetWindowFullscreen(s_win, s_cfg.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
      if (!s_cfg.fullscreen && !sized) { fit_window(); SDL_SetWindowPosition(s_win, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED); }
      break;
    case M_WINDOW: fit_window(); break;
    case M_ASPECT: case M_PIXELS:
      apply_aspect();
      if (!s_cfg.fullscreen) fit_window();
      if (menu_is_open()) redraw();
      break;
    case M_VSYNC: if (SDL_RenderSetVSync(s_ren, s_cfg.vsync)) notify("V-Sync changes at the next start."); break;
    case M_SPRITES:
      g_opt.no_sprite_limit = s_cfg.no_sprite_limit;
      refresh_picture();
      break;
    case M_OVERHAUL: case M_NIGHT:
      g_opt.new_art = g_opt.lights = s_cfg.overhaul;
      g_opt.night = s_cfg.overhaul && s_cfg.night;
      refresh_picture();
      break;
    case M_BEHIND: case M_CAMERA_MOTION: case M_CAMERA_HEIGHT: case M_CAMERA_DISTANCE: case M_CAMERA_FOV:
      g_opt.chase = s_cfg.behind;
      g_opt.camera_motion = s_cfg.camera_motion;
      g_opt.camera_height = s_cfg.camera_height - 100;
      g_opt.camera_distance = s_cfg.camera_distance - 100;
      g_opt.camera_fov = s_cfg.camera_fov - 100;
      refresh_picture();
      break;
    case M_VOLUME: play_riff(RIFF_PICK, s_cfg.volume); break; // to hear how loud it is
    case M_MUSIC: play_riff(RIFF_PICK, s_cfg.volume * s_cfg.music_volume / 100); break;
    case M_BIND: case M_DEFAULTS: bind_inputs(); break;
    case M_DEVICE: rumble_stop(); deal_devices(); break;
    case M_SAVE: case M_LOAD: {
      char slot[4] = {(char)('0' + s_slot), 0};
      bool shown = menu_is_open();
      if (id == M_SAVE) notify(save_slot(s_slot) ? "Saved to slot %d" : "Could not save slot %d", s_slot);
      else {
        bool ok = load_state(slot);
        notify(ok ? "Loaded slot %d" : "Slot %d is empty or from another version", s_slot);
        if (ok && menu_is_open()) menu_close();
      }
      if (!shown) { // by a key or a button: the title of the window is out of sight in fullscreen
        snprintf(s_note, sizeof s_note, "%s", s_title);
        s_note_until = SDL_GetTicks() + 1500;
      }
      break;
    }
    case M_RUMBLE: // to feel what it is
      for (int k = 0; k < MAX_PADS; k++) if (s_pads[k]) SDL_GameControllerRumble(s_pads[k], s_cfg.rumble * 0x9000, s_cfg.rumble * 0x9000, 250);
      break;
    case M_RESET: snes_reset(); rumble_stop(); notify("Reset"); break;
    case M_QUIT: s_quit = true; break;
    case M_HOST: case M_JOIN: {
      char err[300];
      if (!net_start(id == M_JOIN ? s_cfg.net_address : NULL, err, sizeof err)) menu_message(err);
      break;
    }
    case M_LEAVE: net_finish(); rumble_stop(); menu_message("Back in your own game."); break;
    case M_COPY: { // the one that reaches the furthest
      char address[80], text[128];
      if (upnp_state(address, sizeof address) != UPNP_OPEN) snprintf(address, sizeof address, "%s", s_own_address);
      if (s_cfg.net_port != NET_DEFAULT_PORT) snprintf(address + strlen(address), sizeof address - strlen(address), ":%d", s_cfg.net_port);
      snprintf(text, sizeof text, SDL_SetClipboardText(address) ? "Could not copy it." : "Copied %s", address);
      menu_message(text);
      break;
    }
    default: break; // read where it is needed
  }
}

// A state is for both players, so with two of them no key or button saves or loads one by
// accident: that is left to the menu.
static void shortcut(MenuId id) {
  enum { SECOND_PLAYER = 0x90 };
  if (!g.wram[SECOND_PLAYER] && !g.wram[SECOND_PLAYER + 1] && !g_party) { apply(id); return; }
  snprintf(s_note, sizeof s_note, g_party ? "Several players: use the options menu." : "Two players: use the options menu.");
  s_note_until = SDL_GetTicks() + 2000;
}

// The buttons that closed the menu are not for the game.
static void closed_by(Uint32 pad, SDL_Scancode key) {
  config_save(&s_cfg, s_ini);
  if (s_audio && s_net_state != NET_RUNNING) SDL_ClearQueuedAudio(s_audio);
  for (int p = 0; p < PARTY_MAX; p++)
    for (int b = 0; b < BTN_COUNT; b++)
      if ((s_btn[b] >= 0 && pad >> s_btn[b] & 1) || (key && s_layout[p] >= 0 && s_key[s_layout[p]][b] == key)) s_ignore[p] |= 0x8000 >> b;
}

// Controllers in the menu, once per pass of the main loop.
static void menu_pads(void) {
  static Uint32 before, since, again;
  static const struct { int b; MenuInput in; } k[] = {
    {SDL_CONTROLLER_BUTTON_DPAD_UP, MENU_UP}, {SDL_CONTROLLER_BUTTON_DPAD_DOWN, MENU_DOWN},
    {SDL_CONTROLLER_BUTTON_DPAD_LEFT, MENU_LEFT}, {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, MENU_RIGHT}, // these four repeat
    {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, MENU_PREV_TAB}, {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, MENU_NEXT_TAB},
    {SDL_CONTROLLER_BUTTON_A, MENU_OK}, {SDL_CONTROLLER_BUTTON_B, MENU_BACK}, {SDL_CONTROLLER_BUTTON_START, MENU_BACK}};
  const Uint32 sticks = 1u << SDL_CONTROLLER_BUTTON_LEFTSTICK | 1u << SDL_CONTROLLER_BUTTON_RIGHTSTICK;
  Uint32 held = 0, stick = 0, ticks = SDL_GetTicks();
  for (int n = 0; n < MAX_PADS; n++) { // any of them, also one that no player has
    SDL_GameController *pad = s_pads[n];
    if (!pad) continue;
    Uint32 mine = 0;
    for (int b = 0; b < PAD_COUNT; b++) if (pad_down(pad, b)) mine |= 1u << b;
    int x = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX), y = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY);
    if (abs(x) > 16000 || abs(y) > 16000)
      stick |= 1u << (abs(x) > abs(y) ? (x < 0 ? k[2].b : k[3].b) : (y < 0 ? k[0].b : k[1].b));
    if (mine) menu_pad_type(SDL_GameControllerGetType(pad));
    held |= mine;
  }
  Uint32 all = held | stick, pressed = all & ~before;
  before = all;
  if ((held & sticks) != sticks) since = 0;
  else if (!since) since = SDL_max(ticks, 1);
  if (!menu_is_open()) {
    if (since && SDL_TICKS_PASSED(ticks, since + 500)) { menu_open(); since = 0; }
    else if (!s_net) // these would tear an online session apart
      for (int b = BTN_COUNT; b < BIND_COUNT; b++)
        if (s_btn[b] >= 0 && (pressed & held) >> s_btn[b] & 1) shortcut(b == DO_SAVE ? M_SAVE : M_LOAD);
    return;
  }
  for (int b = 0; b < PAD_COUNT; b++) if ((pressed & held) >> b & 1 && menu_pad_button(pad_name(b))) return;
  if (pressed) again = ticks + 380;
  bool repeat = !pressed && SDL_TICKS_PASSED(ticks, again);
  if (repeat) again = ticks + 70;
  for (int i = 0; i < (int)SDL_arraysize(k) && menu_is_open(); i++)
    if ((pressed | (repeat && i < 4 ? all : 0)) >> k[i].b & 1) menu_input(k[i].in);
  if (!menu_is_open()) closed_by(pressed, 0);
}

// ---- main ------------------------------------------------------------------------------------
// The moment an in-between picture stands for. Displays show pictures at even distances, but
// a pass of the main loop starts sooner or later, depending on the work of the one before.
// While the passes keep pace with the display, this clock advances by one refresh at a time
// and only drifts towards the real one; otherwise it is the real one.
static double display_clock(double now, double refresh) {
  static double clock, last, average;
  average += (SDL_min(now - last, 0.1) - average) * 0.05;
  last = now;
  if (average > refresh * 1.5) refresh *= floor(average / refresh + 0.5); // a picture takes longer than one: every second or third then, as evenly
  if (fabs(average - refresh) > refresh * 0.1) return clock = now;
  double error = now - (clock + refresh); // one late pass is made up for by the next, which is early
  if (fabs(error) > refresh * 1.5) return clock = now;
  return clock += refresh + error * 0.05;
}

static void net_ended(NetState s) {
  bool guest = net_player();
  net_finish();
  rumble_stop();
  menu_open_at(guest ? M_JOIN : M_HOST);
  notify(s == NET_LOST ? "The connection was lost." : s == NET_LEFT ? "The other player has left."
       : s == NET_DESYNC ? "The two games no longer match."
       : s == NET_OTHER_REGION ? "The host plays the other region's version." : s == NET_OTHER_VERSION ? "The host has another version of this program."
       : s == NET_BUSY ? "The host is already playing with someone else." : "The online game is over.");
}

// The views of a party with all their lights, or in 3D, take a good part of the time between
// two frames of the game, which goes first: moments between are drawn if that leaves enough
// for more pictures than the game has frames. "took" is the time it took to draw one.
static bool time_between(double took, double period) {
  static double average;
  static bool enough = true;
  average += (SDL_min(took, period * 2) - average) * 0.05;
  if (!s_views) { average = 0; return enough = true; }
  return enough = average < period * (enough ? 0.75 : 0.6);
}

// Returns false when no frame could be run because the other player is behind.
static bool net_run_frame(void) {
  NetState s = net_poll();
  if (s != s_net_state && s == NET_RUNNING) {
    s_net_state = s;
    snprintf(s_note, sizeof s_note, "Connected. You are player %d.", net_player() + 1);
    s_note_until = SDL_GetTicks() + 6000;
    if (menu_is_open()) menu_close();
    closed_by(0, 0);
    SDL_ClearQueuedAudio(s_audio);
    s_ignore[0] = s_ignore[1] = 0xffff; // whatever is held now was not meant for the game
    notify("%s", s_note);
  }
  if (s != NET_CONNECTING && s != NET_RUNNING) { net_ended(s); return false; }
  g_party_menu = 0; // online there are two
  if (s != NET_RUNNING || !net_advance(read_player(0))) return false;
  push_audio(false);
  return true;
}

// ---- party ----------------------------------------------------------------------------
// Three to six players: src/core/party.c runs a machine for each picture. The machine in g is
// the first player's; it is the one that is heard, saved and rewound.
static void show_view(int k, const Snes *m, const u32 (*picture)[MAX_W]) {
  (void)m;
  need_texture(&s_view_tex[k], MAX_W, MAX_H, SDL_TEXTUREACCESS_STREAMING);
  SDL_UpdateTexture(s_view_tex[k], NULL, picture, MAX_W * sizeof(u32));
  memcpy(s_view_px[k], picture, sizeof g_fb);
}

static bool has_device(int p) { return s_pad[p] || s_layout[p] >= 0; }

// The title just made it a party, or ended it; the pictures became more or fewer.
static void follow_party(void) {
  static int players;
  if (g_party > players) {
    int without = 0, last = 0;
    for (int p = 0; p < g_party; p++) if (!has_device(p)) { without++; last = p + 1; }
    if (without) {
      snprintf(s_note, sizeof s_note, without > 1 ? "%d more controllers are needed." : "Player %d has no controller yet.", without > 1 ? without : last);
      s_note_until = SDL_GetTicks() + 6000;
    }
  }
  players = g_party;
  PartyLayout layout = party_layout();
  int views = layout == PARTY_WHOLE ? 0 : party_pictures();
  if (layout == s_layout_now && views == s_views) return;
  s_layout_now = layout;
  s_views = views;
  apply_aspect();
}

static u16 s_test_pads[PARTY_MAX]; // tests: buttons held by players who are not there
static u32 s_test_frame;
static u64 s_test_ticks;           // spent on the frames of the game

static void run_frame(bool mute) {
  u16 pad[PARTY_MAX];
  g_party_menu = 1;
  for (int p = 0; p < PARTY_MAX; p++) {
    pad[p] = p < 2 || g_party ? read_player(p) : 0;
    if (s_test_pads[p] == 0xffff) { // speeding up, and now and then something else at random
      static u32 seed[PARTY_MAX], held[PARTY_MAX];
      if (!(s_test_frame % 16)) { seed[p] = seed[p] * 1664525u + 1013904223u + (u32)p; held[p] = seed[p] >> 16 & 0x03f0; }
      pad[p] |= 0x8000 | held[p];
    } else pad[p] |= s_test_pads[p];
  }
  u64 began = SDL_GetPerformanceCounter();
  s_test_frame++;
  party_frame(pad, show_view);
  push_audio(mute);
  follow_party();
  s_test_ticks += SDL_GetPerformanceCounter() - began;
}

static int fail(const char *msg) {
  fprintf(stderr, "%s\n", msg);
  SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Biker Mice from Mars", msg, s_win);
  return 1;
}

static const RomInfo *find_rom(const char *arg, u32 *size, char *err, size_t n) {
  if (arg) return rom_load(arg, &s_rom, size, err, n);
  if (s_cfg.rom[0]) return rom_load(s_cfg.rom, &s_rom, size, err, n);
  char *base = SDL_GetBasePath(), path[1200];
  const char *dirs[] = {"", base ? base : ""}, *names[] = {"roms/usa.sfc", "roms/eur.sfc", "usa.sfc", "eur.sfc"};
  const RomInfo *r = NULL;
  for (int d = 0; d < 2 && !r; d++)
    for (int i = 0; i < 4 && !r; i++) {
      snprintf(path, sizeof path, "%s%s", dirs[d], names[i]);
      r = rom_load(path, &s_rom, size, err, n);
    }
  SDL_free(base);
  if (!r) snprintf(err, n, "No ROM found.\n\nPass your own dump on the command line, put it at roms/usa.sfc or roms/eur.sfc, or set \"rom\" in\n%sbikermice.ini", s_dir);
  return r;
}

// Where settings, save states and music are kept. RecompLauncher names a folder of its own.
static void find_data_dir(void) {
  const char *launcher = getenv("RECOMPLAUNCHER_DATA");
  if (launcher && *launcher) {
    mkdir(launcher, 0755); // fine if it exists
    snprintf(s_dir, sizeof s_dir, "%s/", launcher);
    return;
  }
  char *pref = SDL_GetPrefPath("", "BikerMiceRecomp");
  snprintf(s_dir, sizeof s_dir, "%s", pref ? pref : "");
  SDL_free(pref);
}

int main(int argc, char **argv) {
  const char *rom_arg = NULL;
  const char *join = NULL;
  bool host = false;
  int test_frames = 0; // run this many frames and exit; used to smoke test the frontend
  const char *test_state = NULL; // with it: a state to start from, buttons the players hold, a picture of the last frame
  const char *test_aspect = NULL; // and a format of the window; the settings file is then left as it is
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--test-frames") && i + 1 < argc) test_frames = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--test-state") && i + 1 < argc) test_state = argv[++i];
    else if (!strcmp(argv[i], "--test-pads") && i + 1 < argc) sscanf(argv[++i], "%hx,%hx,%hx,%hx,%hx,%hx", &s_test_pads[0], &s_test_pads[1], &s_test_pads[2], &s_test_pads[3], &s_test_pads[4], &s_test_pads[5]);
    else if (!strcmp(argv[i], "--test-shot") && i + 1 < argc) s_shot = argv[++i];
    else if (!strcmp(argv[i], "--test-aspect") && i + 1 < argc) test_aspect = argv[++i];
    else if (!strcmp(argv[i], "--host")) host = true;
    else if (!strcmp(argv[i], "--join") && i + 1 < argc) join = argv[++i];
    else rom_arg = argv[i];
  }
  SDL_SetMainReady();
  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER)) {
    // no sound card is not a reason to refuse to start
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER)) return fail(SDL_GetError());
  }
  find_data_dir();
  char err[1500];
  snprintf(s_ini, sizeof s_ini, "%sbikermice.ini", s_dir);
  config_defaults(&s_cfg);
  if (!config_load(&s_cfg, s_ini)) config_save(&s_cfg, s_ini);
  if (test_frames && test_aspect) {
    snprintf(s_cfg.aspect, sizeof s_cfg.aspect, "%s", test_aspect);
    s_cfg.fullscreen = false;
    s_cfg.window_scale = 4;
  }

  u32 size = 0;
  s_info = find_rom(rom_arg, &size, err, sizeof err);
  if (!s_info) return fail(err);
  const RecompImage *image = rom_image(s_info);
  if (!image) {
    snprintf(err, sizeof err, "This build does not contain recompiled code for %s. Rebuild with that ROM present.", s_info->name);
    return fail(err);
  }
  snes_init(s_rom, size, s_info->pal);
  exec_init(image);
  party_configure(s_rom);
  if (test_frames && test_state) {
    size_t n = 0;
    void *state = SDL_LoadFile(test_state, &n);
    if (!state || !snes_state_load(state, n)) return fail("The state for the test could not be loaded.");
    SDL_free(state);
  }
  s_shot_in = test_frames;
  apply_aspect();
  apply(M_SPRITES);
  apply(M_OVERHAUL);
  apply(M_BEHIND);

  s_win = SDL_CreateWindow(TITLE, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 768, 672,
                           SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI | (s_cfg.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0));
  if (!s_win) return fail(SDL_GetError());
  if (!s_cfg.fullscreen) { fit_window(); SDL_SetWindowPosition(s_win, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED); }
  SDL_SetHint(SDL_HINT_RENDER_DRIVER, "direct3d11"); // takes large pictures twice as fast as SDL's first choice; others follow if it is missing
  s_ren = SDL_CreateRenderer(s_win, -1, s_cfg.vsync ? SDL_RENDERER_PRESENTVSYNC : 0);
  if (!s_ren) s_ren = SDL_CreateRenderer(s_win, -1, SDL_RENDERER_SOFTWARE);
  if (!s_ren) return fail(SDL_GetError());
  s_tex = SDL_CreateTexture(s_ren, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STREAMING, MAX_W, MAX_H);
  s_menu_tex = SDL_CreateTexture(s_ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, MENU_W, MENU_H);
  if (!s_tex || !s_menu_tex) return fail(SDL_GetError());
  SDL_SetTextureBlendMode(s_menu_tex, SDL_BLENDMODE_BLEND);
  SDL_SetTextureScaleMode(s_menu_tex, SDL_ScaleModeNearest);
  net_status();
  menu_init(&(MenuHost){&s_cfg, &s_slot, apply, slot_info, menu_sound, controller_name, plays_with});
  int logo_w, logo_h;
  const Uint32 *logo = menu_logo(&logo_w, &logo_h); // also behind the game's own options
  if (logo) wide_set_logo(logo, logo_w, logo_h);
  if (s_cfg.menu_hint && !test_frames) s_hint_until = SDL_GetTicks() + 7000;
  SDL_AudioSpec want = {.freq = OUT_RATE, .format = AUDIO_S16SYS, .channels = 2, .samples = 512};
  s_audio = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
  if (s_audio) SDL_PauseAudioDevice(s_audio, 0);
  bind_inputs();
  deal_devices();
  rewind_init();
  char dir[1100];
  snprintf(dir, sizeof dir, "%smusic/", s_dir);
  if (!music_init(dir)) music_init("music/");
  if (host || join) {
    if (!net_start(join, err, sizeof err)) return fail(err);
    if (host) notify("Waiting for player 2 on UDP port %d", s_cfg.net_port); else notify("Connecting to %s", join);
    s_title_until = 0;
  } else if (s_cfg.auto_resume && !test_frames) load_state("auto");
  const bool only_online = s_net; // no game of one's own to keep

  // frames per second of the console
  const double fps = s_info->pal ? 21281370.0 / (1364 * 312) : 21477272.0 / (1364 * 262 - 2);
  const double freq = (double)SDL_GetPerformanceFrequency();
  double due = SDL_GetPerformanceCounter() / freq;
  bool paused = false, step = false;
  for (int shown = 0; !s_quit;) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      if (e.type == SDL_QUIT) s_quit = true;
      else if (e.type == SDL_CONTROLLERDEVICEADDED) pad_added(e.cdevice.which);
      else if (e.type == SDL_CONTROLLERDEVICEREMOVED) pad_removed(e.cdevice.which);
      else if (e.type == SDL_TEXTINPUT) menu_text(e.text.text);
      else if (e.type == SDL_KEYDOWN && !e.key.repeat) {
        SDL_Keycode k = e.key.keysym.sym;
        Uint16 mod = e.key.keysym.mod;
        bool solo = !s_net; // these would tear an online session apart
        if (menu_is_open() && menu_key(k, mod)) { if (!menu_is_open()) closed_by(0, e.key.keysym.scancode); }
        else if (k == SDLK_ESCAPE) s_quit = true;
        else if (k == SDLK_F1) menu_open();
        else if (k == SDLK_F11 || (k == SDLK_RETURN && (mod & KMOD_ALT))) { s_cfg.fullscreen = !s_cfg.fullscreen; apply(M_FULLSCREEN); }
        else if (k == SDLK_F4) { s_cfg.interpolate = !s_cfg.interpolate; notify("Motion interpolation %s", s_cfg.interpolate ? "on" : "off"); }
        else if (k == SDLK_F6) { s_cfg.overhaul = !s_cfg.overhaul; apply(M_OVERHAUL); notify_picture(); }
        else if (k == SDLK_F9) { s_cfg.behind = !s_cfg.behind; apply(M_BEHIND); notify_picture(); }
        else if (k == SDLK_F8) { s_cfg.smooth = (s_cfg.smooth + 1) % LOOKS; notify("Picture style: %s", g_look_names[s_cfg.smooth]); }
        else if (!solo) {}
        else if (k == SDLK_F5 || (k && k == s_do_key[DO_SAVE])) shortcut(M_SAVE);
        else if (k == SDLK_F7 || (k && k == s_do_key[DO_LOAD])) shortcut(M_LOAD);
        else if (k >= SDLK_0 && k <= SDLK_9) {
          s_slot = k - SDLK_0;
          const MenuSlot *in = slot_info(s_slot);
          notify("State slot %d, %s%s", s_slot, in->used ? "saved on " : "empty", in->when);
        }
        else if (k == SDLK_F2) {
          bool wide = g_opt.extra > 0;
          strcpy(s_cfg.aspect, wide ? "4:3" : "16:9");
          apply(M_ASPECT);
          notify("Aspect ratio %s", s_cfg.aspect);
        }
        else if (k == SDLK_F3) { s_cfg.no_sprite_limit = !s_cfg.no_sprite_limit; apply(M_SPRITES); notify("Sprite limit %s", s_cfg.no_sprite_limit ? "off" : "on"); }
        else if (k == SDLK_p) { paused = !paused; notify(paused ? "Paused" : "Resumed"); }
        else if (k == SDLK_o && paused) step = true;
        else if (k == SDLK_r && (mod & KMOD_CTRL)) apply(M_RESET);
      }
    }
    menu_pads();
    const Uint8 *keys = SDL_GetKeyboardState(NULL);
    if (s_title_until && SDL_TICKS_PASSED(SDL_GetTicks(), s_title_until)) { s_title_until = 0; SDL_SetWindowTitle(s_win, TITLE); }

    double now = SDL_GetPerformanceCounter() / freq, period = 1 / fps;
    static double last_pass;
    bool spinning = now - last_pass < 0.002; // drivers may ignore vsync
    last_pass = now;
    SDL_DisplayMode mode;
    int display = SDL_GetWindowDisplayIndex(s_win);
    int refresh = display >= 0 && !SDL_GetCurrentDisplayMode(display, &mode) ? mode.refresh_rate : 0;
    if (s_cfg.display_rate) refresh = s_cfg.display_rate;
    int speed = !s_net && keys[SDL_SCANCODE_TAB] ? s_cfg.fast_forward : 1;
    static double took;
    g_opt.interpolate = s_cfg.interpolate && refresh > fps * 1.1;
    const bool between = time_between(took, period) && g_opt.interpolate;

    if ((paused && !step && !s_net) || (menu_is_open() && !s_net)) {
      rumble_stop();
      SDL_Delay(8);
      due = SDL_GetPerformanceCounter() / freq;
    } else if (!s_net && keys[SDL_SCANCODE_BACKSPACE] && s_ring_len) {
      rumble_stop();
      if (rewind_step()) run_frame(true);
      SDL_Delay(1000 * REWIND_STEP / 60 / 3); // three times normal speed
      due = SDL_GetPerformanceCounter() / freq;
    } else {
      // "due" is when the next frame has to run. Without interpolation we wait for it;
      // with it we keep redrawing in between at the pace of the display.
      if (!between && due > now) {
        SDL_Delay((Uint32)((due - now) * 1000));
        now = SDL_GetPerformanceCounter() / freq;
        if (now < due) now = due;
      }
      if (between) now = display_clock(now, 1.0 / refresh);
      if (due < now - 0.1) due = now; // after a hiccup, do not try to catch up
      const double began = SDL_GetPerformanceCounter() / freq;
      for (int k = 0; k < 4 && due <= now; k++) {
        if (s_net) {
          if (!net_run_frame()) { due = now + 0.001; break; }
          // the side that is ahead slows down by up to 3 percent
          due += period * (1 + 0.01 * SDL_clamp(net_lead(), 0, 3));
        } else {
          for (int i = 0; i < speed; i++) {
            // With interpolation the next picture comes from party_between().
            // Keep the chase camera moving without drawing the race twice.
            g_opt.defer_chase = between && speed == 1 && !step && !g_party && g_opt.chase && wide_scene();
            g_opt.skip_render = g_opt.defer_chase ||
                                (s_views && speed == 1 && !step && (between || (k < 3 && due + period <= now)));
            run_frame(i > 0);
            g_opt.skip_render = g_opt.defer_chase = false;
            rewind_record();
          }
          due += period;
        }
        rumble_pads();
      }
      if (s_net) net_poll();
      if (between && speed == 1 && !step) party_between(1 - (due - now) / period, show_view);
      took = SDL_GetPerformanceCounter() / freq - began;
      if (between && spinning) SDL_Delay(1);
      step = false;
    }
    net_status();
    present();
    if (test_frames && ++shown >= test_frames) s_quit = true;
  }
  if (test_frames && g_party)
    fprintf(stderr, "party of %d: %d pictures at the end, %d mended, %.2f ms a frame\n", g_party, party_pictures(), party_mended(),
            1000.0 * s_test_ticks / SDL_GetPerformanceFrequency() / (s_test_frame ? s_test_frame : 1));
  if (s_net) net_finish();
  upnp_close(true); // the router gets its port back before we go
  if (s_cfg.auto_resume && !test_frames && !only_online) save_state("auto");
  rumble_stop();
  if (!test_frames || !test_aspect) config_save(&s_cfg, s_ini);
  SDL_Quit();
  return 0;
}
