"""Ride Black Walls from the lower bends to the drains and back down."""
import sys

from chase import check_turn, picture
from lockstep import B, LEFT, RIGHT
from practice import practice


def ride(pal):
    # Stay on the dry side of the long channels. Cut across all three
    # streams at the bottom of the U, a bike length clear of the drop.
    turns = ((3396, 3448, 3511, 3557, 3626, 3839, 4183, 4237, 4470, 4540, 4805, 4974) if pal else
             (3421, 3484, 3565, 3620, 3706, 3959, 4366, 4431, 4710, 4797, 5114, 5315))
    for i, frame in enumerate(turns):
        yield frame, B | (RIGHT if i in (1, 3, 8, 9) else LEFT)
        yield frame + (27 if pal else 32), B


def check_black(tmp, pal):
    def shot(frame):
        return tmp / f'black_{frame:05d}.ppm'

    def count(image, box, matches):
        left, top, right, bottom = box
        total = 0
        for y in range(top, bottom):
            for x in range(left, right):
                i = (y * 400 + x) * 3
                total += matches(*image[i:i + 3])
        return total

    def road(r, g, b):
        return r < 105 and b > r + 45 and g > r + 30 and b > g + 15

    def yellow(r, g, b):
        return r > 215 and g > 215 and b < 149

    start = picture(shot(3325 if pal else 3225))
    if count(start, (68, 162, 156, 185), yellow) < 400 or count(start, (218, 162, 258, 185), yellow) < 110:
        sys.exit('finish dashes too thin or short on Black Walls')
    check_turn(shot(3475 if pal else 3375), right=False)
    check_turn(shot(4550 if pal else 4675), right=True)

    # Two low arches, then the five on the upper straight. Check the
    # brickwork above the opening and the clear lane underneath it.
    arches = ((3600, 3700, 4050, 4075, 4100, 4125, 4150) if pal else
              (3550, 3675, 4100, 4125, 4150, 4200, 4225))
    for frame in arches:
        image = picture(shot(frame))
        if count(image, (98, 25, 302, 80), lambda r, g, b: r < 80 and g > r + 22 and 75 <= g < 132 and g > b) < 2600:
            sys.exit(f'missing arch at {frame}')
        if count(image, (167, 113, 232, 140), road) < 1100:
            sys.exit(f'blocked lane under the arch at {frame}')

    climb = picture(shot(3825))
    for x in (0, 310):
        if count(climb, (x, 90, x + 90, 210), lambda r, g, b: r > 140 and r > g + 85 and r > b + 52) < 185:
            sys.exit('missing pipe on the climb')
    if count(climb, (145, 100, 255, 180), lambda r, g, b: 117 <= r <= 145 and g > r + 22 and g > b + 13) < 4300:
        sys.exit('break in the first slope')

    stream = picture(shot(4500 if pal else 4550))
    if count(stream, (210, 120, 348, 215), lambda r, g, b: abs(r - g) < 26 and r >= 100 and g <= b < 237) < 5100:
        sys.exit('missing current beside the rider')
    grate = picture(shot(4900 if pal else 5100))
    x = 139 if pal else 155
    box = (x, 94, x + 34, 117)
    if (count(grate, box, lambda r, g, b: max(r, g, b) < 75) < 145 or
            count(grate, box, lambda r, g, b: r > 118 and g > 145 and g > b + 35) < 110):
        sys.exit('missing barred opening at the head of the current')

    crest = picture(shot(4975 if pal else 5200))
    if count(crest, (150, 55, 250, 91), lambda r, g, b: r < 76 and g < 62 and b < 85) < 2950:
        sys.exit('roof did not descend with the road')
    if count(picture(shot(5025 if pal else 5250)), (167, 113, 232, 140), road) < 760:
        sys.exit('lost the landing on the descent')


if __name__ == '__main__':
    practice('black', 18, ride, check_black, end=5500, every=25)
