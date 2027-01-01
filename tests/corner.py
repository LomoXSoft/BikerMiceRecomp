"""Ride a lap of Corner Corner and take a different jump in each region."""
import sys

from chase import check_turn, picture
from lockstep import B, LEFT, RIGHT
from practice import practice


def ride(pal):
    turns = ((3415, 3613, 3752, 3866, 4041, 4259, 4319, 4341, 4389) if pal else
             (3458, 3694, 3881, 4001, 4215, 4470, 4544, 4574, 4632))
    quarter = 27 if pal else 32
    for i, frame in enumerate(turns):
        yield frame, B | (LEFT if i in (2, 7) else RIGHT)
        # Two 45 degree turns around the diagonal on the way home.
        length = (quarter + 1) // 2 if i == 5 else quarter // 2 if i == 6 else quarter
        yield frame + length, B


def check_corner(tmp, pal):
    def shot(frame):
        return tmp / f'corner_{frame:05d}.ppm'

    def column(pixels, x, top, bottom):
        for y in range(top, bottom):
            i = (400 * y + x) * 3
            yield pixels[i:i + 3]

    # Follow the blue face around the outside of turn one. Detached
    # posts or overlapping flat sprites leave gaps between the bays.
    frame, left, right = (3525, 30, 174) if pal else (3450, 99, 227)
    bend = picture(shot(frame))
    covered = sum(any(b > r + 15 and b > g + 18 for r, g, b in column(bend, x, 90, 169))
                  for x in range(left, right))
    if covered < (right - left) * 0.95:
        sys.exit(f'broken outer guardrail at {frame}')

    # The European rider takes the right jump. The US rider stays
    # on the cobbles until the left jump, then clears the lip.
    def boards(pixels, start):
        return sum(r > 177 and 95 < g < 149 and g < b < 154
                   for x in range(start, start + 40) for r, g, b in column(pixels, x, 125, 169))

    ramps = ((3550, 155, 80), (3600, 125, 230)) if pal else ((3500, 230, 155), (3550, 155, 230))
    for frame, ramp, road in ramps:
        pixels = picture(shot(frame))
        if boards(pixels, ramp) < 700 or boards(pixels, road) > 50:
            sys.exit(f'misplaced wooden jump at {frame}')

    # The narrow, shaded edges of the palings remain visible when
    # looking along the left side of the street.
    fence = picture(shot(3650))
    if sum(50 < r < 101 and 24 <= g < 40 and b < 24
           for x in range(60, 155) for r, g, b in column(fence, x, 118, 213)) < 100:
        sys.exit('missing sides on the timber fence')
    check_turn(shot(3825 if pal else 3850), right=False)
    check_turn(shot(4125 if pal else 4175), right=True)


if __name__ == '__main__':
    practice('corner', 11, ride, check_corner, end=4850, every=25)
