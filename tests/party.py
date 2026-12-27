#!/usr/bin/env python3
"""A race of the game for one with six players (src/core/party.c).

The recompiled code and the reference interpreter have to agree on the complete machine, as in
lockstep.py; and the machine of another player's view, which draws another part of the track,
has to agree with the first one's on the race itself.

    party.py HEADLESS ROM
"""
import subprocess
import sys

from lockstep import SCRIPTS

PLAYERS, FRAMES = 6, 6600


def main():
    exe, rom = sys.argv[1:3]
    _, events = SCRIPTS['race']
    events = events + [(f, m) for f, m in SCRIPTS['race'][1] if f >= 3300 for f in [f + 2100] if f < FRAMES]
    data = open(rom, 'rb').read()
    if data[len(data) % 1024 + 0x7fd9] >= 2:  # the European intro takes longer
        events = [(f + 100, m) for f, m in events]
    script = ','.join(f'{f}:{m:#x}' for f, m in sorted(events, key=lambda e: e[0]))
    cmd = [exe, rom, '--frames', str(FRAMES), '--hash', '60', '--party', str(PLAYERS), '--input', script]
    runs = [subprocess.Popen(cmd + extra, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
            for extra in ([], ['--interp'], ['--follow', '4'])]
    (first, err), (interp, _), (other, _) = [p.communicate() for p in runs]
    if any(p.returncode for p in runs):
        sys.exit('runner failed: ' + err)
    first, interp, other = [[line.split() for line in out.splitlines()] for out in (first, interp, other)]
    if not len(first) == len(interp) == len(other) == FRAMES // 60:
        sys.exit('incomplete run')
    for a, b in zip(first, interp):
        if a != b:
            sys.exit(f'state diverged: recompiled {a} vs interpreter {b}')
    for a, b in zip(first, other):
        if a[2:] != b[2:]:
            sys.exit(f'the views are of different races: {a} vs {b}')
    raced = sum(a[3] == str(PLAYERS) for a in first)
    seen = sum(a[1] != b[1] for a, b in zip(first, other))
    if raced < 20 or seen < 20:
        sys.exit(f'no race of {PLAYERS}: {raced} samples in one, {seen} with another view')
    print(f'{FRAMES} frames identical, {raced} samples in a race of {PLAYERS}, the views apart in {seen}')


if __name__ == '__main__':
    main()
