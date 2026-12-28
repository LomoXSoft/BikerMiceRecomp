// S-SMP: SPC700 core, timers and I/O ports. Runs lazily, catching up with the
// main CPU whenever a port is touched and once per scanline.
#include <string.h>
#include "snes.h"

#define A g.apu
#define SPC_HZ (AUDIO_RATE * 32ull)

static const u8 k_ipl[64] = {
  0xcd, 0xef, 0xbd, 0xe8, 0x00, 0xc6, 0x1d, 0xd0, 0xfc, 0x8f, 0xaa, 0xf4, 0x8f, 0xbb, 0xf5, 0x78,
  0xcc, 0xf4, 0xd0, 0xfb, 0x2f, 0x19, 0xeb, 0xf4, 0xd0, 0xfc, 0x7e, 0xf4, 0xd0, 0x0b, 0xe4, 0xf5,
  0xcb, 0xf4, 0xd7, 0x00, 0xfc, 0xd0, 0xf3, 0xab, 0x01, 0x10, 0xef, 0x7e, 0xf4, 0x10, 0xeb, 0xba,
  0xf6, 0xda, 0x00, 0xba, 0xf4, 0xc4, 0xf4, 0xdd, 0x5d, 0xd0, 0xdb, 0x1f, 0x00, 0x00, 0xc0, 0xff};

static const u8 k_cycles[256] = {
  2, 8, 4, 5, 3, 4, 3, 6, 2, 6, 5, 4, 5, 4, 6, 8, 2, 8, 4, 5, 4, 5, 5, 6, 5, 5, 6, 5, 2, 2, 4, 6,
  2, 8, 4, 5, 3, 4, 3, 6, 2, 6, 5, 4, 5, 4, 5, 4, 2, 8, 4, 5, 4, 5, 5, 6, 5, 5, 6, 5, 2, 2, 3, 8,
  2, 8, 4, 5, 3, 4, 3, 6, 2, 6, 4, 4, 5, 4, 6, 6, 2, 8, 4, 5, 4, 5, 5, 6, 5, 5, 4, 5, 2, 2, 4, 3,
  2, 8, 4, 5, 3, 4, 3, 6, 2, 6, 4, 4, 5, 4, 5, 5, 2, 8, 4, 5, 4, 5, 5, 6, 5, 5, 5, 5, 2, 2, 3, 6,
  2, 8, 4, 5, 3, 4, 3, 6, 2, 6, 5, 4, 5, 2, 4, 5, 2, 8, 4, 5, 4, 5, 5, 6, 5, 5, 5, 5, 2, 2, 12, 5,
  3, 8, 4, 5, 3, 4, 3, 6, 2, 6, 4, 4, 5, 2, 4, 4, 2, 8, 4, 5, 4, 5, 5, 6, 5, 5, 5, 5, 2, 2, 3, 4,
  3, 8, 4, 5, 4, 5, 4, 7, 2, 5, 6, 4, 5, 2, 4, 9, 2, 8, 4, 5, 5, 6, 6, 7, 4, 5, 5, 5, 2, 2, 6, 3,
  2, 8, 4, 5, 3, 4, 3, 6, 2, 4, 5, 3, 4, 3, 4, 3, 2, 8, 4, 5, 4, 5, 5, 6, 3, 4, 5, 4, 2, 2, 4, 3};

