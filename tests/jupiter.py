"""Ride Jupiter Base from the high straight through the hairpins and back up."""
import sys

from chase import check_turn, picture
from lockstep import B, LEFT, RIGHT
from practice import practice


def ride(pal):
    # Keep close to the outside pipe down the long slope and around
    # the first hairpin, especially in the faster European race.
    turns = ((3538, 3800, 3846, 4025, 4100, 4300, 4346, 4558, 4593, 4828, 4867, 5169) if pal else
             (3586, 3900, 3955, 4170, 4260, 4500, 4555, 4810, 4851, 5134, 5180, 5543))
    for i, frame in enumerate(turns):
        yield frame, B | (LEFT if i in (3, 4, 7, 8) else RIGHT)
        yield frame + (27 if pal else 32), B


def check_jupiter(tmp, pal):
    def shot(frame):
        return tmp / f'jupiter_{frame:05d}.ppm'

    def count(image, box, matches):
        left, top, right, bottom = box
        total = 0
        for y in range(top, bottom):
            for x in range(left, right):
                i = (400 * y + x) * 3
                total += matches(*image[i:i + 3])
        return total

    start = picture(shot(3325 if pal else 3225))
    for left, right, minimum in ((88, 181, 410), (226, 251, 65)):
        if count(start, (left, 165, right, 193), lambda r, g, b: min(r, g) > 225 and b > 212) < minimum:
            sys.exit('short or thin start stripe on Jupiter Base')

    # A bright green face above a darker one follows the pipe between
    # the pale tops of its brackets, even when seen almost end-on.
    for left in (0, 260):
        shaded = 0
        for y in range(110, 216):
            for x in range(left, left + 140):
                i = (400 * y + x) * 3
                r, g, b = start[i:i + 3]
                if g > 178 and r < 135 and g > b + 55:
                    r, g, b = start[i + 9600:i + 9603]
                    shaded += 88 < g < 137 and g > b and g > r + 38
        caps = count(start, (left, 110, left + 140, 224), lambda r, g, b: 216 < r < 227 and r == g and b > 207)
        if shaded < 130 or caps < 380:
            sys.exit('lost the round pipe or bracket tops on the starting deck')

    gantry = picture(shot(3500 if pal else 3400))
    if count(gantry, (88, 0, 224, 55), lambda r, g, b: r > 147 and r > g + 70 and r > b + 28) < 400:
        sys.exit('missing machine or board on the first gantry')
    slope = picture(shot(3750 if pal else 3700))
    if count(slope, (118, 131, 294, 217), lambda r, g, b: 104 < r < 130 and g > 137 and b > 200) < 2550:
        sys.exit('obstructed descent to the bottom straight')
    check_turn(shot(3875 if pal else 3825), right=True)
    elbow = picture(shot(3925))
    if count(elbow, (113, 137, 180, 223), lambda r, g, b: r < 145 and g > r + 22 and g > b + 7) < 990:
        sys.exit('broken outside pipe at the lower hairpin')
    lights = picture(shot(4050 if pal else 4100))
    if count(lights, (93, 142, 323, 223), lambda r, g, b: g > 164 and 167 < r < 190 and b > 238) < 240:
        sys.exit('missing inset lights on the lower straight')
    check_turn(shot(4100 if pal else 4125), right=False)
    climb = picture(shot(4300 if pal else 4350))
    if count(climb, (148, 104, 235, 154), lambda r, g, b: 57 < r < 86 and 89 < g < 106 and 105 < b < 126) < 1210:
        sys.exit('broken surface on the return climb')


if __name__ == '__main__':
    practice('jupiter', 20, ride, check_jupiter, end=5700, every=25)
