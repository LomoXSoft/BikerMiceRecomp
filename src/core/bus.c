// System bus, DMA/HDMA, CPU-side registers and the scanline event scheduler.
#include <string.h>
#include "cpu_ops.h"
#include "party.h"
#include "lights.h"
#include "chase.h"

PER_VIEW Snes g;
PER_VIEW const u8 *g_rom;
PER_VIEW bool g_unheard;
u32 g_rom_mask;
bool g_pal;
SnesOptions g_opt;

enum { H_REFRESH = 538, H_HBLANK = 1096, H_RENDER = 1104, LINE_CLOCKS = 1364 };
enum { ST_LINE_START, ST_REFRESH, ST_RENDER };

static PER_VIEW u16 s_input[2];
void snes_set_input(int port, u16 b) { s_input[port & 1] = b; }

static int vblank_line(void) { return g.setini & 4 ? 240 : 225; }
static u32 line_length(void) {
  return !g_pal && g.vpos == 240 && !(g.setini & 1) && (g.frame & 1) ? LINE_CLOCKS - 4 : LINE_CLOCKS;
}

// ---- H/V timer --------------------------------------------------------------
static bool irq_on_this_line(void) {
  int mode = g.nmitimen >> 4 & 3;
  return mode && (mode == 1 || g.vpos == g.vtime);
}
static u64 irq_time(void) { return g.line_start + ((g.nmitimen & 0x10) ? g.htime * 4 + 14 : 10); }

static void schedule(void) {
  u64 t = g.stage == ST_LINE_START ? g.line_start + line_length()
        : g.stage == ST_REFRESH ? g.line_start + H_REFRESH : g.line_start + H_RENDER;
  if (!g.irq_done && irq_on_this_line() && irq_time() < t) t = irq_time();
  g.next_ev = t;
}
static void timer_changed(void) {
  g.irq_done = g.clk >= irq_time();
  schedule();
}

// ---- timed bus -----------------------------------------------------------------
static inline u32 access_time(u32 a) {
  u32 bank = a >> 16, lo = a & 0xffff;
  if ((bank & 0x40) || lo >= 0x8000) return (bank & 0x80) ? g.rom_speed : 8;
  if (lo < 0x2000 || lo >= 0x6000) return 8;
  return (lo - 0x4000u) < 0x200u ? 12 : 6;
}

u8 rd8(u32 a) {
  u32 bank = a >> 16, lo = a & 0xffff;
  g.clk += access_time(a);
  if ((bank & 0xfe) == 0x7e) return g.mdr = g.wram[a & 0x1ffff];
  if (lo & 0x8000) return g.mdr = g_rom[((bank & 0x7f) << 15 | (lo & 0x7fff)) & g_rom_mask];
  if (!(bank & 0x40) && lo < 0x2000) return g.mdr = g.wram[lo];
  return g.mdr = snes_read(a);
}
void wr8(u32 a, u8 v) {
  u32 bank = a >> 16, lo = a & 0xffff;
  g.clk += access_time(a);
  g.mdr = v;
  if ((bank & 0xfe) == 0x7e) g.wram[a & 0x1ffff] = v;
  else if (!(bank & 0x40) && lo < 0x2000) g.wram[lo] = v;
  else if (!(lo & 0x8000)) snes_write(a, v);
}

// ---- untimed bus --------------------------------------------------------------
static u8 raw_read(u32 a) {
  u32 bank = a >> 16 & 0xff, lo = a & 0xffff;
  if ((bank & 0xfe) == 0x7e) return g.wram[a & 0x1ffff];
  if (lo & 0x8000) return g_rom[((bank & 0x7f) << 15 | (lo & 0x7fff)) & g_rom_mask];
  if (!(bank & 0x40) && lo < 0x2000) return g.wram[lo];
  return snes_read(a);
}
static void raw_write(u32 a, u8 v) {
  u32 bank = a >> 16 & 0xff, lo = a & 0xffff;
  if ((bank & 0xfe) == 0x7e) g.wram[a & 0x1ffff] = v;
  else if (!(bank & 0x40) && lo < 0x2000) g.wram[lo] = v;
  else if (!(lo & 0x8000)) snes_write(a, v);
}

