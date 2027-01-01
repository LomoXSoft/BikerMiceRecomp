"""Ride Crown Circuit from the starting spur over the bank and back past the goal."""
import sys

from chase import check_turn, picture
from lockstep import B, LEFT, RIGHT
from practice import practice


def ride(pal):
    # The short countersteers thread the alternating gravel corners
    # on the back straight. The long turns at each end are 90 degrees.
    quarter = 27 if pal else 32
    frames = ((3506, 3600, 3732, 3787, 3998, 4050, 4081, 4102, 4115, 4150, 4177,
               4219, 4247, 4289, 4316, 4350, 4636, 4737, 4890) if pal else
              (3553, 3665, 3820, 3881, 4136, 4200, 4236, 4264, 4281, 4322, 4354,
               4404, 4437, 4487, 4519, 4559, 4895, 5015, 5190))
    lengths = (quarter,) * 5 + (4, 4) + (6,) * 8 + (quarter,) * 3 + (6,)
    for frame, direction, length in zip(frames, 'RRLLL' 'LR' 'LRRLLRRL' 'LLLL', lengths):
        yield frame, B | (LEFT if direction == 'L' else RIGHT)
        yield frame + length, B


def check_crown(tmp, pal):
    def shot(frame):
        return tmp / f'crown_{frame:05d}.ppm'

    def count(image, box, matches, offsets=(0,)):
        left, top, right, bottom = box
        total = 0
        for y in range(top, bottom - offsets[-1]):
            for x in range(left, right):
                i = (y * 400 + x) * 3
                if all(matches(*image[i + d * 1200:i + d * 1200 + 3]) for d in offsets):
                    total += 1
        return total

    start = picture(shot(3325 if pal else 3225))
    for x in (45, 103, 220):
        if count(start, (x, 155, x + 55, 184), lambda r, g, b: min(r, g, b) > 210) < 175:
            sys.exit('missing checks across the starting spur')
    check_turn(shot(3575 if pal else 3525), right=True)
    check_turn(shot(4300 if pal else 4375), right=False)

    # The shaded sides of raised teeth run vertically. The diagonal
    # hatching printed on the plates has no such runs.
    height = (0, 3, 6, 9)
    spikes = picture(shot(3650 if pal else 3600))
    if count(spikes, (204, 120, 278, 215), lambda r, g, b: r < 80 and g < 55 and b < 55, height) < 8:
        sys.exit('flat spikes at the foot of the bank')
    bank = picture(shot(3675 if pal else 3625))
    if count(bank, (143, 150, 171, 205), lambda r, g, b: r > 184 and g > 151 and 77 < b < g - 4) < 1200:
        sys.exit('cut into the bank alongside the bike')

    east = picture(shot(4000 if pal else 4025))
    west = picture(shot(4675 if pal else 4825))
    for deck in (east, west):
        for x in (32, 233):
            if count(deck, (x, 117, x + 130, 205), lambda r, g, b: r > 225 and g > 211 and b > 196) < 340:
                sys.exit('missing rail cap along the raised straight')
    if count(east, (153, 122, 238, 183), lambda r, g, b: min(r, b) > g + 40) < 80:
        sys.exit('missing boost on the raised deck')

    # The goal is on the west jump, separate from the checkered start.
    approach = picture(shot(4500 if pal else 4625))
    if count(approach, (279, 103, 400, 213), lambda r, g, b: g > r + 70 and b > r + 65, height) < 150:
        sys.exit('missing striped posts on the approach to the goal')
    goal = picture(shot(4525 if pal else 4650))
    for x in (65, 245):
        if count(goal, (x, 45, x + 84, 155), lambda r, g, b: g > r + 52 and b > r + 40 and g > 90, height) < 8:
            sys.exit('goal post missing from the side of the ramp')
    banner = picture(shot(4750 if pal else 4900))
    if count(banner, (28, 32, 147, 127), lambda r, g, b: b > g + 49 and b > 170) < 350:
        sys.exit('missing banner at the last bend')


if __name__ == '__main__':
    practice('crown', 24, ride, check_crown, end=5225, every=25)
