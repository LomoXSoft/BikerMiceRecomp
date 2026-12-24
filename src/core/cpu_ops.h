// 65816 instruction semantics. Shared by the generated code (constant operands,
// constant register widths) and by the fallback interpreter, so both paths have
// identical behaviour and identical timing.
//
// Every instruction is a function (operand, m, x) where m/x are the 8-bit flags.
#pragma once
#include "snes.h"

INLINE void IO(void) { g.clk += 6; }

// Timed bus accesses. Out of line: they appear in nearly every translated
// instruction, and inlining them makes the generated code explode in size.
u8 rd8(u32 a);
void wr8(u32 a, u8 v);
// "b0" addresses stay inside bank 0 when the second byte wraps.
INLINE u32 next_addr(u32 a, bool b0) { return b0 ? ((a + 1) & 0xffff) : ((a + 1) & 0xffffff); }
static inline u16 rd16(u32 a, bool b0) { u16 l = rd8(a); return l | rd8(next_addr(a, b0)) << 8; }
static inline void wr16(u32 a, u16 v, bool b0) { wr8(a, (u8)v); wr8(next_addr(a, b0), v >> 8); }
static inline u32 rd24(u32 a) { u32 v = rd16(a, true); return v | (u32)rd8((a + 2) & 0xffff) << 16; }

static inline void push8(u8 v) { wr8(g.s, v); g.s--; if (g.e) g.s = 0x100 | (g.s & 0xff); }
static inline u8 pull8(void) { g.s++; if (g.e) g.s = 0x100 | (g.s & 0xff); return rd8(g.s); }
static inline void push16(u16 v) { push8(v >> 8); push8((u8)v); }
static inline u16 pull16(void) { u16 l = pull8(); return l | pull8() << 8; }

INLINE void nz8(u8 v) { g.z = v; g.fn = v >> 7; }
INLINE void nz16(u16 v) { g.z = v; g.fn = v >> 15; }
INLINE void nz(u16 v, bool w8) { if (w8) nz8((u8)v); else nz16(v); }

static inline u8 get_p(void) {
  return g.fn << 7 | g.fv << 6 | g.fm << 5 | g.fx << 4 | g.fd << 3 | g.fi << 2 | (g.z == 0) << 1 | g.fc;
}
static inline void set_p(u8 p) {
  g.fn = p >> 7; g.fv = p >> 6 & 1; g.fd = p >> 3 & 1; g.fi = p >> 2 & 1; g.z = !(p >> 1 & 1); g.fc = p & 1;
  g.fm = g.e | (p >> 5 & 1); g.fx = g.e | (p >> 4 & 1);
  if (g.fx) { g.x &= 0xff; g.y &= 0xff; }
}

// ---- effective addresses -------------------------------------------------
INLINE void dl(void) { if (g.d & 0xff) IO(); }
INLINE u32 bank_data(void) { return (u32)g.db << 16; }
INLINE void index_penalty(u32 base, u32 ea, bool x, bool write) {
  if (write || !x || ((base ^ ea) & 0xff00)) IO();
}
#define EA(name) INLINE u32 ea_##name(u32 o, int x, bool w)
#define UNUSED_EA (void)x, (void)w
EA(dp)  { UNUSED_EA; dl(); return (u16)(g.d + o); }
EA(dpx) { UNUSED_EA; dl(); IO(); return g.e && !(g.d & 0xff) ? (g.d | ((o + g.x) & 0xff)) : (u16)(g.d + o + g.x); }
EA(dpy) { UNUSED_EA; dl(); IO(); return g.e && !(g.d & 0xff) ? (g.d | ((o + g.y) & 0xff)) : (u16)(g.d + o + g.y); }
EA(abs) { UNUSED_EA; return bank_data() | o; }
EA(abx) { u32 b = bank_data() | o, a = (b + g.x) & 0xffffff; index_penalty(b, a, x, w); return a; }
EA(aby) { u32 b = bank_data() | o, a = (b + g.y) & 0xffffff; index_penalty(b, a, x, w); return a; }
EA(lng) { UNUSED_EA; return o; }
EA(lnx) { UNUSED_EA; return (o + g.x) & 0xffffff; }
EA(ind) { UNUSED_EA; dl(); return bank_data() | rd16((u16)(g.d + o), true); }
EA(inl) { UNUSED_EA; dl(); return rd24((u16)(g.d + o)); }
EA(inx) { u32 p = ea_dpx(o, x, w); return bank_data() | rd16(p, true); }
EA(iny) { dl(); u32 b = bank_data() | rd16((u16)(g.d + o), true), a = (b + g.y) & 0xffffff; index_penalty(b, a, x, w); return a; }
EA(ily) { UNUSED_EA; dl(); return (rd24((u16)(g.d + o)) + g.y) & 0xffffff; }
EA(sr)  { UNUSED_EA; IO(); return (u16)(g.s + o); }
EA(siy) { UNUSED_EA; IO(); u32 b = bank_data() | rd16((u16)(g.s + o), true); IO(); return (b + g.y) & 0xffffff; }
#undef EA
#define B0_dp 1
#define B0_dpx 1
#define B0_dpy 1
#define B0_sr 1
#define B0_abs 0
#define B0_abx 0
#define B0_aby 0
#define B0_lng 0
#define B0_lnx 0
#define B0_ind 0
#define B0_inl 0
#define B0_inx 0
#define B0_iny 0
#define B0_ily 0
#define B0_siy 0