static u8 bbus_read(u8 r) {
  if (r < 0x40) return ppu_read(r);
  if (r < 0x80) return apu_read(r & 3);
  if (r == 0x80) { u8 v = g.wram[g.wmadd]; g.wmadd = (g.wmadd + 1) & 0x1ffff; return v; }
  return g.mdr;
}
static void bbus_write(u8 r, u8 v) {
  if (r < 0x40) ppu_write(r, v);
  else if (r < 0x80) apu_write(r & 3, v);
  else if (r == 0x80) { g.wram[g.wmadd] = v; g.wmadd = (g.wmadd + 1) & 0x1ffff; }
  else if (r == 0x81) g.wmadd = (g.wmadd & 0x1ff00) | v;
  else if (r == 0x82) g.wmadd = (g.wmadd & 0x100ff) | v << 8;
  else if (r == 0x83) g.wmadd = (g.wmadd & 0x0ffff) | (v & 1) << 16;
}

// ---- DMA ------------------------------------------------------------------------
static const u8 k_pattern[8][4] = {{0, 0, 0, 0}, {0, 1, 0, 1}, {0, 0, 0, 0}, {0, 0, 1, 1},
                                   {0, 1, 2, 3}, {0, 1, 0, 1}, {0, 0, 0, 0}, {0, 0, 1, 1}};
static const u8 k_unit[8] = {1, 2, 2, 4, 4, 4, 2, 4};
static void process_events(void);

static void dma_byte(int c, u32 abus, u8 breg) {
  if (g.dma[c].ctl & 0x80) raw_write(abus, bbus_read(breg));
  else bbus_write(breg, raw_read(abus));
}

static void run_dma(u8 mask) {
  g.clk += 8;
  for (int c = 0; c < 8; c++) {
    if (!(mask >> c & 1)) continue;
    g.clk += 8;
    u8 mode = g.dma[c].ctl & 7;
    int step = g.dma[c].ctl & 8 ? 0 : g.dma[c].ctl & 0x10 ? -1 : 1;
    int i = 0;
    do {
      dma_byte(c, (u32)g.dma[c].abank << 16 | g.dma[c].aaddr, g.dma[c].bbus + k_pattern[mode][i++ & 3]);
      g.dma[c].aaddr += step;
      g.clk += 8;
      if (g.clk >= g.next_ev) process_events();
    } while (--g.dma[c].count);
  }
}

static u8 hdma_fetch(int c) {
  g.clk += 8;
  return raw_read((u32)g.dma[c].abank << 16 | g.dma[c].taddr++);
}
static void hdma_reload(int c) {
  g.dma[c].line = hdma_fetch(c);
  if (g.dma[c].ctl & 0x40) {
    u8 l = hdma_fetch(c);
    g.dma[c].count = l | hdma_fetch(c) << 8;
  }
  if (!g.dma[c].line) g.hdma_active &= ~(1 << c);
  g.hdma_do |= 1 << c;
}
static void hdma_init(void) {
  g.hdma_active = 0xff;
  g.hdma_do = 0;
  if (!g.hdmaen) return;
  g.clk += 18;
  for (int c = 0; c < 8; c++)
    if (g.hdmaen >> c & 1) { g.dma[c].taddr = g.dma[c].aaddr; hdma_reload(c); }
}
static void hdma_run(void) {
  u8 on = g.hdmaen & g.hdma_active;
  if (!on) return;
  g.clk += 18;
  for (int c = 0; c < 8; c++) {
    if (!(on >> c & 1) || !(g.hdma_do >> c & 1)) continue;
    u8 mode = g.dma[c].ctl & 7;
    for (int i = 0; i < k_unit[mode]; i++) {
      u32 a = g.dma[c].ctl & 0x40 ? (u32)g.dma[c].ibank << 16 | g.dma[c].count++
                                  : (u32)g.dma[c].abank << 16 | g.dma[c].taddr++;
      dma_byte(c, a, g.dma[c].bbus + k_pattern[mode][i]);
      g.clk += 8;
    }
  }
  for (int c = 0; c < 8; c++) {
    if (!(on >> c & 1)) continue;
    g.clk += 8;
    g.dma[c].line--;
    if (g.dma[c].line & 0x80) g.hdma_do |= 1 << c; else g.hdma_do &= ~(1 << c);
    if (!(g.dma[c].line & 0x7f)) hdma_reload(c);
  }
}

