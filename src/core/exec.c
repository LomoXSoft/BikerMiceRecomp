// Dispatcher: maps (PC, m, x) to recompiled code, with the interpreter as fallback.
#include <stdlib.h>
#include "snes.h"

ExecMode g_exec_mode = EXEC_INTERP;
PER_VIEW u64 g_interp_steps, g_recomp_calls;
u8 *g_coverage;

typedef struct { RecompFn fn; int entry; } Slot;
static Slot *s_bank[256]; // each: 0x10000 * 4 slots, allocated for banks that contain code

void exec_init(const RecompImage *im) {
  g_exec_mode = im && im->num_entries ? EXEC_RECOMP : EXEC_INTERP;
  for (u32 i = 0; im && i < im->num_entries; i++) {
    const RecompEntry *e = &im->entries[i];
    Slot **b = &s_bank[e->pc >> 16];
    if (!*b) *b = calloc(0x40000, sizeof(Slot));
    if (!*b) abort();
    (*b)[(e->pc & 0xffff) << 2 | e->mx] = (Slot){im->fns[e->fn], e->entry};
  }
}

void exec_run(void) {
  while (!g.frame_done) {
    if (UNLIKELY(g.waiting | g.stopped)) {
      if (g.clk < g.next_ev) g.clk = g.next_ev;
      snes_sync(g.pc);
      continue;
    }
    if (g_exec_mode == EXEC_RECOMP && LIKELY(!g.e) && s_bank[g.pb]) {
      Slot s = s_bank[g.pb][(u32)g.pc << 2 | g.fm << 1 | g.fx];
      if (s.fn) { g_recomp_calls++; s.fn(s.entry); continue; }
    }
    interp_step();
  }
}
