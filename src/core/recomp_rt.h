// Control-flow primitives used by the generated code. Each of them leaves the
// C function; the dispatcher continues at g.pb:g.pc.
#pragma once
#include "cpu_ops.h"

#define LEAVE(target) do { g.pc = (target); TAIL_SYNC(); return; } while (0)
#define LEAVE_SYNCED(target) do { g.pc = (target); return; } while (0) // SYNC already done
#define TAIL_SYNC() do { if (UNLIKELY((g.clk >= g.next_ev) | g.int_poll)) snes_sync(g.pc); } while (0)

#define JML(t) do { g.pb = (t) >> 16; LEAVE((u16)(t)); } while (0)
#define JSR(t, ret) do { IO(); push16(ret); LEAVE((u16)(t)); } while (0)
#define JSL(t, ret) do { IO(); push8(g.pb); push16(ret); g.pb = (t) >> 16; LEAVE((u16)(t)); } while (0)
#define JMP_ind(o) LEAVE(rd16(o, true))
#define JMP_iax(o) do { IO(); LEAVE(rd16((u32)g.pb << 16 | (u16)((o) + g.x), false)); } while (0)
#define JSR_iax(o, ret) do { IO(); push16(ret); LEAVE(rd16((u32)g.pb << 16 | (u16)((o) + g.x), false)); } while (0)
#define JML_ind(o) do { u32 t_ = rd24(o); g.pb = t_ >> 16; LEAVE((u16)t_); } while (0)
#define RTS() do { IO(); IO(); u16 t_ = pull16() + 1; IO(); LEAVE(t_); } while (0)
#define RTL() do { IO(); IO(); u16 t_ = pull16() + 1; g.pb = pull8(); LEAVE(t_); } while (0)
#define RTI() do { IO(); IO(); set_p(pull8()); u16 t_ = pull16(); g.pb = pull8(); LEAVE(t_); } while (0)

// Before an instruction config/*.hooks lists: the party may look at the machine, change it, or go on elsewhere.
extern PER_VIEW int g_party;
extern int g_party_menu;
bool party_hook(u32 pc);
#define HOOK(at) do { if (UNLIKELY(g_party | g_party_menu) && party_hook(at)) LEAVE(g.pc); } while (0)

// Operands listed in config/*.live are patched at run time by the enhancements.
INLINE u8 live8(u32 a) { return g_rom[((a >> 16 & 0x7f) << 15 | (a & 0x7fff)) & g_rom_mask]; }
INLINE u16 live16(u32 a) { return live8(a) | live8(a + 1) << 8; }