// ---- events ------------------------------------------------------------------------
static void begin_line(void) {
  g.line_start += line_length();
  g.irq_done = false;
  if (++g.vpos == (g_pal ? 312 : 262)) { g.vpos = 0; g.frame++; }
  if (g.vpos == 0) {
    g.nmi_flag = false;
    g.obj_range_over = g.obj_time_over = false;
    hdma_init();
  } else if (g.vpos == vblank_line()) {
    ppu_vblank_start();
    if (g_party) party_vblank();
    g.nmi_flag = true;
    if (g.nmitimen & 0x80) g.nmi_pending = true;
    if (g.nmitimen & 1) g.autojoy_end = g.line_start + 4224;
    // Hand control back to the host here; the pad is latched after it has
    // presented the picture and polled input, so input lag stays minimal.
    g.frame_done = true;
  }
  apu_sync();
}

static void process_events(void) {
  while (g.clk >= g.next_ev) {
    // A party has no dropped frames: after the last line of the picture come lines of nothing
    // until the game is done. Time goes on in them, the game may be waiting for the sound chip.
    if (g_party && g.stage == ST_LINE_START && g.vpos + 1 == vblank_line() && party_hold()) {
      g.line_start += line_length();
      apu_sync();
      schedule();
      continue;
    }
    if (!g.irq_done && irq_on_this_line() && g.next_ev == irq_time()) {
      g.irq_done = true;
      g.irq_flag = g.irq_line = true;
    } else if (g.stage == ST_LINE_START) {
      begin_line();
      g.stage = ST_REFRESH;
    } else if (g.stage == ST_REFRESH) {
      if (g.vpos == vblank_line() && (g.nmitimen & 1)) {
        g.joy_auto[0] = s_input[0]; g.joy_auto[1] = s_input[1];
        g.joy_auto[2] = g.joy_auto[3] = 0;
      }
      g.clk += 40;
      g.stage = ST_RENDER;
    } else {
      if (g.vpos < vblank_line()) {
        if (g.vpos) ppu_line(g.vpos);
        hdma_run();
      }
      g.stage = ST_LINE_START;
    }
    schedule();
  }
  g.int_poll = g.nmi_pending | g.irq_line;
}

bool snes_sync(u16 pc) {
  g.pc = pc;
  if (g.clk >= g.next_ev) process_events();
  g.int_poll = g.nmi_pending | g.irq_line;
  if (g.int_poll) g.waiting = false;
  if (g.frame_done) return true;
  if (g.nmi_pending) {
    g.nmi_pending = false;
    cpu_interrupt(g.e ? 0xfffa : 0xffea);
    return true;
  }
  if (g.irq_line && !g.fi) {
    cpu_interrupt(g.e ? 0xfffe : 0xffee);
    return true;
  }
  return g.waiting | g.stopped;
}

// ---- CPU registers -------------------------------------------------------------------
static u8 joy_serial(int p) {
  if (g.joy_strobe) return s_input[p] >> 15;
  u8 n = g.joy_shift[p];
  if (n < 16) { g.joy_shift[p]++; return s_input[p] >> (15 - n) & 1; }
  return 1;
}

