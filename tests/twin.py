"""Ride both branches of Twin Road City in the chase view."""
import sys

from chase import check_turn, picture
from lockstep import B, LEFT, RIGHT
from practice import practice


def ride(pal, inner=False):
    turns = (3438, 3618, 3688, 3838, 4028) if pal else (3466, 3682, 3766, 3946, 4174)
    if inner:
        turns += (4171, 4220, 4408) if pal else (4346, 4416, 4636)
    else:
        turns += (4172, 4208, 4392) if pal else (4346, 4390, 4610)
    for i, frame in enumerate(turns):
        yield frame, B | (RIGHT if i in (2, 6 if inner else 5) else LEFT)
        yield frame + (27 if pal else 32), B


def area(image, left, top, right, bottom):
    for y in range(top, bottom):
        for x in range(left, right):
            i = (y * 400 + x) * 3
            yield image[i:i + 3]


def check_outer(tmp, pal):
    def shot(frame):
        return tmp / f'twin_{frame:05d}.ppm'

    check_turn(shot(3700 if pal else 3650), right=False)
    check_turn(shot(4275 if pal else 4325), right=True)

    # Look across the joined beams at the last bend, after the jump.
    frame, left, right = (4500, 235, 370) if pal else (4625, 245, 335)
    bend = picture(shot(frame))
    covered = sum(any(b >= r + 16 and r >= g + 10 for r, g, b in area(bend, x, 102, x + 1, 169))
                  for x in range(left, right))
    if covered < (right - left) * 0.95:
        sys.exit('gap in the guardrail around the final bend')

    # The US rider jumps. The European rider stays on the asphalt
    # to the left of the ramp. Both need a clear view past the lip.
    def boards(image, left, right):
        return sum(r > 177 and 95 < g < 149 and g < b < 154
                   for r, g, b in area(image, left, 116, right, 169))

    frame, edge = (4375, 220) if pal else (4475, 180)
    jump = picture(shot(frame))
    if boards(jump, edge, edge + 80) < 1500 or boards(jump, edge - 60, edge) > 60:
        sys.exit('misplaced half-width jump')
    if boards(picture(shot(frame + 50)), 125, 295) > 50:
        sys.exit('wooden jump obscures the return straight')


def check_inner(tmp, pal):
    frame = 4400 if pal else 4500
    street = picture(tmp / f'twin_inner_{frame:05d}.ppm')
    # The narrow edges of the planks are shaded, with gaps between
    # the broken boards. The green brick fronts stand across the road.
    edges = sum(28 <= r <= 36 and r == g and 40 <= b <= 48
                for r, g, b in area(street, 270, 110, 365, 190))
    walls = sum(78 < r < 158 and g > r and g > b + 18
                for r, g, b in area(street, 42, 50, 125, 150))
    if edges < 100 or walls < 3200:
        sys.exit('missing timber edges or boarded walls on the inner straight')
    # A neighbouring wall in the isometric picture must not appear
    # as a detached strip above the roofline.
    left = 120 if pal else 80
    if sum(r < 80 and g < 80 and b < 96 for r, g, b in area(street, left, 21, left + 40, 48)) > 20:
        sys.exit('wall fragments in the sky above the inner straight')
    dirt = sum(r > 128 and r > g + 18 and g > b + 16
               for r, g, b in area(street, 135, 120, 270, 182))
    if dirt < 500:
        sys.exit('missing dirt patches on the inner straight')


if __name__ == '__main__':
    practice('twin', 16, ride, check_outer, end=4900, every=25)
    practice('twin_inner', 16, lambda pal: ride(pal, inner=True), check_inner, end=4900, every=25)
