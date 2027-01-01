"""Jump across two rows of currents, hit the spikes and return through the arch."""
import sys

from chase import check_turn, picture
from lockstep import B, LEFT, RIGHT
from practice import practice


def ride(pal):
    turns = ((3421, 3656, 3793, 4106, 4207, 4452, 4556, 4585, 4784, 5235) if pal else
             (3453, 3735, 3894, 4231, 4348, 4642, 4771, 4805, 5052, 5571))
    for i, frame in enumerate(turns):
        yield frame, B | (RIGHT if 3 <= i <= 5 else LEFT)
        yield frame + (27 if pal else 32), B


def check_across(tmp, pal):
    def shot(frame):
        return tmp / f'across_{frame:05d}.ppm'

    def count(image, box, matches):
        left, top, right, bottom = box
        total = 0
        for y in range(top, bottom):
            for x in range(left, right):
                i = (400 * y + x) * 3
                total += matches(*image[i:i + 3])
        return total

    def yellow(r, g, b):
        return r > 208 and g > 195 and b < 154

    def brick(r, g, b):
        return b > r + 15 and r > g + 15 and r > 90

    def concrete(r, g, b):
        return 111 < r < 166 and r <= g < r + 15 and g == b

    def current(r, g, b):
        return r > 176 and r > g + 23 and g > 120 and g > b + 11 and b > 89

    start = picture(shot(3325 if pal else 3225))
    if count(start, (68, 162, 156, 185), yellow) < 400 or count(start, (218, 162, 258, 185), yellow) < 110:
        sys.exit('short or thin start stripe on Across the Drain')
    for x in (0, 288):
        if count(start, (x, 90, x + 112, 218), lambda r, g, b: r > 90 and g > 103 and g > b + 65 and g > r + 5) < 220:
            sys.exit('missing pipe along the starting straight')
        if count(start, (x, 73, x + 112, 176), brick) < 330:
            sys.exit('missing brick wall beside the rider')
    check_turn(shot(3500 if pal else 3400), right=False)
    check_turn(shot(4200), right=True)

    # Check the first launch as the wheels clear the edge.
    # The channel begins beyond the lip and must not show through it.
    launch = picture(shot(3650 if pal else 3600))
    lip = (149, 204, 258, 224) if pal else (158, 172, 244, 204)
    if count(launch, lip, current) > 40 or count(launch, lip, concrete) < 1300:
        sys.exit('water through the first ramp')
    if count(picture(shot(4375 if pal else 4450)), (112, 113, 280, 207), concrete) < 5000:
        sys.exit('missing second ramp')
    if count(picture(shot(4400 if pal else 4475)), (65, 20, 334, 55), brick) < 950:
        sys.exit('low ceiling over the jump')

    lane = picture(shot(3650 if pal else 3625))
    if count(lane, (0, 65, 161, 182), lambda r, g, b: min(r, b) > 207 and g > 223) < 880:
        sys.exit('missing spike points on the left')
    if count(lane, (256, 66, 388, 191), yellow) < 90:
        sys.exit('missing drain bars on the right')
    for frame in ((3700, 4000, 4425, 5100) if pal else (3675, 4000, 4500, 5300)):
        if count(picture(shot(frame)), (80, 103, 335, 220), current) < 5000:
            sys.exit(f'missing current at {frame}')

    rescue = picture(shot(4100))
    claw = count(rescue, (168, 53, 255, 140), lambda r, g, b: r > 115 and abs(r - g) < 12 and abs(g - b) < 13)
    bike = count(rescue, (166, 120, 253, 196), lambda r, g, b: b > r + 63 and b > g + 34 and b > 125)
    if claw < 650 or bike < 140:
        sys.exit('claw separated from the rider at the spike wall')

    arch = picture(shot(4975 if pal else 5150))
    if count(arch, (96, 26, 308, 130), lambda r, g, b: r <= 51 and r + 18 < g < 85 and b <= 88) < 3200:
        sys.exit('missing masonry over the return lane')
    if count(arch, (161, 108, 233, 143), lambda r, g, b: 56 <= r < 80 and g > r + 21 and g > b + 11) < 1650:
        sys.exit('road blocked under the arch')
    if pal:
        sign = picture(shot(5050))
        if count(sign, (310, 85, 398, 178), lambda r, g, b: b > 95 and b > g + 44 and b > r + 42) < 950:
            sys.exit('truncated wall sign after the arch')
    if count(picture(shot(5550 if pal else 5850)), (88, 115, 310, 197), yellow) < 210:
        sys.exit('missing stripe on the return to the start')


if __name__ == '__main__':
    practice('across', 23, ride, check_across, end=5900, every=25)