static u8 rd(u16 a) {
  if (a >= 0xf0 && a < 0x100) {
    switch (a & 15) {
      case 2: return A.dsp_addr;
      case 3: return dsp_read(A.dsp_addr & 0x7f);
      case 4: case 5: case 6: case 7: return A.in[a & 3];
      case 8: case 9: return A.ram[a];
      case 13: case 14: case 15: { u8 v = A.timer[(a & 15) - 13].out; A.timer[(a & 15) - 13].out = 0; return v; }
    }
    return 0;
  }
  if (a >= 0xffc0 && A.rom_enabled) return k_ipl[a - 0xffc0];
  return A.ram[a];
}
static void wr(u16 a, u8 v) {
  A.ram[a] = v;
  if (a < 0xf0 || a >= 0x100) return;
  switch (a & 15) {
    case 1:
      for (int i = 0; i < 3; i++) {
        bool on = v >> i & 1;
        if (on && !A.timer[i].on) A.timer[i].stage = A.timer[i].out = 0;
        A.timer[i].on = on;
      }
      if (v & 0x10) A.in[0] = A.in[1] = 0;
      if (v & 0x20) A.in[2] = A.in[3] = 0;
      A.rom_enabled = v >> 7;
      break;
    case 2: A.dsp_addr = v; break;
    case 3:
      if (A.dsp_addr & 0x80) break;
      if ((A.dsp_addr & 15) == 4) music_source_write(A.dsp_addr >> 4, A.pc, A.x);
      dsp_write(A.dsp_addr, v);
      break;
    case 4: case 5: case 6: case 7: A.out[a & 3] = v; break;
    case 10: case 11: case 12: A.timer[(a & 15) - 10].target = v; break;
  }
}

static u8 fetch(void) { return rd(A.pc++); }
static u16 fetch16(void) { u16 l = fetch(); return l | fetch() << 8; }
static u16 dp(u8 o) { return (A.fp ? 0x100 : 0) | o; }
static u16 rdw_dp(u8 o) { u16 l = rd(dp(o)); return l | rd(dp(o + 1)) << 8; }
static u16 rdw(u16 a) { u16 l = rd(a); return l | rd(a + 1) << 8; }
static void push(u8 v) { A.ram[0x100 | A.sp--] = v; }
static u8 pop(void) { return A.ram[0x100 | ++A.sp]; }
static void push16(u16 v) { push(v >> 8); push((u8)v); }
static u16 pop16(void) { u16 l = pop(); return l | pop() << 8; }
static u8 nz(u8 v) { A.fn = v >> 7; A.fz = v == 0; return v; }
static u8 psw(void) { return A.fn << 7 | A.fv << 6 | A.fp << 5 | A.fb << 4 | A.fh << 3 | A.fi << 2 | A.fz << 1 | A.fc; }
static void set_psw(u8 p) {
  A.fn = p >> 7; A.fv = p >> 6 & 1; A.fp = p >> 5 & 1; A.fb = p >> 4 & 1;
  A.fh = p >> 3 & 1; A.fi = p >> 2 & 1; A.fz = p >> 1 & 1; A.fc = p & 1;
}
static u8 adc(u8 a, u8 b) {
  int t = a + b + A.fc;
  A.fv = (~(a ^ b) & (a ^ t)) >> 7 & 1; A.fh = (a ^ b ^ t) >> 4 & 1; A.fc = t > 255;
  return nz((u8)t);
}
static void cmp(u8 a, u8 b) { int t = a - b; A.fc = t >= 0; nz((u8)t); }
// row 0..5 of the regular opcode grid
static u8 alu(int row, u8 a, u8 b) {
  switch (row) {
    case 0: return nz(a | b);
    case 1: return nz(a & b);
    case 2: return nz(a ^ b);
    case 3: cmp(a, b); return a;
    case 4: return adc(a, b);
    default: return adc(a, b ^ 0xff);
  }
}
static u8 shift(int row, u8 v) {
  u8 c = A.fc;
  switch (row) {
    case 0: A.fc = v >> 7; return nz(v << 1);
    case 1: A.fc = v >> 7; return nz(v << 1 | c);
    case 2: A.fc = v & 1; return nz(v >> 1);
    case 3: A.fc = v & 1; return nz(v >> 1 | c << 7);
    case 4: return nz(v - 1);
    default: return nz(v + 1);
  }
}

static PER_VIEW int s_extra;
static void branch(bool t) { s8 d = (s8)fetch(); if (t) { A.pc += d; s_extra = 2; } }

