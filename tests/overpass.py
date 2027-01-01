"""Ride Broken Overpass from the climb to the staggered wooden ramps."""
import sys

from chase import check_turn, picture
from lockstep import B, LEFT, RIGHT
from practice import practice


def ride(pal):
    # Turn left across the top of the bridge and ease back into the
    # middle of the starting straight after the final right turn.
    frames = ((3372, 3583, 3715, 3825, 4048, 4380, 4475, 4495) if pal else
              (3392, 3642, 3799, 3933, 4177, 4582, 4687, 4710))
    for i, frame in enumerate(frames):
        yield frame, B | (LEFT if i in (2, 6) else RIGHT)
        length = (27 if pal else 32) if i < 6 else (7 if pal else 8)
        yield frame + length, B


def check_overpass(tmp, pal):
    def shot(frame):
        return tmp / f'overpass_{frame:05d}.ppm'

    def area(frame, left, top, right, bottom):
        pixels = picture(shot(frame))
        for y in range(top, bottom):
            for x in range(left, right):
                i = (y * 400 + x) * 3
                yield pixels[i:i + 3]

    # The dashed stripe should be visible down the centre of the deck,
    # with clear asphalt between the lamps and the rider.
    deck = list(area(3750 if pal else 3700, 153, 105, 243, 146))
    if sum(g > 175 and b > g + 15 and g > r + 60 for r, g, b in deck) < 70:
        sys.exit('missing lane markings on the overpass')
    if sum(95 < g < 120 and b > g and g > r + 20 for r, g, b in deck) < 2400:
        sys.exit('obstruction on the bridge')
    check_turn(shot(3775), right=False)
    # Look for the amber rail on both sides of the diagonal corner.
    for left in (148, 212):
        beam = area(3800, left, 94, left + 64, 131)
        if sum(r > 188 and 65 < g < 122 and b < 54 for r, g, b in beam) < 20:
            sys.exit('missing guardrail around the high turn')

    # The dark concrete spans the approach, with room for two seams
    # and a stripe. A second copy of the supports breaks up the slope.
    jump = area(4000, 172, 81, 226, 121)
    if sum(50 < r < 65 and 60 < g < 75 and 75 < b < 90 for r, g, b in jump) < 1550:
        sys.exit('broken concrete jump')

    # The first and middle ramps are in opposite lanes. The European
    # replay takes the middle one and the US replay takes the first.
    other_lane = (4300, 221) if pal else (4375, 125)
    for frame, left in (other_lane, (4350, 175)):
        boards = area(frame, left, 100, left + 50, 140)
        if sum(r >= 130 and r > g + 25 and b >= g for r, g, b in boards) < 400:
            sys.exit(f'missing boards at {frame}')
    clear = 125 if pal else 221
    beside = area(other_lane[0], clear, 100, clear + 50, 140)
    if sum(r >= 130 and r > g + 25 and b >= g for r, g, b in beside) > 160:
        sys.exit('wooden ramp extends into the open lane')


if __name__ == '__main__':
    practice('overpass', 6, ride, check_overpass, end=4950, every=25)