// ---- ALU -----------------------------------------------------------------
INLINE void set_a(u16 v, bool m) { if (m) g.a = (g.a & 0xff00) | (v & 0xff); else g.a = v; }
INLINE void alu_LDA(u16 v, bool m) { set_a(v, m); nz(v, m); }
INLINE void alu_ORA(u16 v, bool m) { v |= g.a; set_a(v, m); nz(v, m); }
INLINE void alu_AND(u16 v, bool m) { v &= g.a; set_a(v, m); nz(v, m); }
INLINE void alu_EOR(u16 v, bool m) { v ^= g.a; set_a(v, m); nz(v, m); }
INLINE void compare(u16 r, u16 v, bool w8) {
  if (w8) { int t = (r & 0xff) - (v & 0xff); g.fc = t >= 0; nz8((u8)t); }
  else { int t = r - v; g.fc = t >= 0; nz16((u16)t); }
}
INLINE void alu_CMP(u16 v, bool m) { compare(g.a, v, m); }
void adc_decimal(u16 v, bool m);
void sbc_decimal(u16 v, bool m);
INLINE void add_binary(u16 v, bool m) {
  if (m) {
    u32 a = g.a & 0xff, t = a + v + g.fc;
    g.fv = (~(a ^ v) & (a ^ t)) >> 7 & 1; g.fc = t >> 8; set_a((u16)t, true); nz8((u8)t);
  } else {
    u32 a = g.a, t = a + v + g.fc;
    g.fv = (~(a ^ v) & (a ^ t)) >> 15 & 1; g.fc = t >> 16; g.a = (u16)t; nz16((u16)t);
  }
}
INLINE void alu_ADC(u16 v, bool m) { if (UNLIKELY(g.fd)) adc_decimal(v, m); else add_binary(v, m); }
INLINE void alu_SBC(u16 v, bool m) {
  if (UNLIKELY(g.fd)) sbc_decimal(v, m); else add_binary(m ? (v ^ 0xff) : (v ^ 0xffff), m);
}
INLINE void alu_BIT(u16 v, bool m) {
  if (m) { g.fn = v >> 7 & 1; g.fv = v >> 6 & 1; g.z = v & g.a & 0xff; }
  else { g.fn = v >> 15; g.fv = v >> 14 & 1; g.z = v & g.a; }
}
INLINE void alu_LDX(u16 v, bool x) { g.x = v; nz(v, x); }
INLINE void alu_LDY(u16 v, bool x) { g.y = v; nz(v, x); }
INLINE void alu_CPX(u16 v, bool x) { compare(g.x, v, x); }
INLINE void alu_CPY(u16 v, bool x) { compare(g.y, v, x); }

#define OPFN(name) INLINE void name(u32 o, int m, int x)
#define UNUSED_OP (void)o, (void)m, (void)x
#define READ_OP(OP, MODE, W) OPFN(OP##_##MODE) { (void)m; (void)x; \
  u32 a = ea_##MODE(o, x, false); alu_##OP((W) ? rd8(a) : rd16(a, B0_##MODE), W); }
#define IMM_OP(OP, W) OPFN(OP##_imm) { UNUSED_OP; alu_##OP((u16)o, W); }
#define WRITE_OP(OP, MODE, W, SRC) OPFN(OP##_##MODE) { (void)m; (void)x; \
  u32 a = ea_##MODE(o, x, true); if (W) wr8(a, (u8)(SRC)); else wr16(a, SRC, B0_##MODE); }

#define ALL_MODES(F, OP, ...) F(OP, dp, __VA_ARGS__) F(OP, dpx, __VA_ARGS__) F(OP, abs, __VA_ARGS__) \
  F(OP, abx, __VA_ARGS__) F(OP, aby, __VA_ARGS__) F(OP, lng, __VA_ARGS__) F(OP, lnx, __VA_ARGS__) \
  F(OP, ind, __VA_ARGS__) F(OP, inl, __VA_ARGS__) F(OP, inx, __VA_ARGS__) F(OP, iny, __VA_ARGS__) \
  F(OP, ily, __VA_ARGS__) F(OP, sr, __VA_ARGS__) F(OP, siy, __VA_ARGS__)
