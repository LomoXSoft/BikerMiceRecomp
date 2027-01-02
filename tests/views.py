#!/usr/bin/env python3
"""The pictures of a race of six (src/core/crew.h): each is made on a thread of its own, with
what the lights, the night and the view from behind remember from the frame before.

A view has to look the same whether the threads run at the same time or one after the other;
if not, two of them share something they should not. And the effects are for the eye only: the
race has to be the one without them.

    views.py HEADLESS ROM
"""
import subprocess
import sys

from party import VIEWS, script_of

FRAMES, EVERY = 2800, 5


def main():
    exe, rom = sys.argv[1:3]
    cmd = [exe, rom, '--frames', str(FRAMES), '--hash', str(EVERY), '--multiplayer', '--input', script_of(rom), '--picture']
    chase = ['5', '--behind', '--camera', '65,100,100,100']
    looks = {'as it is': ['0'], 'at night, view 1': ['0', '--night'], 'at night, view 4': ['3', '--night'],
             'from behind, view 6': chase, 'from behind at night, view 6': chase + ['--night']}
    runs = {(look, turn): subprocess.Popen(cmd + extra + ['--in-turn'] * turn, stdout=subprocess.PIPE, text=True)
            for look, extra in looks.items() for turn in range(2) if turn == 0 or len(extra) > 1}
    out = {k: [line.split() for line in p.communicate()[0].splitlines()] for k, p in runs.items()}
    if any(p.returncode for p in runs.values()) or any(len(o) != FRAMES // EVERY for o in out.values()):
        sys.exit('incomplete run')
    plain = out['as it is', 0]
    races = sum(int(a[3]) == VIEWS for a in plain)
    if races < 50:
        sys.exit(f'no race of six: {races} samples')
    for look in list(looks)[1:]:
        for a, b, p in zip(out[look, 0], out[look, 1], plain):
            if a != b:
                sys.exit(f'{look}: together {a}, one after the other {b}')
            if int(p[3]) == VIEWS and a[2:] != p[2:]:
                sys.exit(f'{look}: another race, {a} vs {p}')
    if not any(a[1] != p[1] for a, p in zip(out['at night, view 1', 0], plain)):
        sys.exit('no night')
    if not any(a[1] != b[1] and int(a[3]) == VIEWS for a, b in
               zip(out['from behind at night, view 6', 0], out['from behind, view 6', 0])):
        sys.exit('no night in chase view')
    print(f'{races} samples of a race identical, {len(looks) - 1} views with their effects')


if __name__ == '__main__':
    main()
