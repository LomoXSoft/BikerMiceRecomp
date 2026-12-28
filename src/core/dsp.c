// S-DSP, one output frame per call.
#include <math.h>
#include <string.h>
#include "snes.h"

#define D g.dsp
enum { MVOLL = 0x0c, MVOLR = 0x1c, EVOLL = 0x2c, EVOLR = 0x3c, KON = 0x4c, KOFF = 0x5c, FLG = 0x6c, ENDX = 0x7c,
       EFB = 0x0d, PMON = 0x2d, NON = 0x3d, EON = 0x4d, DIR = 0x5d, ESA = 0x6d, EDL = 0x7d };
enum { V_VOLL, V_VOLR, V_PITCHL, V_PITCHH, V_SRCN, V_ADSR0, V_ADSR1, V_GAIN, V_ENVX, V_OUTX };
enum { ENV_RELEASE, ENV_ATTACK, ENV_DECAY, ENV_SUSTAIN };

static s16 s_gauss[512];

// The interpolation ROM is a windowed sinc, normalised so that the four taps of each phase add up to 2048.
static void build_gauss(void) {
  const double pi = 3.14159265358979323846;
  double t[512];
  for (int n = 0; n < 512; n++) {
    double k = 0.5 + n;
    double s = sin(pi * k * 1.280 / 1024), c1 = (cos(pi * k * 2.000 / 1023) - 1) * 0.50, c2 = (cos(pi * k * 4.000 / 1023) - 1) * 0.08;
    t[511 - n] = s * (c1 + c2 + 1.0) / k;
  }
  for (int p = 0; p < 128; p++) {
    int i[4] = {p, p + 256, 511 - p, 255 - p};
    double sum = 0;
    for (int k = 0; k < 4; k++) sum += t[i[k]];
    for (int k = 0; k < 4; k++) s_gauss[i[k]] = (s16)(t[i[k]] * 2048.0 / sum + 0.5);
  }
}

static const u16 k_rate[32] = {30721, 2048, 1536, 1280, 1024, 768, 640, 512, 384, 320, 256, 192, 160, 128, 96, 80,
                               64, 48, 40, 32, 24, 20, 16, 12, 10, 8, 6, 5, 4, 3, 2, 1};
static bool rate_tick(int r) {
  static const u16 phase[3] = {536, 0, 1040}; // for rates 3n, 3n+1, 3n+2
  int ofs = r == 0 ? 1 : r >= 30 ? 0 : phase[r % 3];
  return (D.counter + ofs) % k_rate[r] == 0;
}
static int clamp16(int v) { return v < -32768 ? -32768 : v > 32767 ? 32767 : v; }

// ---- output ring -------------------------------------------------------------
#define RING 16384
static s16 s_ring[RING][2];
static u32 s_wr, s_rd;
int audio_available(void) { return (int)(s_wr - s_rd); }
int audio_read(s16 *dst, int max) {
  int n = 0;
  for (; n < max && s_rd != s_wr; n++, s_rd++) { dst[n * 2] = s_ring[s_rd % RING][0]; dst[n * 2 + 1] = s_ring[s_rd % RING][1]; }
  return n;
}

// ---- voices --------------------------------------------------------------------
static u8 ram(u16 a) { return g.apu.ram[a]; }

static void decode_brr(int i) {
  int hdr = D.v[i].brr_header, shift = hdr >> 4, filter = hdr >> 2 & 3;
  int nibbles = ram(D.v[i].brr_addr + D.v[i].brr_ofs) << 8 | ram(D.v[i].brr_addr + D.v[i].brr_ofs + 1);
  for (int k = 0; k < 4; k++, nibbles <<= 4) {
    int s = (s16)nibbles >> 12;
    s = shift <= 12 ? (s * (1 << shift)) >> 1 : s < 0 ? -2048 : 0;
    int pos = D.v[i].buf_pos;
    int p1 = D.v[i].buf[(pos + 11) % 12], p2 = D.v[i].buf[(pos + 10) % 12] >> 1;
    if (filter == 1) s += (p1 >> 1) + (-p1 >> 5);
    else if (filter == 2) s += p1 - p2 + (p2 >> 4) + ((p1 * -3) >> 6);
    else if (filter == 3) s += p1 - p2 + ((p1 * -13) >> 7) + ((p2 * 3) >> 4);
    D.v[i].buf[pos] = (s16)(clamp16(s) * 2);
    D.v[i].buf_pos = (pos + 1) % 12;
  }
}

static int interpolate(int i) {
  int o = D.v[i].pitch_pos >> 4 & 0xff, p = (D.v[i].pitch_pos >> 12) + D.v[i].buf_pos;
  const s16 *b = D.v[i].buf;
  int r = (s_gauss[255 - o] * b[p % 12]) >> 11;
  r += (s_gauss[511 - o] * b[(p + 1) % 12]) >> 11;
  r += (s_gauss[256 + o] * b[(p + 2) % 12]) >> 11;
  r = (s16)r + ((s_gauss[o] * b[(p + 3) % 12]) >> 11);
  return clamp16(r) & ~1;
}

