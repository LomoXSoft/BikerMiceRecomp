"""Ride Two & Five over the tables, past the spikes and back over the ridge jumps."""
import sys

from chase import check_turn, picture
from lockstep import B, LEFT, RIGHT
from practice import practice


def ride(pal):
    # The European run catches the boost on the way up the east straight.
    turns = ((3373, 3542, 3880, 3938, 4151, 4196, 4408, 4607, 4820, 4880, 5095, 5165) if pal else
             (3388, 3590, 3996, 4066, 4321, 4375, 4630, 4868, 5264, 5342, 5608, 5689))
    for i, frame in enumerate(turns):
        yield frame, B | (RIGHT if i in (4, 5, 10, 11) else LEFT)
        yield frame + (27 if pal else 32), B


def check_two_five(tmp, pal):
    def shot(frame):
        return tmp / f'two_five_{frame:05d}.ppm'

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
    for left, right, minimum in ((95, 177, 270), (222, 256, 110)):
        if count(start, (left, 158, right, 181), lambda r, g, b: r > 220 and g > 220 and 166 < b < 201) < minimum:
            sys.exit('finish checks too thin or short on Two & Five')
    check_turn(shot(3475 if pal else 3375), right=False)
    check_turn(shot(4225 if pal else 4275), right=True)

    # A pale cap immediately above the pink stripe distinguishes the
    # round posts on the first straight from an upright flat picture.
    posts = picture(shot(3525 if pal else 3450))
    caps = 0
    for y in range(110, 211):
        for x in range(256, 385):
            i = (y * 400 + x) * 3
            r, g, b = posts[i:i + 3]
            if r > 230 and 175 < g < 200 and b > 204:
                r, g, b = posts[i + 1200:i + 1203]
                caps += r > 220 and 135 < g < 161 and b > 178
    if caps < 4:
        sys.exit('missing picket tops on the outside of the bend')

    boost = picture(shot(3700 if pal else 3675))
    for x in (71, 210):
        if count(boost, (x, 110, x + 107, 208), lambda r, g, b: min(r, b) > g + 40) < 120:
            sys.exit('missing boost strip on the approach to the tables')
    ramp = picture(shot(3725 if pal else 3700))
    for x in (109, 224):
        if count(ramp, (x, 117, x + 67, 140), lambda r, g, b: r > 151 and r > g + 38) > 24:
            sys.exit('dirt striped across the metal ramp')

    # Sample up the shaded faces on the right, then the lit ones on
    # the left. Flat teeth break up into short diagonal streaks.
    first = 4375 if pal else 4450
    height = (0, 3, 6, 9)
    if count(picture(shot(first)), (270, 135, 398, 210),
             lambda r, g, b: r < 130 and b > g + 30 and r > g + 36, height) < 165:
        sys.exit('missing raised spikes on the right')
    if count(picture(shot(first + 25)), (38, 135, 153, 210),
             lambda r, g, b: r > 227 and 95 < b < 126 and g > 163, height) < 55:
        sys.exit('missing raised spikes on the left')

    landing = picture(shot(4875 if pal else 5175))
    for x in (142, 219):
        if count(landing, (x, 125, x + 32, 172), lambda r, g, b: r > g + 56 and g > b + 35) < 630:
            sys.exit('obstructed landing after the ridge jumps')
    stand = picture(shot(4925 if pal else 5275))
    if count(stand, (227, 86, 301, 126), lambda r, g, b: 165 <= r < 200 and 103 < g < 142 and 57 < b < 100) < 1500:
        sys.exit('open wall on the timber stand')

    # Approaching the narrow table, both rails should show a sunlit
    # top and a shaded end. A single vertical strip has no end face.
    table = picture(shot(5075 if pal else 5450))
    ends = ((86, 126), (256, 301)) if pal else ((48, 98), (236, 271))
    y = 134 if pal else 143
    for left, right in ends:
        cap = count(table, (left, y - 19, right, y), lambda r, g, b: r > 225 and 203 < g < 225 and 94 < b < 120)
        end = count(table, (left, y, right, y + 12), lambda r, g, b: 155 < r < 200 and 153 < g < 202 and 113 < b < g - 25)
        if cap < 110 or end < 56:
            sys.exit('flat or missing barrier on the narrow table')


if __name__ == '__main__':
    practice('two_five', 19, ride, check_two_five, end=5950, every=25)
