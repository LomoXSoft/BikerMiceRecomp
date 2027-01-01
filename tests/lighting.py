#!/usr/bin/env python3
"""Check the visual overhaul in the first city and on the first island."""
from pathlib import Path
import subprocess
import sys
import tempfile

from chase import picture
from practice import practice_input


def area(image, x0, y0, x1, y1):
    for y in range(y0, y1):
        for x in range(x0, x1):
            i = (y * 400 + x) * 3
            yield image[i:i + 3]


def check(shots, delay):
    def frame(name, n):
        return picture(shots / f'{name}_{n + delay:05d}.ppm')

    plain, day, night = [frame(name, 3300) for name in ('plain', 'day', 'night')]
    # The bike is still on the grid, just below the beam. The shoulder
    # to its left is outside the cone and the item slot is on the HUD.
    def blue(image, x):
        return sum(b for _, _, b in area(image, x, 126, x + 10, 141)) / 150

    if blue(day, 195) < blue(plain, 195) + 20 or blue(day, 142) != blue(plain, 142):
        sys.exit('headlight missing or spilling across the city straight')
    if blue(night, 195) < blue(night, 142) + 35 or blue(night, 142) > 85:
        sys.exit('no distinct beam on the dark road')
    # Below the rear wheel the unlit shadow has just two shades.
    # With the overhaul on, it should feather out onto the pavement.
    edge = [b for _, _, b in area(day, 186, 202, 201, 203)]
    if len(set(edge)) < 6 or edge[0] - edge[-1] < 20:
        sys.exit('missing or hard-edged shadow behind the bike')
    windows = sum(r > 170 and g > 130 and b < 130 and r > g
                  for r, g, b in area(night, 0, 30, 400, 136))
    if windows < 500:
        sys.exit('city windows are dark')
    if len({tuple(area(image, 190, 6, 210, 15)) for image in (plain, day, night)}) != 1:
        sys.exit('the lights changed the item slot')

    # The brake should light the road below the tyre only when slowing.
    def reflection(image):
        return sum(r - b > 35 and r > 68 for r, _, b in area(image, 178, 193, 222, 224))

    for name in ('day', 'night'):
        if reflection(frame(name, 3440)) < reflection(frame(name, 3300)) + 200:
            sys.exit(f'no brake reflection by {name}')

    # The bike is stationary on the island grid. Sample open water,
    # away from the headlight, smoke, and all the painted rocks.
    sea = [list(area(frame('island', n), 15, 120, 84, 180)) for n in (3200, 3300)]
    if sum(a != b for a, b in zip(*sea)) < 50:
        sys.exit('the sea stands still')


def main():
    exe, rom = sys.argv[1:3]
    script, delay = practice_input(rom, 1, lambda pal: [(3430, 0x40)])  # X to brake
    island, _ = practice_input(rom, 2, lambda pal: [])
    cmd = [exe, rom, '--extra', '72']
    with tempfile.TemporaryDirectory() as tmp:
        night = ['--behind-from', str(2800 + delay), '--night', '--hash', '20']
        modes = [
            ('plain', script, 3300, 100, ['--behind']),
            ('day', script, 3440, 20, ['--behind', '--lights']),
            ('night', script, 3440, 20, night),
            ('serial', script, 3440, 0, night + ['--in-turn']),
            ('island', island, 3300, 100, ['--behind', '--lights']),
        ]
        runs = {}
        for name, inputs, end, every, mode in modes:
            args = cmd + mode + ['--frames', str(end + delay), '--input', inputs]
            if every:
                args += ['--shots', str(Path(tmp) / name), '--every', str(every)]
            runs[name] = subprocess.Popen(args, stdout=subprocess.PIPE)
        hashes = {name: p.communicate()[0].splitlines() for name, p in runs.items()}
        if any(p.returncode for p in runs.values()) or len(hashes['night']) != (3440 + delay) // 20:
            sys.exit('incomplete lighting replay')
        if hashes['night'] != hashes['serial']:
            sys.exit('parallel rendering changed the night race')
        check(Path(tmp), delay)
    print('headlights, shadows, night street, brake reflection, race panel and moving sea from behind')
    print('same night race with and without rendering workers')


if __name__ == '__main__':
    main()