static void envelope(int i) {
  const u8 *r = &D.regs[i << 4];
  int env = D.v[i].env;
  if (D.v[i].env_mode == ENV_RELEASE) { env -= 8; D.v[i].env = env < 0 ? 0 : env; return; }
  int rate, data = r[V_ADSR1];
  if (r[V_ADSR0] & 0x80) {
    if (D.v[i].env_mode >= ENV_DECAY) {
      env--; env -= env >> 8;
      rate = D.v[i].env_mode == ENV_DECAY ? (r[V_ADSR0] >> 3 & 0xe) + 0x10 : data & 0x1f;
    } else {
      rate = (r[V_ADSR0] & 15) * 2 + 1;
      env += rate < 31 ? 0x20 : 0x400;
    }
  } else {
    data = r[V_GAIN];
    int mode = data >> 5;
    if (mode < 4) { env = data * 0x10; rate = 31; }
    else {
      rate = data & 0x1f;
      if (mode == 4) env -= 0x20;
      else if (mode == 5) { env--; env -= env >> 8; }
      else { env += 0x20; if (mode == 7 && (unsigned)D.v[i].hidden_env >= 0x600) env += 8 - 0x20; }
    }
  }
  if ((env >> 8) == (data >> 5) && D.v[i].env_mode == ENV_DECAY) D.v[i].env_mode = ENV_SUSTAIN;
  D.v[i].hidden_env = env;
  if ((unsigned)env > 0x7ff) {
    env = env < 0 ? 0 : 0x7ff;
    if (D.v[i].env_mode == ENV_ATTACK) D.v[i].env_mode = ENV_DECAY;
  }
  if (rate_tick(rate)) D.v[i].env = env;
}

static int voice(int i, int prev_out) {
  u8 *r = &D.regs[i << 4];
  u16 dir = (D.regs[DIR] << 8) + r[V_SRCN] * 4;
  int pitch = (r[V_PITCHL] | r[V_PITCHH] << 8) & 0x3fff;
  if (i && (D.regs[PMON] >> i & 1)) pitch += ((prev_out >> 5) * pitch) >> 10;

  if (D.v[i].kon_delay) {
    if (D.v[i].kon_delay == 5) {
      D.v[i].brr_addr = ram(dir) | ram(dir + 1) << 8;
      D.v[i].brr_ofs = 1;
      D.v[i].buf_pos = 0;
      D.v[i].brr_header = 0;
    }
    D.v[i].env = D.v[i].hidden_env = 0;
    D.v[i].pitch_pos = --D.v[i].kon_delay & 3 ? 0x4000 : 0;
    pitch = 0;
  }
  u8 header = ram(D.v[i].brr_addr);
  if (!D.v[i].kon_delay || D.v[i].kon_delay < 4) D.v[i].brr_header = header;

  int out = D.regs[NON] >> i & 1 ? (s16)(D.noise * 2) : interpolate(i);
  out = (out * D.v[i].env) >> 11 & ~1;
  r[V_ENVX] = D.v[i].env >> 4;
  r[V_OUTX] = out >> 8;

  if ((D.regs[FLG] & 0x80) || (!D.v[i].kon_delay && (header & 3) == 1)) { D.v[i].env_mode = ENV_RELEASE; D.v[i].env = 0; }
  if (D.every_other) {
    if (D.koff >> i & 1) D.v[i].env_mode = ENV_RELEASE;
    if (D.kon_pending >> i & 1) {
      D.kon_pending &= ~(1 << i);
      D.v[i].kon_delay = 5;
      D.v[i].env_mode = ENV_ATTACK;
      D.regs[ENDX] &= ~(1 << i);
    }
  }
  if (!D.v[i].kon_delay) envelope(i);

  if (D.v[i].pitch_pos >= 0x4000) {
    decode_brr(i);
    if ((D.v[i].brr_ofs += 2) >= 9) {
      D.v[i].brr_ofs = 1;
      D.v[i].brr_addr += 9;
      if (header & 1) {
        D.v[i].brr_addr = ram(dir + 2) | ram(dir + 3) << 8;
        if (!D.v[i].kon_delay) D.regs[ENDX] |= 1 << i;
      }
    }
  }
  int pos = (D.v[i].pitch_pos & 0x3fff) + pitch;
  D.v[i].pitch_pos = pos > 0x7fff ? 0x7fff : pos;
  D.v[i].out = out;
  return out;
}

// ---- song tracking ----------------------------------------------------------------
// The game's sound driver plays background songs on tracks 0-7 and sound effects on
// the tracks above, which borrow voices from the songs. Both cartridges contain the
// same driver, so the three places where it selects a sample tell them apart.
enum { PC_NOTE = 0x13e1, PC_EFFECT = 0x13ae, PC_RESTORE = 0x0d67, SONG_ID = 0x1b04 };

