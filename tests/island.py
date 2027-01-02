#!/usr/bin/env python3
"""Ride the first island from the start to the channel in practice mode."""
import sys

from chase import check_start, check_turn, picture
from lockstep import B, RIGHT
from practice import practice


def check_island(tmp, pal):
    check_start(tmp / ('island_03300.ppm' if pal else 'island_03200.ppm'))

    if pal:
        # On impact the bike rolls backwards without turning. The rocky
        # shoreline above the rider should stay in view across the bounce.
        before, after = [picture(tmp / f'island_{f:05d}.ppm') for f in (4466, 4468)]
        change = 0
        for y in range(99, 150):
            start = (400 * y + 80) * 3
            end = (400 * y + 295) * 3
            change += sum(abs(a - b) for a, b in zip(before[start:end], after[start:end]))
        if change > 25 * 215 * 51 * 3:
            sys.exit('camera turned around during the island rebound')

    # Just before the first rise, the patch beside the rear wheel is sand.
    # Cutting through the clifftop to see the rider used to expose timber.
    pixels = picture(tmp / 'island_03850.ppm')
    sand = 0
    for y in range(193, 203):
        for x in range(166, 185):
            i = (400 * y + x) * 3
            r, g, b = pixels[i:i + 3]
            sand += r > 220 and g > 170 and b < 70
    if sand < 150:
        sys.exit('the chase camera cuts into the sand')

    # Both banks should bend away from a straight line in this view.
    # The left edge is visible below the palm leaves, the right beyond the sand.
    def sea(x, y):
        i = (400 * y + x) * 3
        r, g, b = pixels[i:i + 3]
        return b > r + 55 and b > g + 40

    def bend(edge):
        slope = (edge[-1] - edge[0]) / (len(edge) - 1)
        return max(abs(x - edge[0] - slope * i) for i, x in enumerate(edge))

    grass = [sum(sea(x, y) for x in range(65)) for y in range(146, 173)]
    rocks = [next((x for x in range(250, 340) if sea(x, y)), 340) for y in range(156, 206)]
    if not 400 < sum(grass) < 1250 or bend(grass) < 4:
        sys.exit('lost the inlets under the palms')
    if 340 in rocks or bend(rocks) < 4:
        sys.exit('lost the uneven waterline along the rocks')
    if not pal:
        check_turn(tmp / 'island_04125.ppm', right=True)

    # Water between the posts, with a row of wooden stakes on each bank.
    pixels = picture(tmp / ('island_04325.ppm' if pal else 'island_04400.ppm'))
    for start in (40, 280):
        wood = 0
        for y in range(138, 183):
            for x in range(start, start + 80):
                i = (400 * y + x) * 3
                r, g, b = pixels[i:i + 3]
                wood += r > g + 15 and g > b + 18 and b > 45
        if wood < 450:
            sys.exit('missing stakes along the channel')


def ride(pal):
    for turn in ((3340, 3708, 4008) if pal else (3356, 3800, 4156)):
        yield turn, B | RIGHT
        yield turn + (27 if pal else 32), B


if __name__ == '__main__':
    practice('island', 2, ride, check_island, end=4400, every=25)
