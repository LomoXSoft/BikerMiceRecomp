"""Ride Crab Hill Island over the summit and through the stake-lined channel."""
import sys

from chase import check_turn, picture
from lockstep import B, LEFT, RIGHT
from practice import practice


def ride(pal):
    if pal:
        turns = (3478, 3630, 3685, 3740, 3800, 3876, 4160, 4525)
        corner, bend, correction = 27, 13, 9
    else:
        turns = (3498, 3670, 3736, 3802, 3872, 3957, 4307, 4731)
        corner, bend, correction = 32, 16, 10
    lengths = (corner, bend, -bend, -correction, correction, corner, corner, corner)
    for frame, length in zip(turns, lengths):
        yield frame, B | (LEFT if length > 0 else RIGHT)
        yield frame + abs(length), B


def check_crab(tmp, pal):
    def shot(frame):
        return tmp / f'crab_{frame:05d}.ppm'

    def area(pixels, left, top, width, height):
        for y in range(top, top + height):
            for x in range(left, left + width):
                i = (400 * y + x) * 3
                yield pixels[i:i + 3]

    # Keep the tide pools along the approach. A bank cut to the coarse
    # driving grid projects to a straight line on this stretch.
    approach = picture(shot(3475 if pal else 3375))
    bank = []
    for y in range(140, 188):
        row = area(approach, 0, y, 155, 1)
        bank.append(next((x for x, (r, g, b) in enumerate(row) if b <= max(r, g) + 55), 155))
    slope = (bank[-1] - bank[0]) / (len(bank) - 1)
    if min(bank) < 15 or max(bank) > 140 or max(abs(x - bank[0] - i * slope) for i, x in enumerate(bank)) < 7:
        sys.exit('lost the uneven shore on the way to Crab Hill')

    summit = picture(shot(3575 if pal else 3500))
    if sum(g > r + 15 and g > b + 22 for r, g, b in area(summit, 0, 0, 400, 130)) < 900:
        sys.exit('missing palms on the summit')

    channel = picture(shot(3750))
    for x in (20, 160, 290):
        posts = sum(r > g + 32 and 68 < b < 119 and 88 < g < b + 60
                    for r, g, b in area(channel, x, 106, 90, 72))
        if (x == 160 and posts > 400) or (x != 160 and posts < 1000):
            sys.exit('stakes missing from a bank or blocking the channel')
    check_turn(shot(4625 if pal else 3900), right=False)

    # On the second half-width jump the boards belong on the left.
    ramp = picture(shot(4125 if pal else 4150))
    for x in (120, 220):
        boards = sum(r > g + 55 and 80 < b < 120 and g > b + 30
                     for r, g, b in area(ramp, x, 143, 50, 53))
        if (x == 120 and boards < 1400) or (x == 220 and boards > 150):
            sys.exit('wooden jump displaced into the clear lane')


if __name__ == '__main__':
    practice('crab', 7, ride, check_crab, end=5000, every=25)
