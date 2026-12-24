#include "rom.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const RomInfo k_roms[] = {
  {"3ea3d8b7cf36eba21a9b180a80b645ee0e221bc0", "usa", "Biker Mice from Mars (USA)", false},
  {"6c96e44379ee4cef5556b52cb8205b4a8d50a09b", "eur", "Biker Mice from Mars (Europe)", true},
};
enum { ROM_SIZE = 0x100000, COPIER_HEADER = 512 };

static u32 rol(u32 v, int n) { return v << n | v >> (32 - n); }
static void sha1_block(u32 h[5], const u8 *p) {
  u32 w[80];
  for (int i = 0; i < 16; i++) w[i] = (u32)p[i * 4] << 24 | p[i * 4 + 1] << 16 | p[i * 4 + 2] << 8 | p[i * 4 + 3];
  for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
  u32 a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
  for (int i = 0; i < 80; i++) {
    u32 f = i < 20 ? (b & c) | (~b & d) : i < 40 ? b ^ c ^ d : i < 60 ? (b & c) | (b & d) | (c & d) : b ^ c ^ d;
    static const u32 k[4] = {0x5a827999, 0x6ed9eba1, 0x8f1bbcdc, 0xca62c1d6};
    u32 t = rol(a, 5) + f + e + k[i / 20] + w[i];
    e = d; d = c; c = rol(b, 30); b = a; a = t;
  }
  h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
}
static void sha1_hex(const u8 *p, size_t n, char out[41]) { // n must be a multiple of 64
  u32 h[5] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0};
  for (size_t i = 0; i < n; i += 64) sha1_block(h, p + i);
  u8 pad[64] = {0x80};
  for (int i = 0; i < 8; i++) pad[63 - i] = (u8)((u64)n * 8 >> i * 8);
  sha1_block(h, pad);
  snprintf(out, 41, "%08x%08x%08x%08x%08x", h[0], h[1], h[2], h[3], h[4]);
}

const RomInfo *rom_load(const char *path, u8 **data, u32 *size, char *err, size_t err_size) {
  FILE *f = fopen(path, "rb");
  if (!f) { snprintf(err, err_size, "Cannot open %s", path); return NULL; }
  u8 *buf = malloc(ROM_SIZE + COPIER_HEADER + 1);
  size_t n = buf ? fread(buf, 1, ROM_SIZE + COPIER_HEADER + 1, f) : 0;
  fclose(f);
  if (n == ROM_SIZE + COPIER_HEADER) { memmove(buf, buf + COPIER_HEADER, ROM_SIZE); n = ROM_SIZE; }
  if (n == ROM_SIZE) {
    char sha[41];
    sha1_hex(buf, n, sha);
    for (size_t i = 0; i < sizeof k_roms / sizeof *k_roms; i++)
      if (!strcmp(sha, k_roms[i].sha1)) { *data = buf; *size = ROM_SIZE; return &k_roms[i]; }
  }
  free(buf);
  snprintf(err, err_size, "%s is not a supported dump of Biker Mice from Mars (USA or Europe).", path);
  return NULL;
}

const RecompImage *rom_image(const RomInfo *info) {
  for (const RecompImage *const *p = g_recomp_images; *p; p++)
    if (!strcmp((*p)->sha1, info->sha1)) return *p;
  return NULL;
}
