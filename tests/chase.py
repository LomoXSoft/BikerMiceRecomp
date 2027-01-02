#!/usr/bin/env python3
"""Check the first city from behind through the fade, a jump and a turn."""
from pathlib import Path
import subprocess
import sys
import tempfile

from lockstep import SCRIPTS


def picture(shot):
    header, pixels = shot.read_bytes().split(b'\n', 1)
    if header != b'P6 400 224 255' or len(pixels) != 400 * 224 * 3:
        sys.exit('unexpected chase picture size')
    return pixels


def check_start(shot, yellow=False):
    # The bike covers the middle. Require several rows of light paint
    # on both sides at once, even on the narrow city street.
    pixels = picture(shot)

    def paint(x, y):
        i = (400 * y + x) * 3
        r, g, b = pixels[i:i + 3]
        return min(r, g) > 180 and (b < 140 if yellow else b > 135)

    rows = sum(sum(paint(x, y) for x in range(121, 178)) >= 18 and
               sum(paint(x, y) for x in range(218, 238)) >= 6 for y in range(150, 185))
    if rows < 5:
        sys.exit(f'short or thin start line at {shot.name}')


def check_grid(shot):
    # During the countdown the two exposed sections of the chequered
    # stripe should lie on the same scanlines, even before first throttle.
    pixels = picture(shot)

    def painted(y, start, end):
        row = pixels[(400 * y + start) * 3:(400 * y + end) * 3]
        return sum(min(row[i:i + 3]) > 158 for i in range(0, len(row), 3))

    rows = sum(painted(y, 163, 186) >= 8 and painted(y, 221, 238) >= 5 for y in range(155, 177))
    if rows < 6:
        sys.exit(f'camera skewed on the starting grid at {shot.name}')


def check_rail(shot, pal):
    # The US rider is facing the outside of the bend. The European rider
    # looks across the straight. The purple beam must span the gap between
    # the end posts, even when the camera sees the road at an angle.
    left, right, top, bottom = (88, 190, 115, 142) if pal else (237, 357, 124, 159)
    pixels = picture(shot)
    covered = 0
    for x in range(left, right):
        for y in range(top, bottom):
            i = (400 * y + x) * 3
            r, g, b = pixels[i:i + 3]
            if b - r >= 16 and r - g >= 10:
                covered += 1
                break
    # Allow a few columns for rounding at the ends and the joints.
    if covered < (right - left) * 0.95:
        sys.exit(f'broken guardrail at {shot.name}: {covered} of {right - left} columns')


def check_landing_and_turn(tmp):
    # The US script lands at the very edge of the jump. Dirt should be
    # visible to the right of the rider, clear of the concrete flank.
    pixels = picture(tmp / 'city_04250.ppm')
    dirt = 0
    for y in range(134, 185):
        for x in range(259, 352):
            i = (400 * y + x) * 3
            r, g, b = pixels[i:i + 3]
            dirt += r - g > 24 and g > b
    if dirt < 1000:
        sys.exit('the jump obscures the landing')

    check_turn(tmp / 'city_04450.ppm', right=True)


def check_turn(shot, right):
    # Check the white fingertip on the side of the glove the rider
    # needs to follow, even when the isometric hint points the other way.
    pixels = picture(shot)

    def white(left):
        count = 0
        for y in range(102, 113):
            for x in range(left, left + 8):
                i = (400 * y + x) * 3
                count += min(pixels[i:i + 3]) >= 210
        return count

    left_tip, right_tip = white(185), white(210)
    if left_tip == right_tip or (right_tip > left_tip) != right:
        sys.exit(f'hand points away from the turn at {shot.name}')


def main():
    exe, rom = sys.argv[1:3]
    with open(rom, 'rb') as f:
        data = f.read()
    delay = 100 if data[len(data) % 1024 + 0x7fd9] >= 2 else 0
    script = ','.join(f'{f + delay}:{m:#x}' for f, m in SCRIPTS['race'][1])
    switch, end, every = 2700 + delay, 3500 if delay else 4450, 50
    cmd = [exe, rom, '--frames', str(end), '--hash', str(every), '--extra', '72', '--input', script]
    with tempfile.TemporaryDirectory() as tmp:
        chase = ['--behind', '--shots', str(Path(tmp) / 'city'), '--every', str(100 if delay else every)]
        runs = [subprocess.Popen(cmd + extra, stdout=subprocess.PIPE, text=True)
                for extra in (chase, ['--behind-from', str(switch)], [])]
        early, late, side = [p.communicate()[0].splitlines() for p in runs]
        if any(p.returncode for p in runs) or any(len(out) != end // every for out in (early, late, side)):
            sys.exit('incomplete run')
        check_grid(Path(tmp) / f'city_{2800 + delay:05d}.ppm')
        check_start(Path(tmp) / ('city_03300.ppm' if delay else 'city_03200.ppm'))
        check_rail(Path(tmp) / ('city_03500.ppm' if delay else 'city_03600.ppm'), bool(delay))
        if not delay:
            check_landing_and_turn(Path(tmp))
    # One sample before switching and one after the new camera has settled.
    before, after = (switch - 1) // every, switch // every + 1
    if late[:before] != side[:before] or early[before - 1] == side[before - 1] or late[after] == side[after]:
        sys.exit('the camera did not switch during the race')
    for a, b in zip(early[after:], late[after:]):
        if a != b:
            sys.exit(f'city changed with the fade: from the start {a}, switched on later {b}')
    print('same city through the start, continuous guardrail at the roadside')


if __name__ == '__main__':
    main()
