// SDL2 frontend: window, sound, input, save states, rewind.
#define SDL_MAIN_HANDLED // plain main() everywhere, no SDL2main
#include <SDL.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../core/widescreen.h"
#include "config.h"
#include "music.h"
#include "net.h"
#include "rom.h"
#ifdef _WIN32
#include <direct.h>
#define mkdir(path, mode) _mkdir(path)
#else
#include <sys/stat.h>
#endif

enum { OUT_RATE = 48000, REWIND_STEP = 6, MAX_FRAME_AUDIO = 2048 };

static Config s_cfg;
static SDL_Window *s_win;
static SDL_Renderer *s_ren;
static SDL_Texture *s_tex;
static SDL_AudioDeviceID s_audio;
static SDL_GameController *s_pad[2];
static char s_dir[1024];
static const RomInfo *s_info;
static u8 *s_rom;
static int s_slot;
#define TITLE "Biker Mice from Mars Recomp v" VERSION
static char s_title[128];
static Uint32 s_title_until;

static void notify(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(s_title, sizeof s_title, fmt, ap);
  va_end(ap);
  SDL_SetWindowTitle(s_win, s_title);
  s_title_until = SDL_GetTicks() + 2000;
}

// ---- picture ------------------------------------------------------------------------
static double pixel_aspect(void) { return s_cfg.square_pixels ? 1.0 : 8.0 / 7.0; }

static void apply_aspect(void) {
  int w = 4, h = 3;
  sscanf(s_cfg.aspect, "%d:%d", &w, &h);
  int extra = 0;
  if (h > 0 && w * 3 > h * 4) extra = (int)lround((224.0 * w / h / pixel_aspect() - SCREEN_W) / 2);
  wide_configure(s_rom, extra);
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
  SDL_RenderCopy(s_ren, s_tex, &src, &dst);
  SDL_RenderPresent(s_ren);
}

static void fit_window(void) {
  int w = SCREEN_W + 2 * g_opt.extra;
  SDL_SetWindowSize(s_win, (int)lround(w * pixel_aspect() * s_cfg.window_scale), 224 * s_cfg.window_scale);
}

// ---- sound ---------------------------------------------------------------------------
// Resamples 32 kHz to the device rate. The ratio follows the queue length by up to
// half a percent, which hides the difference between the display and console clocks.
static void push_audio(bool mute) {
  static s16 in[MAX_FRAME_AUDIO + 4][2];
  static double pos;
  static s16 out[MAX_FRAME_AUDIO * 2][2];
  int n = 3 + audio_read(in[3], MAX_FRAME_AUDIO); // three frames of history for the interpolator
  if (!s_audio) return;
  const int target = OUT_RATE * 4 * 50 / 1000; // 50 ms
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
  if (!mute && queued < target * 4) SDL_QueueAudio(s_audio, out, m * sizeof *out);
}

// ---- input ----------------------------------------------------------------------------
static SDL_Scancode s_key[2][BTN_COUNT];
static SDL_GameControllerButton s_btn[BTN_COUNT];

static void bind_inputs(void) {
  for (int b = 0; b < BTN_COUNT; b++) {
    for (int p = 0; p < 2; p++) {
      SDL_Keycode k = s_cfg.key[p][b][0] ? SDL_GetKeyFromName(s_cfg.key[p][b]) : SDLK_UNKNOWN;
      if (s_cfg.key[p][b][0] && k == SDLK_UNKNOWN) SDL_Log("unknown key name: %s", s_cfg.key[p][b]);
      s_key[p][b] = SDL_GetScancodeFromKey(k);
    }
    s_btn[b] = SDL_GameControllerGetButtonFromString(s_cfg.pad[b]);
  }
}

static void pad_added(int index) {
  if (!SDL_IsGameController(index)) return;
  SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(index);
  for (int p = 0; p < 2; p++)
    if (s_pad[p] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(s_pad[p])) == id) return;
  for (int p = 0; p < 2; p++)
    if (!s_pad[p] && (s_pad[p] = SDL_GameControllerOpen(index))) {
      notify("Player %d: %s", p + 1, SDL_GameControllerName(s_pad[p]));
      return;
    }
}
static void pad_removed(SDL_JoystickID id) {
  for (int p = 0; p < 2; p++)
    if (s_pad[p] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(s_pad[p])) == id) {
      SDL_GameControllerClose(s_pad[p]);
      s_pad[p] = NULL;
    }
}

