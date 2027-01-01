"""Ride Dr. Ino's Island past the headland and through the village."""
import sys

from chase import check_turn, picture
from lockstep import B, LEFT, RIGHT
from practice import practice


def ride(pal):
    turns = (3392, 3692, 4032, 4332) if pal else (3420, 3778, 4178, 4530)
    for frame in turns:
        yield frame, B | RIGHT
        yield frame + (27 if pal else 32), B
    if not pal:
        # Line up with the narrow crossing after the second pair of huts.
        yield 4635, B | LEFT
        yield 4641, B
        yield 4670, B | RIGHT
        yield 4676, B


def check_ino(tmp, pal):
    def shot(frame):
        return tmp / f'ino_{frame:05d}.ppm'

    def area(pixels, x, y, width, height):
        for row in range(y, y + height):
            for col in range(x, x + width):
                i = (row * 400 + col) * 3
                yield pixels[i:i + 3]

    # Crowns above the raised sand. Palms rooted at sea level leave
    # only a few fronds visible over the edge of the cliff.
    crowns = area(picture(shot(3775)), 35, 22, 125, 94)
    if sum(g > r + 15 and g > b + 22 for r, g, b in crowns) < 950:
        sys.exit('palms below the headland')

    def water(r, g, b):
        return b > g + 50 and b > r + 45

    # The first short ramp rises between two open channels.
    ramp = picture(shot(3900 if pal else 3925))
    for x in (80, 273):
        if sum(water(*c) for c in area(ramp, x, 108, 38, 47)) < 1500:
            sys.exit('obstruction beside the island ramp')
    if sum(r > g + 52 and g > b + 31 and 77 < b < 126
           for r, g, b in area(ramp, 161, 96, 79, 42)) < 1100:
        sys.exit('missing planks on the island ramp')

    # A small inlet cuts into the left bank before the turn. Keep it
    # even where the sand and shallows share the same driving patch.
    bend = shot(4125 if pal else 4175)
    check_turn(bend, right=True)
    shore = picture(bend)
    bank = [next((x for x, c in enumerate(area(shore, 0, y, 160, 1)) if not water(*c)), 160)
            for y in range(140, 184)]
    slope = (bank[-1] - bank[0]) / (len(bank) - 1)
    if min(bank) < 80 or max(bank) > 145 or max(abs(x - bank[0] - i * slope) for i, x in enumerate(bank)) < 8:
        sys.exit('lost the inlet approaching the village')

    # From the east the nearest hut shows its shaded roof. After
    # turning north the two gables face the rider across a clear lane.
    roof = area(picture(shot(4425 if pal else 4500)), 261, 64, 100, 66)
    if sum(145 < r < 195 and r > g + 32 and 20 < g - b < 60 and 60 <= b < 117
           for r, g, b in roof) < 1100:
        sys.exit('missing shaded side of the thatch')
    village = picture(shot(4475 if pal else 4600))
    for x, width in ((44, 108), (181, 38), (244, 108)):
        middle = x == 181
        wall = area(village, x, 107 if middle else 74, width, 33 if middle else 76)
        wood = sum(85 < r < 155 and 52 < g < 102 and 37 < b < 88 and r > g + 22 for r, g, b in wall)
        if (middle and wood > 150) or (not middle and wood < 500):
            sys.exit('misplaced village walls')


if __name__ == '__main__':
    practice('ino', 12, ride, check_ino, end=4900, every=25)
