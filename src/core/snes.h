// Machine state and public API of the runtime the recompiled code links against.
#pragma once
#include <stdlib.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;

#define LIKELY(x) __builtin_expect(!!(x), 1)
#define UNLIKELY(x) __builtin_expect(!!(x), 0)
#define INLINE static inline __attribute__((always_inline))

#define SCREEN_W 256
#define MAX_EXTRA 96 // widest margin that can be rendered on each side
#define MAX_W (SCREEN_W + 2 * MAX_EXTRA)
#define MAX_H 239

typedef struct {
  // 65816
  u16 a, x, y, s, d, pc;
  u8 db, pb;
  u8 fn, fv, fm, fx, fd, fi, fc, e;
  u16 z; // Z flag is set when this is zero
  bool waiting, stopped;
  bool nmi_pending, irq_line, int_poll, frame_done;

  // timing, in master clocks
  u64 clk, next_ev, line_start;
  u16 vpos;
  u8 stage;
  u8 rom_speed; // access time of banks $80-$ff: 6 with FastROM enabled, else 8
  u64 frame;

  // CPU-side registers
  u8 nmitimen, wrio, wrmpya, wrdivb, mdr;
  u16 wrdiv, rddiv, rdmpy, htime, vtime;
  bool nmi_flag, irq_flag, irq_done;
  u8 joy_strobe, joy_shift[2];
  u16 joy_auto[4];
  u32 wmadd;
  u8 hdmaen, hdma_do, hdma_active;
  u64 autojoy_end;
  struct {
    u8 ctl, bbus, abank, ibank, line, unused;
    u16 aaddr, count, taddr;
  } dma[8];

  // PPU
  u16 vram[0x8000];
  u16 cgram[256];
  u8 oam[544];
  u8 inidisp, obsel, bgmode, mosaic, bgsc[4], vmain, m7sel;
  u8 bgnba[4];
  u16 bghofs[4], bgvofs[4];
  u8 bgofs_latch, bgofs_latch2, m7_latch, cgadd, cg_latch, cg_flip, oam_latch;
  s16 m7[4], m7x, m7y, m7h, m7v;
  u16 vmadd, vram_buf, oamadd, oam_addr;
  u8 w12sel, w34sel, wobjsel, wh[4], wbglog, wobjlog, tm, ts, tmw, tsw, cgwsel, cgadsub, setini;
  u16 fixed_color;
  u16 hlatch, vlatch;
  u8 hflip, vflip, counter_latched, ppu1_mdr, ppu2_mdr;
  bool obj_range_over, obj_time_over;

  // APU
  struct {
    u64 cycles; // SPC700 cycles executed
    u16 pc;
    u8 a, x, y, sp, fn, fv, fp, fb, fh, fi, fz, fc;
    u8 ram[0x10000];
    u8 in[4], out[4];
    u8 control, dsp_addr;
    bool rom_enabled, halted;
    struct { u8 target, stage, out; u16 div; bool on; } timer[3];
    u64 dsp_next;
  } apu;
  struct {
    u8 regs[128];
    struct {
      s16 buf[12];
      u8 buf_pos, brr_header, brr_ofs, env_mode, kon_delay;
      u16 brr_addr, pitch_pos;
      s32 env, hidden_env;
      s16 out;
    } v[8];
    u8 kon_pending, koff, every_other;
    u16 noise;
    u32 counter;
    u16 echo_pos, echo_len;
    s16 fir[2][8];
    u8 fir_pos;
  } dsp;

  // Which background song each voice belongs to; see music_* in dsp.c.
  struct {
    u8 owner[8];     // song that started the note on this voice, 0 = none
    u8 effects;      // voices currently borrowed by sound effects
    u8 song;         // current song, 0 = none
    bool playing;
    u16 fade;        // samples left of a fade-out, 0 = not fading
    u32 pos;         // samples since the song started
  } music;

  u8 wram[0x20000];
} Snes;