u8 snes_read(u32 a) {
  u32 bank = a >> 16 & 0xff, lo = a & 0xffff;
  if (bank & 0x40) return g_rom[((bank & 0x7f) << 15 | (lo & 0x7fff)) & g_rom_mask];
  if (g_party && party_window(lo)) return party_read(lo);
  if (lo >= 0x2100 && lo < 0x2200) return bbus_read((u8)lo);
  if (lo >= 0x4300 && lo < 0x4380) {
    int c = lo >> 4 & 7;
    switch (lo & 15) {
      case 0: return g.dma[c].ctl;
      case 1: return g.dma[c].bbus;
      case 2: return (u8)g.dma[c].aaddr;
      case 3: return g.dma[c].aaddr >> 8;
      case 4: return g.dma[c].abank;
      case 5: return (u8)g.dma[c].count;
      case 6: return g.dma[c].count >> 8;
      case 7: return g.dma[c].ibank;
      case 8: return (u8)g.dma[c].taddr;
      case 9: return g.dma[c].taddr >> 8;
      case 10: return g.dma[c].line;
      case 11: case 15: return g.dma[c].unused;
    }
    return g.mdr;
  }
  u64 h = g.clk - g.line_start;
  switch (lo) {
    case 0x4016: return (g.mdr & 0xfc) | joy_serial(0);
    case 0x4017: return (g.mdr & 0xe0) | 0x1c | joy_serial(1);
    case 0x4210: { u8 v = g.nmi_flag << 7 | (g.mdr & 0x70) | 2; g.nmi_flag = false; return v; }
    case 0x4211: { u8 v = g.irq_flag << 7 | (g.mdr & 0x7f); g.irq_flag = g.irq_line = false; return v; }
    case 0x4212: return (g.vpos >= vblank_line()) << 7 | (h < 4 || h >= H_HBLANK) << 6 | (g.mdr & 0x3e) | (g.clk < g.autojoy_end);
    case 0x4213: return g.wrio;
    case 0x4214: return (u8)g.rddiv;
    case 0x4215: return g.rddiv >> 8;
    case 0x4216: return (u8)g.rdmpy;
    case 0x4217: return g.rdmpy >> 8;
    case 0x4218: case 0x421a: case 0x421c: case 0x421e: return (u8)g.joy_auto[(lo - 0x4218) >> 1];
    case 0x4219: case 0x421b: case 0x421d: case 0x421f: return g.joy_auto[(lo - 0x4218) >> 1] >> 8;
  }
  return g.mdr;
}