#define ALU_GROUP(OP) ALL_MODES(READ_OP, OP, m) IMM_OP(OP, m)
ALU_GROUP(ORA) ALU_GROUP(AND) ALU_GROUP(EOR) ALU_GROUP(ADC) ALU_GROUP(LDA) ALU_GROUP(CMP) ALU_GROUP(SBC)
ALL_MODES(WRITE_OP, STA, m, g.a)
READ_OP(BIT, dp, m) READ_OP(BIT, dpx, m) READ_OP(BIT, abs, m) READ_OP(BIT, abx, m)
OPFN(BIT_imm) { UNUSED_OP; g.z = o & g.a & (m ? 0xff : 0xffff); }
IMM_OP(LDX, x) READ_OP(LDX, dp, x) READ_OP(LDX, dpy, x) READ_OP(LDX, abs, x) READ_OP(LDX, aby, x)
IMM_OP(LDY, x) READ_OP(LDY, dp, x) READ_OP(LDY, dpx, x) READ_OP(LDY, abs, x) READ_OP(LDY, abx, x)
IMM_OP(CPX, x) READ_OP(CPX, dp, x) READ_OP(CPX, abs, x)
IMM_OP(CPY, x) READ_OP(CPY, dp, x) READ_OP(CPY, abs, x)
WRITE_OP(STX, dp, x, g.x) WRITE_OP(STX, dpy, x, g.x) WRITE_OP(STX, abs, x, g.x)
WRITE_OP(STY, dp, x, g.y) WRITE_OP(STY, dpx, x, g.y) WRITE_OP(STY, abs, x, g.y)
WRITE_OP(STZ, dp, m, 0) WRITE_OP(STZ, dpx, m, 0) WRITE_OP(STZ, abs, m, 0) WRITE_OP(STZ, abx, m, 0)

