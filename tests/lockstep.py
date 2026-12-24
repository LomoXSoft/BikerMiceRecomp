#!/usr/bin/env python3
"""Runs the recompiled code and the reference interpreter over the same input and
compares hashes of the complete machine state, picture and sound included in the
state (CPU, clock, WRAM, VRAM, CGRAM, OAM, audio RAM, framebuffer).

    lockstep.py HEADLESS ROM SCRIPT
"""
import subprocess
import sys

B, START, SELECT, UP, DOWN, LEFT, RIGHT, Y, A = 0x8000, 0x1000, 0x2000, 0x800, 0x400, 0x200, 0x100, 0x4000, 0x80


def taps(button, start, stop, step, hold=4):
    return [e for f in range(start, stop, step) for e in ((f, button), (f + hold, 0))]


def drive(start, stop):
    """Hold the throttle and weave; reaches walls, items and opponents."""
    pattern = [B, B | LEFT, B, B | RIGHT, B | Y, B | LEFT, B, B | A, B | RIGHT, B | LEFT | Y]
    return [(f, pattern[(f - start) // 24 % len(pattern)]) for f in range(start, stop, 24)]


SCRIPTS = {
    'attract': (4800, []),
    'race': (5400, [(1000, START), (1004, 0)] + taps(B, 1100, 3200, 80) + drive(3300, 5400)),
    'menus': (3600, [(1000, DOWN), (1004, 0)] + taps(START, 1100, 3500, 170) + taps(DOWN, 1150, 3500, 170) + taps(RIGHT, 1190, 3500, 340)),
}


def main():
    exe, rom, name = sys.argv[1:4]
    frames, events = SCRIPTS[name]
    data = open(rom, 'rb').read()
    if data[len(data) % 1024 + 0x7fd9] >= 2:  # the European intro takes longer
        events = [(f + 100, m) for f, m in events]
    script = ','.join(f'{f}:{m:#x}' for f, m in sorted(events, key=lambda e: e[0]))
    cmd = [exe, rom, '--frames', str(frames), '--hash', '60', '--stats'] + (['--input', script] if script else [])
    runs = [subprocess.Popen(cmd + extra, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True) for extra in ([], ['--interp'])]
    (out_r, err_r), (out_i, _) = [p.communicate() for p in runs]
    if any(p.returncode for p in runs):
        sys.exit('runner failed: ' + err_r)
    print(err_r.strip())
    for a, b in zip(out_r.splitlines(), out_i.splitlines()):
        if a != b:
            sys.exit(f'state diverged: recompiled [{a}] vs interpreter [{b}]')
    if len(out_r.splitlines()) != frames // 60 or out_r != out_i:
        sys.exit('incomplete run')
    if name == 'race' and 'song 43' not in err_r:
        sys.exit('the script did not reach a race')
    print(f'{name}: {frames} frames identical')


if __name__ == '__main__':
    main()
