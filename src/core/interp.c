// Fallback interpreter: executes whatever the recompiler did not cover
// (boot code in emulation mode, resumes in the middle of a block, unknown code).
#include "cpu_ops.h"
#include "party.h"

void adc_decimal(u16 v, bool m) {
  int digits = m ? 2 : 4, c = g.fc, r = 0, a = m ? (g.a & 0xff) : g.a, top = digits * 4 - 1;
  for (int i = 0; i < digits; i++) {
    int s = i * 4, t = (a >> s & 15) + (v >> s & 15) + c;
    if (i == digits - 1) g.fv = (~(a ^ v) & (a ^ (r | t << s))) >> top & 1;
    c = t > 9;
    if (c) t += 6;
    r |= (t & 15) << s;
  }
  g.fc = c; set_a((u16)r, m); nz((u16)r, m);
}
void sbc_decimal(u16 v, bool m) {
  int digits = m ? 2 : 4, c = g.fc, r = 0, a = m ? (g.a & 0xff) : g.a, top = digits * 4 - 1;
  v ^= m ? 0xff : 0xffff;
  for (int i = 0; i < digits; i++) {
    int s = i * 4, t = (a >> s & 15) + (v >> s & 15) + c;
    if (i == digits - 1) g.fv = (~(a ^ v) & (a ^ (r | t << s))) >> top & 1;
    c = t > 15;
    if (!c) t -= 6;
    r |= (t & 15) << s;
  }
  g.fc = c; set_a((u16)r, m); nz((u16)r, m);
}

INLINE u8 fetch(void) { return rd8((u32)g.pb << 16 | g.pc++); }
INLINE u32 fetch16(void) { u32 l = fetch(); return l | (u32)fetch() << 8; }
INLINE u32 fetch24(void) { u32 l = fetch16(); return l | (u32)fetch() << 16; }

void cpu_interrupt(u16 vector) {
  IO(); IO();
  if (!g.e) push8(g.pb);
  push16(g.pc);
  push8(g.e ? (get_p() & ~0x10) : get_p());
  g.pb = 0; g.fd = 0; g.fi = 1;
  g.pc = rd16(vector, true);
}

static void branch(bool taken) {
  s8 d = (s8)fetch();
  if (taken) { IO(); g.pc += d; }
}