static u16 read_player(int p) {
  const Uint8 *keys = SDL_GetKeyboardState(NULL);
  u16 v = 0;
  for (int b = 0; b < BTN_COUNT; b++) {
    bool down = s_key[p][b] != SDL_SCANCODE_UNKNOWN && keys[s_key[p][b]];
    if (s_pad[p] && s_btn[b] != SDL_CONTROLLER_BUTTON_INVALID) down |= SDL_GameControllerGetButton(s_pad[p], s_btn[b]);
    if (down) v |= 0x8000 >> b;
  }
  if (s_pad[p]) {
    const int dead = 12000;
    int x = SDL_GameControllerGetAxis(s_pad[p], SDL_CONTROLLER_AXIS_LEFTX), y = SDL_GameControllerGetAxis(s_pad[p], SDL_CONTROLLER_AXIS_LEFTY);
    if (x < -dead) v |= 0x8000 >> BTN_LEFT;
    if (x > dead) v |= 0x8000 >> BTN_RIGHT;
    if (y < -dead) v |= 0x8000 >> BTN_UP;
    if (y > dead) v |= 0x8000 >> BTN_DOWN;
  }
  // a real pad cannot press opposite directions; the game does not expect it
  if ((v & 0x0300) == 0x0300) v &= ~0x0300;
  if ((v & 0x0c00) == 0x0c00) v &= ~0x0c00;
  return v;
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
  snes_state_save(buf);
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
  SDL_free(buf);
  return ok;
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
  snes_state_save(s_ring + s_ring_head * snes_state_size());
  s_ring_head = (s_ring_head + 1) % s_ring_len;
  if (s_ring_count < s_ring_len) s_ring_count++;
}
static bool rewind_step(void) {
  if (!s_ring_count) return false;
  s_ring_head = (s_ring_head + s_ring_len - 1) % s_ring_len;
  s_ring_count--;
  return snes_state_load(s_ring + s_ring_head * snes_state_size(), snes_state_size());
}

// ---- main ------------------------------------------------------------------------------------
static bool s_net;

static void net_ended(NetState s) {
  notify(s == NET_LOST ? "Connection lost" : s == NET_DESYNC ? "The two games no longer match, session ended"
       : s == NET_REFUSED ? "The host is playing the other region's version" : "Session ended");
  net_close();
  s_net = false;
}

// Returns false when no frame could be run because the other player is behind.
static bool net_run_frame(void) {
  static NetState before;
  NetState s = net_poll();
  if (s != before && s == NET_RUNNING) notify("Connected - you are player %d", net_player() + 1);
  before = s;
  if (s != NET_CONNECTING && s != NET_RUNNING) { before = NET_OFF; net_ended(s); return false; }
  if (s != NET_RUNNING || !net_advance(read_player(0))) return false;
  push_audio(false);
  return true;
}