// ---- read-modify-write ---------------------------------------------------
INLINE u16 rmw_ASL(u16 v, bool w) { g.fc = v >> (w ? 7 : 15) & 1; v <<= 1; if (w) v &= 0xff; nz(v, w); return v; }
INLINE u16 rmw_LSR(u16 v, bool w) { g.fc = v & 1; v >>= 1; nz(v, w); return v; }
INLINE u16 rmw_ROL(u16 v, bool w) { u8 c = g.fc; g.fc = v >> (w ? 7 : 15) & 1; v = v << 1 | c; if (w) v &= 0xff; nz(v, w); return v; }
INLINE u16 rmw_ROR(u16 v, bool w) { u8 c = g.fc; g.fc = v & 1; v = v >> 1 | c << (w ? 7 : 15); nz(v, w); return v; }
INLINE u16 rmw_INC(u16 v, bool w) { v++; if (w) v &= 0xff; nz(v, w); return v; }
INLINE u16 rmw_DEC(u16 v, bool w) { v--; if (w) v &= 0xff; nz(v, w); return v; }
INLINE u16 rmw_TSB(u16 v, bool w) { u16 a = w ? (g.a & 0xff) : g.a; g.z = v & a; return v | a; }
INLINE u16 rmw_TRB(u16 v, bool w) { u16 a = w ? (g.a & 0xff) : g.a; g.z = v & a; return v & ~a; }
#define RMW_OP(OP, MODE) OPFN(OP##_##MODE) { (void)m; (void)x; u32 a = ea_##MODE(o, x, true); \
  if (m) { u8 v = rd8(a); IO(); wr8(a, (u8)rmw_##OP(v, true)); } \
  else { u16 v = rd16(a, B0_##MODE); IO(); v = rmw_##OP(v, false); wr8(next_addr(a, B0_##MODE), v >> 8); wr8(a, (u8)v); } }
#define RMW_GROUP(OP) RMW_OP(OP, dp) RMW_OP(OP, dpx) RMW_OP(OP, abs) RMW_OP(OP, abx) \
  OPFN(OP##_acc) { UNUSED_OP; IO(); set_a(rmw_##OP(m ? (g.a & 0xff) : g.a, m), m); }
RMW_GROUP(ASL) RMW_GROUP(LSR) RMW_GROUP(ROL) RMW_GROUP(ROR) RMW_GROUP(INC) RMW_GROUP(DEC)
RMW_OP(TSB, dp) RMW_OP(TSB, abs) RMW_OP(TRB, dp) RMW_OP(TRB, abs)

// ---- implied -------------------------------------------------------------
#define IMPL(name, ...) OPFN(name) { UNUSED_OP; IO(); __VA_ARGS__ }
#define SETIDX(R, V) { u16 t = (V); if (x) t &= 0xff; g.R = t; nz(t, x); }
IMPL(INX, SETIDX(x, g.x + 1)) IMPL(INY, SETIDX(y, g.y + 1)) IMPL(DEX, SETIDX(x, g.x - 1)) IMPL(DEY, SETIDX(y, g.y - 1))
IMPL(TAX, SETIDX(x, g.a)) IMPL(TAY, SETIDX(y, g.a)) IMPL(TSX, SETIDX(x, g.s)) IMPL(TXY, SETIDX(y, g.x)) IMPL(TYX, SETIDX(x, g.y))
IMPL(TXA, alu_LDA(m ? (g.x & 0xff) : g.x, m);) IMPL(TYA, alu_LDA(m ? (g.y & 0xff) : g.y, m);)
IMPL(TXS, g.s = g.e ? (0x100 | (g.x & 0xff)) : g.x;)
IMPL(TCS, g.s = g.e ? (0x100 | (g.a & 0xff)) : g.a;)
IMPL(TSC, g.a = g.s; nz16(g.a);) IMPL(TCD, g.d = g.a; nz16(g.d);) IMPL(TDC, g.a = g.d; nz16(g.a);)
IMPL(CLC, g.fc = 0;) IMPL(SEC, g.fc = 1;) IMPL(CLI, g.fi = 0;) IMPL(SEI, g.fi = 1;)
IMPL(CLD, g.fd = 0;) IMPL(SED, g.fd = 1;) IMPL(CLV, g.fv = 0;) IMPL(NOP, )
IMPL(XBA, IO(); g.a = (u16)(g.a << 8 | g.a >> 8); nz8((u8)g.a);)
IMPL(XCE, u8 t = g.fc; g.fc = g.e; g.e = t;
  if (g.e) { g.fm = g.fx = 1; g.x &= 0xff; g.y &= 0xff; g.s = 0x100 | (g.s & 0xff); })
OPFN(WDM_imm) { UNUSED_OP; }
OPFN(REP_imm) { UNUSED_OP; IO(); set_p(get_p() & ~o); }
OPFN(SEP_imm) { UNUSED_OP; IO(); set_p(get_p() | o); }
IMPL(WAI, IO(); g.waiting = true;) IMPL(STP, g.stopped = true;)

// ---- stack ---------------------------------------------------------------
OPFN(PHA) { UNUSED_OP; IO(); if (m) push8((u8)g.a); else push16(g.a); }
OPFN(PHX) { UNUSED_OP; IO(); if (x) push8((u8)g.x); else push16(g.x); }
OPFN(PHY) { UNUSED_OP; IO(); if (x) push8((u8)g.y); else push16(g.y); }
OPFN(PLA) { UNUSED_OP; IO(); IO(); alu_LDA(m ? pull8() : pull16(), m); }
OPFN(PLX) { UNUSED_OP; IO(); IO(); alu_LDX(x ? pull8() : pull16(), x); }
OPFN(PLY) { UNUSED_OP; IO(); IO(); alu_LDY(x ? pull8() : pull16(), x); }
OPFN(PHP) { UNUSED_OP; IO(); push8(get_p()); }
OPFN(PLP) { UNUSED_OP; IO(); IO(); set_p(pull8()); }
OPFN(PHB) { UNUSED_OP; IO(); push8(g.db); }
OPFN(PLB) { UNUSED_OP; IO(); IO(); g.db = pull8(); nz8(g.db); }
OPFN(PHD) { UNUSED_OP; IO(); push16(g.d); }
OPFN(PLD) { UNUSED_OP; IO(); IO(); g.d = pull16(); nz16(g.d); }
OPFN(PHK) { UNUSED_OP; IO(); push8(g.pb); }
OPFN(PEA_abs) { UNUSED_OP; push16((u16)o); }
OPFN(PEI_dp) { UNUSED_OP; dl(); push16(rd16((u16)(g.d + o), true)); }
OPFN(PER_imm) { UNUSED_OP; IO(); push16((u16)o); } // operand already resolved to an address

// One byte of MVN/MVP; the instruction repeats until A underflows.
INLINE void block_move(u32 o, int step, bool x8) {
  u8 dst = o & 0xff, src = o >> 8 & 0xff;
  g.db = dst;
  wr8((u32)dst << 16 | g.y, rd8((u32)src << 16 | g.x));
  IO(); IO();
  g.x += step; g.y += step;
  if (x8) { g.x &= 0xff; g.y &= 0xff; }
  g.a--;
}

// ---- helpers for generated code -------------------------------------------
// Time for fetching n instruction bytes; the last one stays on the data bus.
INLINE void FETCH_FAST(u32 n, u8 last) { g.clk += n * g.rom_speed; g.mdr = last; }
INLINE void FETCH_SLOW(u32 n, u8 last) { g.clk += n * 8; g.mdr = last; }
#define SYNC(next_pc) do { if (UNLIKELY((g.clk >= g.next_ev) | g.int_poll) && snes_sync(next_pc)) return; } while (0)
