#!/usr/bin/env python3
"""A championship for six players (src/core/party.c): from the title menu by way of the choice of
the riders and the shop into the first race.

The recompiled code and the reference interpreter have to agree on the complete machine, as in
lockstep.py; and the machine of another player's view, which draws another part of the track,
has to agree with the first one's on the race itself.

    party.py HEADLESS ROM
"""
import subprocess
import sys

from lockstep import B, DOWN, START, drive, taps

PLAYERS, FRAMES = 6, 4500
VIEWS, PAIRS = 10 + PLAYERS, 20 + PLAYERS // 2  # what the runner says is on the screen


def script_of(rom):
    # MULTIPLAYER; 6 PLAYERS; NORMAL. The other players do as the first, a little later:
    # the riders, "RACE" in the shop, and the race.
    events = taps(DOWN, 1060, 1061, 1) + taps(START, 1090, 1091, 1)
    events += taps(DOWN, 1120, 1120 + 15 * (PLAYERS - 2), 15) + taps(START, 1200, 1201, 1)
    events += taps(START, 1300, 1301, 1) + taps(B, 1400, 2900, 80) + drive(2900, FRAMES)
    data = open(rom, 'rb').read()
    if data[len(data) % 1024 + 0x7fd9] >= 2:  # the European intro takes longer
        events = [(f + 100, m) for f, m in events]
    return ','.join(f'{f}:{m:#x}' for f, m in sorted(events, key=lambda e: e[0]))


def main():
    exe, rom = sys.argv[1:3]
    cmd = [exe, rom, '--frames', str(FRAMES), '--hash', '60', '--multiplayer', '--input', script_of(rom)]
    runs = [subprocess.Popen(cmd + extra, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
            for extra in ([], ['--interp'], ['--picture', '4'])]
    (first, err), (interp, _), (other, _) = [p.communicate() for p in runs]
    if any(p.returncode for p in runs):
        sys.exit('runner failed: ' + err)
    first, interp, other = [[line.split() for line in out.splitlines()] for out in (first, interp, other)]
    if not len(first) == len(interp) == len(other) == FRAMES // 60:
        sys.exit('incomplete run')
    for a, b in zip(first, interp):
        if a != b:
            sys.exit(f'state diverged: recompiled {a} vs interpreter {b}')
    shops = sum(int(a[3]) == PAIRS for a in first)
    races = [(a, b) for a, b in zip(first, other) if int(a[3]) == VIEWS]
    for a, b in races:
        if a[2:] != b[2:]:
            sys.exit(f'the views are of different races: {a} vs {b}')
    seen = sum(a[1] != b[1] for a, b in races)
    if not shops or len(races) < 20 or seen < 20:
        sys.exit(f'no championship of {PLAYERS}: {shops} samples in the shop, {len(races)} in a race, {seen} with another view')
    print(f'{FRAMES} frames identical, {shops} samples in the shop and {len(races)} in a race of {PLAYERS}, the views apart in {seen}')


if __name__ == '__main__':
    main()