static u16 operand_address(int col, bool odd) {
  switch (col) {
    case 4: return dp(fetch() + (odd ? A.x : 0));
    case 5: return fetch16() + (odd ? A.x : 0);
    case 6: return odd ? (u16)(fetch16() + A.y) : dp(A.x);
    default: return odd ? (u16)(rdw_dp(fetch()) + A.y) : rdw_dp(fetch() + A.x);
  }
}

static int step(void) {
  u8 op = fetch();
  s_extra = 0;
  int row = op >> 5, col = op & 15;
  bool odd = op & 0x10;
  switch (col) {
    case 1: push16(A.pc); A.pc = rdw(0xffde - (op >> 4) * 2); break;
    case 2: { u16 a = dp(fetch()); u8 v = rd(a); wr(a, odd ? v & ~(1 << row) : v | 1 << row); break; }
    case 3: { u8 v = rd(dp(fetch())); branch((v >> row & 1) != odd); break; }
    case 4: case 5: case 6: case 7: {
      u16 a = operand_address(col, odd);
      if (row == 6) wr(a, A.a);
      else if (row == 7) A.a = nz(rd(a));
      else A.a = alu(row, A.a, rd(a));
      break;
    }
    default: switch (op) {
      case 0x00: break;
      case 0x10: branch(!A.fn); break;
      case 0x30: branch(A.fn); break;
      case 0x50: branch(!A.fv); break;
      case 0x70: branch(A.fv); break;
      case 0x90: branch(!A.fc); break;
      case 0xb0: branch(A.fc); break;
      case 0xd0: branch(!A.fz); break;
      case 0xf0: branch(A.fz); break;
      case 0x2f: branch(true); s_extra = 0; break;
      case 0x20: A.fp = 0; break;
      case 0x40: A.fp = 1; break;
      case 0x60: A.fc = 0; break;
      case 0x80: A.fc = 1; break;
      case 0xa0: A.fi = 1; break;
      case 0xc0: A.fi = 0; break;
      case 0xe0: A.fv = A.fh = 0; break;
      case 0xed: A.fc ^= 1; break;
      // column 8 / 9: immediates, dp-dp, (X),(Y)
      case 0x08: case 0x28: case 0x48: case 0x68: case 0x88: case 0xa8: A.a = alu(row, A.a, fetch()); break;
      case 0x18: case 0x38: case 0x58: case 0x78: case 0x98: case 0xb8: {
        u8 i = fetch(); u16 a = dp(fetch()); u8 r = alu(row, rd(a), i); if (row != 3) wr(a, r); break; }
      case 0x09: case 0x29: case 0x49: case 0x69: case 0x89: case 0xa9: {
        u8 s = rd(dp(fetch())); u16 a = dp(fetch()); u8 r = alu(row, rd(a), s); if (row != 3) wr(a, r); break; }
      case 0x19: case 0x39: case 0x59: case 0x79: case 0x99: case 0xb9: {
        u8 s = rd(dp(A.y)); u16 a = dp(A.x); u8 r = alu(row, rd(a), s); if (row != 3) wr(a, r); break; }
      case 0xc8: cmp(A.x, fetch()); break;
      case 0xd8: wr(dp(fetch()), A.x); break;
      case 0xe8: A.a = nz(fetch()); break;
      case 0xf8: A.x = nz(rd(dp(fetch()))); break;
      case 0xc9: wr(fetch16(), A.x); break;
      case 0xd9: wr(dp(fetch() + A.y), A.x); break;
      case 0xe9: A.x = nz(rd(fetch16())); break;
      case 0xf9: A.x = nz(rd(dp(fetch() + A.y))); break;
      // column A: bit and word operations
      case 0x0a: case 0x2a: case 0x4a: case 0x6a: case 0x8a: case 0xaa: case 0xca: case 0xea: {
        u16 m = fetch16(), a = m & 0x1fff; int b = m >> 13; u8 v = rd(a), t = v >> b & 1;
        switch (row) {
          case 0: A.fc |= t; break;
          case 1: A.fc |= !t; break;
          case 2: A.fc &= t; break;
          case 3: A.fc &= !t; break;
          case 4: A.fc ^= t; break;
          case 5: A.fc = t; break;
          case 6: wr(a, (v & ~(1 << b)) | A.fc << b); break;
          case 7: wr(a, v ^ 1 << b); break;
        }
        break;
      }
      case 0x1a: case 0x3a: {
        u8 o = fetch(); u16 v = rdw_dp(o) + (op == 0x1a ? -1 : 1);
        wr(dp(o), (u8)v); wr(dp(o + 1), v >> 8); A.fn = v >> 15; A.fz = v == 0; break; }
      case 0x5a: { int t = (A.y << 8 | A.a) - rdw_dp(fetch()); A.fc = t >= 0; A.fn = t >> 15 & 1; A.fz = (u16)t == 0; break; }
      case 0x7a: case 0x9a: {
        u16 v = rdw_dp(fetch()); A.fc = op == 0x9a; if (op == 0x9a) v = ~v;
        A.a = adc(A.a, (u8)v); A.y = adc(A.y, v >> 8); A.fz = !(A.a | A.y); break; }
      case 0xba: { u16 v = rdw_dp(fetch()); A.a = (u8)v; A.y = v >> 8; A.fn = v >> 15; A.fz = v == 0; break; }
      case 0xda: { u8 o = fetch(); wr(dp(o), A.a); wr(dp(o + 1), A.y); break; }
      case 0xfa: { u8 v = rd(dp(fetch())); wr(dp(fetch()), v); break; }
      // column B / C: read-modify-write and Y moves
      case 0x0b: case 0x2b: case 0x4b: case 0x6b: case 0x8b: case 0xab: { u16 a = dp(fetch()); wr(a, shift(row, rd(a))); break; }
      case 0x1b: case 0x3b: case 0x5b: case 0x7b: case 0x9b: case 0xbb: { u16 a = dp(fetch() + A.x); wr(a, shift(row, rd(a))); break; }
      case 0x0c: case 0x2c: case 0x4c: case 0x6c: case 0x8c: case 0xac: { u16 a = fetch16(); wr(a, shift(row, rd(a))); break; }
      case 0x1c: case 0x3c: case 0x5c: case 0x7c: case 0x9c: case 0xbc: A.a = shift(row, A.a); break;
      case 0xcb: wr(dp(fetch()), A.y); break;
      case 0xdb: wr(dp(fetch() + A.x), A.y); break;
      case 0xeb: A.y = nz(rd(dp(fetch()))); break;
      case 0xfb: A.y = nz(rd(dp(fetch() + A.x))); break;
      case 0xcc: wr(fetch16(), A.y); break;
      case 0xec: A.y = nz(rd(fetch16())); break;
      case 0xdc: nz(--A.y); break;
      case 0xfc: nz(++A.y); break;
      case 0x1d: nz(--A.x); break;
      case 0x3d: nz(++A.x); break;
      case 0x0d: push(psw()); break;
      case 0x2d: push(A.a); break;
      case 0x4d: push(A.x); break;
      case 0x6d: push(A.y); break;
      case 0x8e: set_psw(pop()); break;
      case 0xae: A.a = pop(); break;
      case 0xce: A.x = pop(); break;
      case 0xee: A.y = pop(); break;
      case 0x5d: A.x = nz(A.a); break;
      case 0x7d: A.a = nz(A.x); break;
      case 0xdd: A.a = nz(A.y); break;
      case 0xfd: A.y = nz(A.a); break;
      case 0x9d: A.x = nz(A.sp); break;
      case 0xbd: A.sp = A.x; break;
      case 0x8d: A.y = nz(fetch()); break;
      case 0xcd: A.x = nz(fetch()); break;
      case 0xad: cmp(A.y, fetch()); break;
      case 0x1e: cmp(A.x, rd(fetch16())); break;
      case 0x3e: cmp(A.x, rd(dp(fetch()))); break;
      case 0x5e: cmp(A.y, rd(fetch16())); break;
      case 0x7e: cmp(A.y, rd(dp(fetch()))); break;
      case 0x0e: case 0x4e: { u16 a = fetch16(); u8 v = rd(a); nz(A.a - v); wr(a, op == 0x0e ? v | A.a : v & ~A.a); break; }
      case 0x2e: { u8 v = rd(dp(fetch())); branch(A.a != v); break; }
      case 0xde: { u8 v = rd(dp(fetch() + A.x)); branch(A.a != v); break; }
      case 0x6e: { u16 a = dp(fetch()); u8 v = rd(a) - 1; wr(a, v); branch(v != 0); break; }
      case 0xfe: A.y--; branch(A.y != 0); break;
      case 0x9e: { // DIV YA,X
        u32 ya = A.y << 8 | A.a; u8 x = A.x;
        A.fv = A.y >= x; A.fh = (A.y & 15) >= (x & 15);
        if (A.y < (x << 1)) { A.a = ya / x; A.y = ya % x; }
        else { A.a = 255 - (ya - (x << 9)) / (256 - x); A.y = x + (ya - (x << 9)) % (256 - x); }
        nz(A.a); break; }
      case 0xcf: { u16 r = A.y * A.a; A.a = (u8)r; A.y = nz(r >> 8); break; }
      case 0x9f: A.a = nz(A.a >> 4 | A.a << 4); break;
      case 0xdf: if (A.fc || A.a > 0x99) { A.a += 0x60; A.fc = 1; } if (A.fh || (A.a & 15) > 9) A.a += 6; nz(A.a); break;
      case 0xbe: if (!A.fc || A.a > 0x99) { A.a -= 0x60; A.fc = 0; } if (!A.fh || (A.a & 15) > 9) A.a -= 6; nz(A.a); break;
      case 0x0f: push16(A.pc); push(psw()); A.fb = 1; A.fi = 0; A.pc = rdw(0xffde); break;
      case 0x1f: A.pc = rdw(fetch16() + A.x); break;
      case 0x3f: { u16 t = fetch16(); push16(A.pc); A.pc = t; break; }
      case 0x4f: { u8 t = fetch(); push16(A.pc); A.pc = 0xff00 | t; break; }
      case 0x5f: A.pc = fetch16(); break;
      case 0x6f: A.pc = pop16(); break;
      case 0x7f: set_psw(pop()); A.pc = pop16(); break;
      case 0x8f: { u8 v = fetch(); wr(dp(fetch()), v); break; }
      case 0xaf: wr(dp(A.x++), A.a); break;
      case 0xbf: A.a = nz(rd(dp(A.x++))); break;
      case 0xef: case 0xff: A.halted = true; break;
    }
  }
  return k_cycles[op] + s_extra;
}