void music_source_write(int v, u16 pc, u8 track) {
  bool effect = pc == PC_EFFECT || track >= 0x10;
  if (pc != PC_NOTE && pc != PC_EFFECT && pc != PC_RESTORE) return;
  g.music.effects = (g.music.effects & ~(1 << v)) | effect << v;
  if (effect || pc != PC_NOTE) return;
  u8 song = g.wram[SONG_ID];
  g.music.owner[v] = song;
  if (song != g.music.song || !g.music.playing) {
    g.music.song = song;
    g.music.playing = true;
    g.music.pos = g.music.fade = 0;
  }
}
void music_command(u8 cmd) {
  if (cmd == 0xef) g.music.playing = false;
  else if ((cmd == 0xec || cmd == 0xed) && g.music.playing && !g.music.fade) g.music.fade = MUSIC_FADE_SAMPLES;
}
static void music_tick(void) {
  if (!g.music.playing) return;
  g.music.pos++;
  if (g.music.fade && !--g.music.fade) g.music.playing = false;
}
static bool voice_muted(int v) { return !(g.music.effects >> v & 1) && g_opt.mute_song[g.music.owner[v]]; }

// ---- mixer ---------------------------------------------------------------------------
typedef struct { int dry[2], echo[2]; } Mix;

static void mix_voice(Mix *m, int i, int out) {
  for (int c = 0; c < 2; c++) {
    int a = (out * (s8)D.regs[i << 4 | c]) >> 7;
    m->dry[c] = clamp16(m->dry[c] + a);
    if (D.regs[EON] >> i & 1) m->echo[c] = clamp16(m->echo[c] + a);
  }
}

// Runs one channel through the echo unit and returns what goes to the output.
static s16 finish_channel(const Mix *m, int c, s16 fir[8], int echo_in, int *echo_out) {
  fir[D.fir_pos] = (s16)(echo_in >> 1);
  int f = 0;
  for (int t = 0; t < 7; t++) f += (fir[(D.fir_pos + 1 + t) & 7] * (s8)D.regs[t << 4 | 15]) >> 6;
  f = clamp16((s16)f + ((fir[D.fir_pos] * (s8)D.regs[0x7f]) >> 6)) & ~1;
  *echo_out = clamp16(m->echo[c] + (s16)((f * (s8)D.regs[EFB]) >> 7)) & ~1;
  int v = (s16)((m->dry[c] * (s8)D.regs[c ? MVOLR : MVOLL]) >> 7) + (s16)((f * (s8)D.regs[c ? EVOLR : EVOLL]) >> 7);
  return D.regs[FLG] & 0x40 ? 0 : clamp16(v);
}

// A second mix without the replaced song. It has an echo buffer of its own, so
// that the machine state does not depend on what the player listens to.
static s16 s_alt_echo[0x8000 / 4][2], s_alt_fir[2][8];

void dsp_sample(void) {
  D.every_other ^= 1;
  if (D.every_other) D.koff = D.regs[KOFF];
  D.counter = D.counter ? D.counter - 1 : 30720 - 1;
  if (rate_tick(D.regs[FLG] & 0x1f)) D.noise = (((D.noise << 13) ^ (D.noise << 14)) & 0x4000) ^ (D.noise >> 1);
  music_tick();

  Mix full = {0}, alt = {0};
  for (int i = 0, prev = 0; i < 8; i++) {
    prev = voice(i, prev);
    mix_voice(&full, i, prev);
    if (!voice_muted(i)) mix_voice(&alt, i, prev);
  }

  u16 ep = (D.regs[ESA] << 8) + D.echo_pos;
  D.fir_pos = (D.fir_pos + 1) & 7;
  bool use_alt = g_opt.mute_song[g.music.song];
  s16 out[2];
  for (int c = 0; c < 2; c++) {
    u16 a = ep + c * 2;
    int w, w_alt = 0;
    s16 *alt_cell = &s_alt_echo[D.echo_pos / 4][c];
    s16 o = finish_channel(&full, c, D.fir[c], (s16)(ram(a) | ram(a + 1) << 8), &w);
    s16 o_alt = g_opt.unheard ? 0 : finish_channel(&alt, c, s_alt_fir[c], *alt_cell, &w_alt);
    out[c] = use_alt ? o_alt : o;
    if (!(D.regs[FLG] & 0x20)) { g.apu.ram[a] = (u8)w; g.apu.ram[(u16)(a + 1)] = w >> 8; if (!g_opt.unheard) *alt_cell = w_alt; }
  }
  if (!D.echo_pos) D.echo_len = (D.regs[EDL] & 15) * 0x800;
  D.echo_pos += 4;
  if (D.echo_pos >= D.echo_len) D.echo_pos = 0;

  if (g_opt.unheard) return;
  if (s_wr - s_rd >= RING) s_rd++;
  s_ring[s_wr % RING][0] = out[0];
  s_ring[s_wr++ % RING][1] = out[1];
}

u8 dsp_read(u8 r) { return D.regs[r]; }
void dsp_write(u8 r, u8 v) {
  D.regs[r] = v;
  if (r == KON) D.kon_pending = v;
  else if (r == ENDX) D.regs[ENDX] = 0;
}
void dsp_reset(void) {
  if (!s_gauss[511]) build_gauss();
  memset(&D, 0, sizeof D);
  D.regs[FLG] = 0xe0;
  D.noise = 0x4000;
}
