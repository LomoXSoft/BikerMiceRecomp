#!/usr/bin/env python3
"""Turn a picture into C: art.py PICTURE.png NAME OUT.c

Takes PNG files with a palette (8 bits per pixel, not interlaced). Colours are rounded to
the 15 bits of the console. Needs nothing but Python itself, as it runs in every build.
"""
import struct
import sys
import zlib


def read_png(path):
    data = open(path, 'rb').read()
    if data[:8] != b'\x89PNG\r\n\x1a\n':
        raise SystemExit(f'{path}: not a PNG file')
    pos, palette, packed = 8, None, b''
    while pos < len(data):
        n, kind = struct.unpack('>I4s', data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + n]
        pos += n + 12
        if kind == b'IHDR':
            w, h, depth, color, _, _, interlace = struct.unpack('>IIBBBBB', body)
            if (depth, color, interlace) != (8, 3, 0):
                raise SystemExit(f'{path}: save it with a palette of 256 colours, not interlaced')
        elif kind == b'PLTE':
            palette = [tuple(body[i:i + 3]) for i in range(0, n, 3)]
        elif kind == b'IDAT':
            packed += body
    raw, rows, above = zlib.decompress(packed), [], bytes(w)
    for y in range(h):
        kind, line = raw[y * (w + 1)], bytearray(raw[y * (w + 1) + 1:(y + 1) * (w + 1)])
        for x in range(w):
            a, b, c = (line[x - 1], above[x], above[x - 1]) if x else (0, above[0], 0)
            p = a + b - c
            paeth = min((abs(p - a), 0, a), (abs(p - b), 1, b), (abs(p - c), 2, c))[2]
            line[x] = (line[x] + (0, a, b, (a + b) // 2, paeth)[kind]) & 255
        rows.append(line)
        above = line
    return w, h, palette, rows


def main():
    path, name, out = sys.argv[1:]
    w, h, palette, rows = read_png(path)
    colors = [round(r * 31 / 255) | round(g * 31 / 255) << 5 | round(b * 31 / 255) << 10 for r, g, b in palette]
    text = [f'#include "art.h"\nstatic const u16 k_colors[256] = {{{",".join(map(str, colors))}}};\nstatic const u8 k_pixels[] = {{\n']
    text += [','.join(map(str, row)) + ',\n' for row in rows]
    text.append(f'}};\nconst Art {name} = {{{w}, {h}, k_colors, k_pixels}};\n')
    with open(out, 'w', newline='\n') as f:
        f.write(''.join(text))


if __name__ == '__main__':
    main()
