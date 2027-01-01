"""Ride Creek Island over both bridges and along the lower channel."""
import sys

from chase import check_turn, picture
from lockstep import B, LEFT, RIGHT
from practice import practice


def ride(pal):
    # The US rider takes the two left jumps. The European rider
    # follows the other side of the channel and takes the middle one.
    turns = ((3365, 3674, 3982, 4195, 4250, 4416, 4663, 4891, 5058, 5125) if pal else
             (3383, 3757, 4122, 4375, 4452, 4626, 4907, 5163, 5367, 5447))
    for i, frame in enumerate(turns):
        yield frame, B | (LEFT if 5 <= i <= 7 else RIGHT)
        yield frame + (27 if pal else 32), B


def check_creek(tmp, pal):
    def shot(frame):
        return tmp / f'creek_{frame:05d}.ppm'

    def area(image, left, top, right, bottom):
        for y in range(top, bottom):
            for x in range(left, right):
                i = (y * 400 + x) * 3
                yield image[i:i + 3]

    # Check both ends of the finish line beyond the original short
    # stripe. Each end needs enough of both colours to read at speed.
    start = picture(shot(3325 if pal else 3225))
    for x in (106, 238):
        end = list(area(start, x, 158, x + 20, 182))
        brown = sum(100 < r < 183 and 55 < g <= 110 and b <= 46 for r, g, b in end)
        cream = sum(r > 235 and g > 200 and b > 175 and r > g + 18 for r, g, b in end)
        if brown < 120 or cream < 60:
            sys.exit('finish line too short or thin on Creek Island')

    # The two decks run at right angles to each other. Keep the
    # planks continuous on each side of the rider.
    for frame in (3600, 3950 if pal else 3925):
        deck = picture(shot(frame))
        if sum(r > 210 and g > 160 and g > b + 28 and r > g + 18
               for r, g, b in area(deck, 160, 118, 240, 181)) < 3200:
            sys.exit(f'break in the wooden bridge at {frame}')

    # Palms rise above the bend between the bridges. Roots at sea
    # level leave the entire top of this view empty.
    bend = picture(shot(3750))
    if sum(g >= r and g > b + 55 for r, g, b in area(bend, 25, 20, 310, 82)) < 950:
        sys.exit('palms below the headland')
    check_turn(shot(4050 if pal else 4100), right=True)

    # After the descent the shallows run into a small inlet. A false
    # upper deck here raises a square block of sand in the water.
    inlet = picture(shot(4275 if pal else 4350))
    if sum(r >= 155 and g < 150 and b > g for r, g, b in area(inlet, 120, 131, 140, 143)) < 195:
        sys.exit('obstruction in the shallows after the descent')
    check_turn(shot(4500 if pal else 4625), right=False)

    # Look for the pale boards on the correct side at each take-off.
    jumps = ((4575, 120, 240), (4625, 160, 80), (4650, 120, 240)) if pal else (
             (4675, 200, 120), (4750, 240, 120), (4800, 160, 260))
    for frame, ramp, water in jumps:
        image = picture(shot(frame))
        for x in (ramp, water):
            boards = sum(r > 245 and g > 204 and b > 152 and r > g + 15
                         for r, g, b in area(image, x, 120, x + 40, 172))
            if (x == ramp and boards < 800) or (x == water and boards > 80):
                sys.exit(f'displaced ramp in the channel at {frame}')

    # Both rows of stakes are visible from below the first bridge.
    # The piles of the bridge stand behind the stakes on the right.
    channel = picture(shot(4850 if pal else 5075))
    for x, minimum in ((80, 750), (240, 850)):
        stakes = sum(r > g + 35 and g > 115 and b > 75 and g > b + 12
                     for r, g, b in area(channel, x, 112, x + 40, 177))
        if stakes < minimum:
            sys.exit('missing stakes along the return channel')


if __name__ == '__main__':
    practice('creek', 17, ride, check_creek, end=5700, every=25)
