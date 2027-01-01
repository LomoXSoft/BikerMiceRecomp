"""Ride Moon Base under the gantries and across the boost jump."""
import sys

from chase import check_start, check_turn, picture
from lockstep import B, LEFT
from practice import practice


def ride(pal):
    for frame in ((3375, 3615, 3954, 4190) if pal else (3397, 3680, 4083, 4363)):
        yield frame, B | LEFT
        yield frame + (27 if pal else 32), B


def check_moon(tmp, pal):
    check_start(tmp / ('moon_03300.ppm' if pal else 'moon_03200.ppm'))

    def shot(frame):
        return tmp / f'moon_{frame:05d}.ppm'

    def row(data, y, start, end):
        for x in range(start, end):
            i = (400 * y + x) * 3
            yield data[i:i + 3]

    # The US gantry carries a pink machine. The European one has
    # a red board. In both cases the blue deck continues beneath it.
    first = picture(shot(3525 if pal else 3450))
    arm = (rgb for y in range(14, 82) for rgb in row(first, y, 133, 264))
    if pal:
        visible = sum(r > 155 and r > b + 48 and r > g + 45 for r, g, b in arm) > 160
    else:
        visible = sum(r > 130 and r > g + 36 and b > g + 25 for r, g, b in arm) > 700
    if not visible:
        sys.exit('missing overhead gantry')
    if sum(b > g + 25 and g > r + 22 for y in range(103, 141) for r, g, b in row(first, y, 155, 244)) < 2100:
        sys.exit('broken road beneath the gantry')

    # Follow the green pipe on both edges of the back straight.
    # The brackets hide the pipe for a few rows at each post.
    straight = picture(shot(3825 if pal else 3775))
    for x in (20, 260):
        seen = sum(any(g > r + 15 and g > b + 17 for r, g, b in row(straight, y, x, x + 120))
                   for y in range(85, 189))
        # A flat strip can reach the same height while losing almost
        # all its width. Check the visible pipe between the brackets.
        green = sum(g > r + 15 and g > b + 17 for y in range(110, 205)
                    for r, g, b in row(straight, y, x - 10, x + 120))
        if seen < 55 or green < 580:
            sys.exit('missing or flattened rail on the back straight')
    check_turn(shot(3675 if pal else 4075), right=False)

    jump = picture(shot(4375 if pal else 4475))
    if sum(r > 200 and r > b + 80 and g > b + 20 for y in range(102, 164)
           for r, g, b in row(jump, y, 128, 238)) < 300:
        sys.exit('missing boost arrows on the approach to the jump')


if __name__ == '__main__':
    practice('moon', 5, ride, check_moon, end=4650, every=25)