#define I8 fetch()
#define IM (g.fm ? fetch() : fetch16())
#define IX (g.fx ? fetch() : fetch16())
#define F8(c, f) case c: { u32 o = fetch(); f(o, g.fm, g.fx); break; }
#define F16(c, f) case c: { u32 o = fetch16(); f(o, g.fm, g.fx); break; }
#define F24(c, f) case c: { u32 o = fetch24(); f(o, g.fm, g.fx); break; }
#define FM(c, f) case c: { u32 o = IM; f(o, g.fm, g.fx); break; }
#define FX(c, f) case c: { u32 o = IX; f(o, g.fm, g.fx); break; }
#define F0(c, f) case c: f(0, g.fm, g.fx); break;
#define ALU_ROW(b, OP) \
  F8(b + 0x01, OP##_inx) F8(b + 0x03, OP##_sr) F8(b + 0x05, OP##_dp) F8(b + 0x07, OP##_inl) \
  F16(b + 0x0d, OP##_abs) F24(b + 0x0f, OP##_lng) F8(b + 0x11, OP##_iny) F8(b + 0x12, OP##_ind) \
  F8(b + 0x13, OP##_siy) F8(b + 0x15, OP##_dpx) F8(b + 0x17, OP##_ily) F16(b + 0x19, OP##_aby) \
  F16(b + 0x1d, OP##_abx) F24(b + 0x1f, OP##_lnx)
#define RMW_ROW(b, OP) F8(b + 0x06, OP##_dp) F16(b + 0x0e, OP##_abs) F8(b + 0x16, OP##_dpx) F16(b + 0x1e, OP##_abx)

static void exec_one(void) {
  switch (fetch()) {
    ALU_ROW(0x00, ORA) ALU_ROW(0x20, AND) ALU_ROW(0x40, EOR) ALU_ROW(0x60, ADC)
    ALU_ROW(0x80, STA) ALU_ROW(0xa0, LDA) ALU_ROW(0xc0, CMP) ALU_ROW(0xe0, SBC)
    FM(0x09, ORA_imm) FM(0x29, AND_imm) FM(0x49, EOR_imm) FM(0x69, ADC_imm)
    FM(0x89, BIT_imm) FM(0xa9, LDA_imm) FM(0xc9, CMP_imm) FM(0xe9, SBC_imm)
    RMW_ROW(0x00, ASL) RMW_ROW(0x20, ROL) RMW_ROW(0x40, LSR) RMW_ROW(0x60, ROR) RMW_ROW(0xc0, DEC) RMW_ROW(0xe0, INC)
    F0(0x0a, ASL_acc) F0(0x2a, ROL_acc) F0(0x4a, LSR_acc) F0(0x6a, ROR_acc) F0(0x1a, INC_acc) F0(0x3a, DEC_acc)
    F8(0x04, TSB_dp) F16(0x0c, TSB_abs) F8(0x14, TRB_dp) F16(0x1c, TRB_abs)
    F8(0x24, BIT_dp) F16(0x2c, BIT_abs) F8(0x34, BIT_dpx) F16(0x3c, BIT_abx)
    F8(0x64, STZ_dp) F8(0x74, STZ_dpx) F16(0x9c, STZ_abs) F16(0x9e, STZ_abx)
    F8(0x84, STY_dp) F16(0x8c, STY_abs) F8(0x94, STY_dpx) F8(0x86, STX_dp) F16(0x8e, STX_abs) F8(0x96, STX_dpy)
    FX(0xa0, LDY_imm) F8(0xa4, LDY_dp) F16(0xac, LDY_abs) F8(0xb4, LDY_dpx) F16(0xbc, LDY_abx)
    FX(0xa2, LDX_imm) F8(0xa6, LDX_dp) F16(0xae, LDX_abs) F8(0xb6, LDX_dpy) F16(0xbe, LDX_aby)
    FX(0xc0, CPY_imm) F8(0xc4, CPY_dp) F16(0xcc, CPY_abs) FX(0xe0, CPX_imm) F8(0xe4, CPX_dp) F16(0xec, CPX_abs)
    F0(0x18, CLC) F0(0x38, SEC) F0(0x58, CLI) F0(0x78, SEI) F0(0xb8, CLV) F0(0xd8, CLD) F0(0xf8, SED)
    F0(0x88, DEY) F0(0xc8, INY) F0(0xca, DEX) F0(0xe8, INX) F0(0xea, NOP) F0(0xeb, XBA) F0(0xfb, XCE)
    F0(0x8a, TXA) F0(0x98, TYA) F0(0x9a, TXS) F0(0x9b, TXY) F0(0xa8, TAY) F0(0xaa, TAX) F0(0xba, TSX) F0(0xbb, TYX)
    F0(0x1b, TCS) F0(0x3b, TSC) F0(0x5b, TCD) F0(0x7b, TDC)
    F0(0x08, PHP) F0(0x28, PLP) F0(0x48, PHA) F0(0x68, PLA) F0(0xda, PHX) F0(0xfa, PLX) F0(0x5a, PHY) F0(0x7a, PLY)
    F0(0x8b, PHB) F0(0xab, PLB) F0(0x0b, PHD) F0(0x2b, PLD) F0(0x4b, PHK)
    F16(0xf4, PEA_abs) F8(0xd4, PEI_dp)
    case 0x62: { u32 d = fetch16(); PER_imm((u16)(g.pc + d), 0, 0); break; }
    F8(0xc2, REP_imm) F8(0xe2, SEP_imm) F8(0x42, WDM_imm) F0(0xcb, WAI) F0(0xdb, STP)
    case 0x10: branch(!g.fn); break;
    case 0x30: branch(g.fn); break;
    case 0x50: branch(!g.fv); break;
    case 0x70: branch(g.fv); break;
    case 0x80: branch(true); break;
    case 0x90: branch(!g.fc); break;
    case 0xb0: branch(g.fc); break;
    case 0xd0: branch(g.z != 0); break;
    case 0xf0: branch(g.z == 0); break;
    case 0x82: { u32 d = fetch16(); IO(); g.pc += d; break; }
    case 0x4c: g.pc = fetch16(); break;
    case 0x5c: { u32 t = fetch24(); g.pc = (u16)t; g.pb = t >> 16; break; }
    case 0x6c: g.pc = rd16(fetch16(), true); break;
    case 0x7c: { u32 t = fetch16(); IO(); g.pc = rd16((u32)g.pb << 16 | (u16)(t + g.x), false); break; }
    case 0xdc: { u32 t = rd24(fetch16()); g.pc = (u16)t; g.pb = t >> 16; break; }
    case 0x20: { u32 t = fetch16(); IO(); push16(g.pc - 1); g.pc = t; break; }
    case 0xfc: { u32 t = fetch16(); IO(); push16(g.pc - 1); g.pc = rd16((u32)g.pb << 16 | (u16)(t + g.x), false); break; }
    case 0x22: { u32 t = fetch24(); IO(); push8(g.pb); push16(g.pc - 1); g.pc = (u16)t; g.pb = t >> 16; break; }
    case 0x60: IO(); IO(); g.pc = pull16() + 1; IO(); break;
    case 0x6b: IO(); IO(); g.pc = pull16() + 1; g.pb = pull8(); break;
    case 0x40: IO(); IO(); set_p(pull8()); g.pc = pull16(); if (!g.e) g.pb = pull8(); break;
    case 0x00: fetch(); if (!g.e) push8(g.pb); push16(g.pc); push8(get_p()); g.pb = 0; g.fi = 1; g.fd = 0;
      g.pc = rd16(g.e ? 0xfffe : 0xffe6, true); break;
    case 0x02: fetch(); if (!g.e) push8(g.pb); push16(g.pc); push8(get_p()); g.pb = 0; g.fi = 1; g.fd = 0;
      g.pc = rd16(g.e ? 0xfff4 : 0xffe4, true); break;
    case 0x54: { u32 o = fetch16(); block_move(o, 1, g.fx); if (g.a != 0xffff) g.pc -= 3; break; }
    case 0x44: { u32 o = fetch16(); block_move(o, -1, g.fx); if (g.a != 0xffff) g.pc -= 3; break; }
  }
}

void interp_step(void) {
  if (g_coverage && !g.e) g_coverage[(u32)g.pb << 16 | g.pc] |= 1 << (g.fm << 1 | g.fx);
  if (UNLIKELY(g_party | g_party_menu) && party_hook((u32)g.pb << 16 | g.pc)) {
    if ((g.clk >= g.next_ev) | g.int_poll) snes_sync(g.pc);
    return;
  }
  exec_one();
  g_interp_steps++;
  if ((g.clk >= g.next_ev) | g.int_poll) snes_sync(g.pc);
}