static void run_frame(bool mute) {
  snes_set_input(0, read_player(0));
  snes_set_input(1, read_player(1));
  snes_run_frame();
  push_audio(mute);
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
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--test-frames") && i + 1 < argc) test_frames = atoi(argv[++i]);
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
  char ini[1100], err[1500];
  snprintf(ini, sizeof ini, "%sbikermice.ini", s_dir);
  config_defaults(&s_cfg);
  if (!config_load(&s_cfg, ini)) config_save(&s_cfg, ini);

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
  apply_aspect();
  g_opt.no_sprite_limit = s_cfg.no_sprite_limit;
  g_opt.new_art = s_cfg.new_art;

  SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, s_cfg.smooth ? "linear" : "nearest");
  s_win = SDL_CreateWindow(TITLE, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 768, 672,
                           SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI | (s_cfg.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0));
  if (!s_win) return fail(SDL_GetError());
  if (!s_cfg.fullscreen) { fit_window(); SDL_SetWindowPosition(s_win, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED); }
  s_ren = SDL_CreateRenderer(s_win, -1, s_cfg.vsync ? SDL_RENDERER_PRESENTVSYNC : 0);
  if (!s_ren) s_ren = SDL_CreateRenderer(s_win, -1, SDL_RENDERER_SOFTWARE);
  if (!s_ren) return fail(SDL_GetError());
  s_tex = SDL_CreateTexture(s_ren, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STREAMING, MAX_W, MAX_H);
  if (!s_tex) return fail(SDL_GetError());
  SDL_AudioSpec want = {.freq = OUT_RATE, .format = AUDIO_S16SYS, .channels = 2, .samples = 512};
  s_audio = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
  if (s_audio) SDL_PauseAudioDevice(s_audio, 0);
  bind_inputs();
  rewind_init();
  char dir[1100];
  snprintf(dir, sizeof dir, "%smusic/", s_dir);
  if (!music_init(dir)) music_init("music/");
  if (host || join) {
    NetConfig nc = {.join = join, .port = s_cfg.net_port, .delay = s_cfg.net_delay, .extra = g_opt.extra,
                    .no_sprite_limit = g_opt.no_sprite_limit, .rom = s_rom};
    if (!net_open(&nc, err, sizeof err)) return fail(err);
    s_net = true;
    if (host) notify("Waiting for player 2 on UDP port %d", nc.port); else notify("Connecting to %s", join);
    s_title_until = 0;
  } else if (s_cfg.auto_resume && !test_frames) load_state("auto");
  const bool was_online = s_net;

  // frames per second of the console
  const double fps = s_info->pal ? 21281370.0 / (1364 * 312) : 21477272.0 / (1364 * 262 - 2);
  const double freq = (double)SDL_GetPerformanceFrequency();
  double due = SDL_GetPerformanceCounter() / freq;
  bool quit = false, paused = false, step = false;
  for (int shown = 0; !quit;) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      if (e.type == SDL_QUIT) quit = true;
      else if (e.type == SDL_CONTROLLERDEVICEADDED) pad_added(e.cdevice.which);
      else if (e.type == SDL_CONTROLLERDEVICEREMOVED) pad_removed(e.cdevice.which);
      else if (e.type == SDL_KEYDOWN && !e.key.repeat) {
        SDL_Keycode k = e.key.keysym.sym;
        Uint16 mod = e.key.keysym.mod;
        char slot[4] = {(char)('0' + s_slot), 0};
        bool solo = !s_net; // these would tear an online session apart
        if (k == SDLK_ESCAPE) quit = true;
        else if (k == SDLK_F11 || (k == SDLK_RETURN && (mod & KMOD_ALT))) {
          s_cfg.fullscreen = !s_cfg.fullscreen;
          SDL_SetWindowFullscreen(s_win, s_cfg.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
        }
        else if (k == SDLK_F4) { s_cfg.interpolate = !s_cfg.interpolate; notify("Motion interpolation %s", s_cfg.interpolate ? "on" : "off"); }
        else if (k == SDLK_F6) { g_opt.new_art = s_cfg.new_art = !s_cfg.new_art; notify("New artwork %s", s_cfg.new_art ? "on" : "off"); }
        else if (!solo) {}
        else if (k == SDLK_F5) notify(save_state(slot) ? "Saved to slot %d" : "Could not save slot %d", s_slot);
        else if (k == SDLK_F7) notify(load_state(slot) ? "Loaded slot %d" : "Slot %d is empty or from another version", s_slot);
        else if (k >= SDLK_0 && k <= SDLK_9) { s_slot = k - SDLK_0; notify("State slot %d", s_slot); }
        else if (k == SDLK_F2) {
          bool wide = g_opt.extra > 0;
          strcpy(s_cfg.aspect, wide ? "4:3" : "16:9");
          apply_aspect();
          if (!s_cfg.fullscreen) fit_window();
          notify("Aspect ratio %s", s_cfg.aspect);
        }
        else if (k == SDLK_F3) { g_opt.no_sprite_limit = s_cfg.no_sprite_limit = !s_cfg.no_sprite_limit; notify("Sprite limit %s", s_cfg.no_sprite_limit ? "off" : "on"); }
        else if (k == SDLK_p) { paused = !paused; notify(paused ? "Paused" : "Resumed"); }
        else if (k == SDLK_o && paused) step = true;
        else if (k == SDLK_r && (mod & KMOD_CTRL)) { snes_reset(); notify("Reset"); }
      }
    }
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
    g_opt.interpolate = s_cfg.interpolate && refresh > fps * 1.1;

    if (paused && !step) {
      SDL_Delay(8);
      due = SDL_GetPerformanceCounter() / freq;
    } else if (!s_net && keys[SDL_SCANCODE_BACKSPACE] && s_ring_len) {
      if (rewind_step()) run_frame(true);
      SDL_Delay(1000 * REWIND_STEP / 60 / 3); // three times normal speed
      due = SDL_GetPerformanceCounter() / freq;
    } else {
      // "due" is when the next frame has to run. Without interpolation we wait for it;
      // with it we keep redrawing in between at the pace of the display.
      if (!g_opt.interpolate && due > now) {
        SDL_Delay((Uint32)((due - now) * 1000));
        now = SDL_GetPerformanceCounter() / freq;
        if (now < due) now = due;
      }
      if (due < now - 0.1) due = now; // after a hiccup, do not try to catch up
      for (int k = 0; k < 4 && due <= now; k++) {
        if (s_net) {
          if (!net_run_frame()) { due = now + 0.001; break; }
          // the side that is ahead slows down by up to 3 percent
          due += period * (1 + 0.01 * SDL_clamp(net_lead(), 0, 3));
        } else {
          for (int i = 0; i < speed; i++) { run_frame(i > 0); rewind_record(); }
          due += period;
        }
      }
      if (s_net) net_poll();
      if (g_opt.interpolate && speed == 1 && !step) ppu_interpolate(1 - (due - SDL_GetPerformanceCounter() / freq) / period);
      if (g_opt.interpolate && spinning) SDL_Delay(1);
      step = false;
    }
    present();
    if (test_frames && ++shown >= test_frames) quit = true;
  }
  if (s_cfg.auto_resume && !test_frames && !was_online) save_state("auto");
  net_close();
  config_save(&s_cfg, ini);
  SDL_Quit();
  return 0;
}