void snes_write(u32 a, u8 v) {
  u32 bank = a >> 16 & 0xff, lo = a & 0xffff;
  if (bank & 0x40) return;
  if (g_party && party_window(lo)) { party_write(lo, v); return; }
  if (lo >= 0x2100 && lo < 0x2200) { bbus_write((u8)lo, v); return; }
  if (lo >= 0x4300 && lo < 0x4380) {
    int c = lo >> 4 & 7;
    switch (lo & 15) {
      case 0: g.dma[c].ctl = v; break;
      case 1: g.dma[c].bbus = v; break;
      case 2: g.dma[c].aaddr = (g.dma[c].aaddr & 0xff00) | v; break;
      case 3: g.dma[c].aaddr = (g.dma[c].aaddr & 0xff) | v << 8; break;
      case 4: g.dma[c].abank = v; break;
      case 5: g.dma[c].count = (g.dma[c].count & 0xff00) | v; break;
      case 6: g.dma[c].count = (g.dma[c].count & 0xff) | v << 8; break;
      case 7: g.dma[c].ibank = v; break;
      case 8: g.dma[c].taddr = (g.dma[c].taddr & 0xff00) | v; break;
      case 9: g.dma[c].taddr = (g.dma[c].taddr & 0xff) | v << 8; break;
      case 10: g.dma[c].line = v; break;
      case 11: case 15: g.dma[c].unused = v; break;
    }
    return;
  }
  switch (lo) {
    case 0x4016: g.joy_strobe = v & 1; if (v & 1) g.joy_shift[0] = g.joy_shift[1] = 0; break;
    case 0x4200: {
      bool nmi_was_on = g.nmitimen >> 7;
      g.nmitimen = v;
      if (!nmi_was_on && (v & 0x80) && g.nmi_flag) g.nmi_pending = true;
      if (!(v & 0x30)) g.irq_flag = g.irq_line = false;
      g.int_poll = g.nmi_pending | g.irq_line;
      timer_changed();
      break;
    }
    case 0x4201: g.wrio = v; break;
    case 0x4202: g.wrmpya = v; break;
    case 0x4203: g.rdmpy = g.wrmpya * v; g.rddiv = v; break;
    case 0x4204: g.wrdiv = (g.wrdiv & 0xff00) | v; break;
    case 0x4205: g.wrdiv = (g.wrdiv & 0xff) | v << 8; break;
    case 0x4206: g.rddiv = v ? g.wrdiv / v : 0xffff; g.rdmpy = v ? g.wrdiv % v : g.wrdiv; break;
    case 0x4207: g.htime = (g.htime & 0x100) | v; timer_changed(); break;
    case 0x4208: g.htime = (g.htime & 0xff) | (v & 1) << 8; timer_changed(); break;
    case 0x4209: g.vtime = (g.vtime & 0x100) | v; timer_changed(); break;
    case 0x420a: g.vtime = (g.vtime & 0xff) | (v & 1) << 8; timer_changed(); break;
    case 0x420b: if (v) run_dma(v); break;
    case 0x420c: g.hdmaen = v; break;
    case 0x420d: g.rom_speed = v & 1 ? 6 : 8; break;
  }
}

// ---- lifecycle ---------------------------------------------------------------------------
void snes_make_room(void) {
  ppu_make_room();
  lights_make_room();
  chase_make_room();
}

void snes_init(const u8 *rom, u32 size, bool pal) {
  snes_make_room();
  g_rom = rom;
  g_rom_mask = size - 1;
  g_pal = pal;
  snes_reset();
}

void snes_reset(void) {
  memset(&g, 0, sizeof g);
  memset(g.wram, 0x55, sizeof g.wram);
  g.e = g.fm = g.fx = g.fi = 1;
  g.z = 1;
  g.s = 0x1ff;
  g.rom_speed = 8;
  g.inidisp = 0x80;
  g.wrio = 0xff;
  g.pc = g_rom[0x7ffc] | g_rom[0x7ffd] << 8;
  g.vmain = 0x0f;
  for (int c = 0; c < 8; c++) memset(&g.dma[c], 0xff, sizeof g.dma[c]);
  g.clk = 186;
  g.stage = ST_REFRESH;
  g.irq_done = true;
  apu_reset();
  schedule();
  party_restore(); // no party after a reset
}

void snes_run_frame(void) {
  g.frame_done = false;
  exec_run();
}

// ---- save states ----------------------------------------------------------------------------
typedef struct { char magic[8]; u32 size, rom_tag; } StateHeader;
static StateHeader header(void) {
  StateHeader h = {{'B', 'M', 'F', 'M', 'S', 'T', '0', '2'}, sizeof g, 0};
  memcpy(&h.rom_tag, g_rom + 0x7fdc, 4); // cartridge checksum pair
  return h;
}
size_t snes_state_size(void) { return sizeof(StateHeader) + sizeof g; }
void snes_state_save(void *dst) {
  StateHeader h = header();
  memcpy(dst, &h, sizeof h);
  memcpy((u8 *)dst + sizeof h, &g, sizeof g);
}
bool snes_state_load(const void *src, size_t size) {
  StateHeader h = header();
  if (size != snes_state_size() || memcmp(src, &h, sizeof h)) return false;
  memcpy(&g, (const u8 *)src + sizeof h, sizeof g);
  party_restore();
  return true;
}