// The pictures of a party are made on threads of their own (crew.h), each by a machine of its
// own: what belongs to one machine or to the picture of it, there is one of for each thread.
#define PER_VIEW _Thread_local
// Large arrays of that kind are made for the threads that draw, not for every thread of the program.
#define MAKE_ROOM(p) do { if (!(p) && !((p) = calloc(1, sizeof *(p)))) abort(); } while (0)
void snes_make_room(void); // on each thread, before anything is drawn; snes_init() does it for its own
extern PER_VIEW Snes g;
extern PER_VIEW const u8 *g_rom;
extern u32 g_rom_mask;
extern bool g_pal;

// ---- machine ------------------------------------------------------------
typedef struct {
  int extra;            // additional columns rendered on each side (0 = original picture)
  bool skip_render;     // leave g_fb alone, for frames nobody sees; machine state is unaffected
  bool defer_chase;     // while skipping, advance the camera for the interpolated picture
  bool interpolate;     // keep what ppu_interpolate() needs
  bool new_art;         // backgrounds of this project where the game has none
  bool lights;          // what shines in the game throws light on what is around it
  bool night;           // with the lights: the races are held at night
  bool chase;           // the races are seen from behind the bike
  int camera_motion;    // 0..100, affects only the chase view
  int camera_height, camera_distance, camera_fov; // percent offsets from the original lens
  bool no_sprite_limit; // lift the 32 sprites / 34 tiles per line limits
  bool mute_song[256];  // songs left out of the sound output because the host plays a replacement
} SnesOptions;
extern SnesOptions g_opt;
extern PER_VIEW bool g_unheard; // the machine of this thread is one nobody listens to

void snes_init(const u8 *rom, u32 size, bool pal);
void snes_reset(void);
void snes_run_frame(void);
void snes_set_input(int port, u16 buttons); // SNES bit order: B Y Sel Start U D L R A X L R (bit 15 first)
bool snes_sync(u16 pc);                     // slow path of SYNC(); true when the caller must return
u8 snes_read(u32 addr);                     // side-effectful bus access, no timing
void snes_write(u32 addr, u8 v);
size_t snes_state_size(void);
void snes_state_save(void *dst);
bool snes_state_load(const void *src, size_t size);

// ---- PPU ----------------------------------------------------------------
extern PER_VIEW u32 (*g_fb_room)[MAX_H][MAX_W];
#define g_fb (*g_fb_room) // XRGB8888, SCREEN_W + 2 * extra columns used
int ppu_height(void);
void ppu_make_room(void);
void ppu_line(int line);
u8 ppu_read(u8 reg);
void ppu_write(u8 reg, u8 v);
void ppu_vblank_start(void);
// Redraws g_fb at a moment between the previous frame (0) and the current one (1).
// Only presentation: machine state is unchanged afterwards.
void ppu_interpolate(double t);

// ---- APU ----------------------------------------------------------------
void apu_reset(void);
void apu_sync(void); // run the SPC700 up to the current master clock
u8 apu_read(u8 port);
void apu_write(u8 port, u8 v);
void dsp_reset(void);
u8 dsp_read(u8 r);
void dsp_write(u8 r, u8 v);
void dsp_sample(void);
void music_source_write(int voice, u16 pc, u8 track); // the driver selected a sample for a voice
void music_command(u8 cmd);                            // command sent to the sound driver
#define MUSIC_FADE_SAMPLES 48000
int audio_read(s16 *dst, int max_frames); // 32040 Hz stereo
int audio_available(void);
#define AUDIO_RATE 32040

// ---- execution ----------------------------------------------------------
typedef void (*RecompFn)(int entry);
typedef struct { u32 pc; u8 mx; u16 fn; u16 entry; } RecompEntry; // mx = m << 1 | x
typedef struct {
  const char *sha1;
  const RecompFn *fns;
  const RecompEntry *entries;
  u32 num_entries;
} RecompImage;

typedef enum { EXEC_RECOMP, EXEC_INTERP } ExecMode;
extern ExecMode g_exec_mode;
extern PER_VIEW u64 g_interp_steps, g_recomp_calls;
extern u8 *g_coverage; // optional: 1 << mx recorded per 24-bit PC (instruction starts)

void exec_init(const RecompImage *image); // NULL = interpreter only
void exec_run(void);
void interp_step(void);
void cpu_interrupt(u16 vector);