static void timers(int cycles) {
  for (int i = 0; i < 3; i++) {
    int period = i == 2 ? 16 : 128;
    A.timer[i].div += cycles;
    while (A.timer[i].div >= period) {
      A.timer[i].div -= period;
      if (A.timer[i].on && ++A.timer[i].stage == A.timer[i].target) {
        A.timer[i].stage = 0;
        A.timer[i].out = (A.timer[i].out + 1) & 15;
      }
    }
  }
}

void apu_sync(void) {
  u64 target = g.clk * SPC_HZ / (g_pal ? 21281370 : 21477272);
  while (A.cycles < target) {
    int n = A.halted ? 32 : step();
    A.cycles += n;
    timers(n);
    while (A.cycles >= A.dsp_next) { dsp_sample(); A.dsp_next += 32; }
  }
}

u8 apu_read(u8 p) { apu_sync(); return A.out[p]; }
void apu_write(u8 p, u8 v) {
  apu_sync();
  if (p == 0 && v != A.in[0]) music_command(v);
  A.in[p] = v;
}

void apu_reset(void) {
  memset(&A, 0, sizeof A);
  A.rom_enabled = true;
  A.pc = 0xffc0;
  A.sp = 0xef;
  A.fz = 1;
  A.dsp_next = 32;
  dsp_reset();
}
