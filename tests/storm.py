"""Ride Desert Storm from the raised start through the jumps and back."""
import sys

from chase import check_turn, picture
from lockstep import B, LEFT, RIGHT
from practice import practice


def ride(pal):
    # The European run catches the boost on the back straight.
    turns = ((3386, 3443, 3560, 3591, 3800, 4027, 4336, 4560) if pal else
             (3412, 3478, 3632, 3670, 3932, 4374, 4735, 4980))
    for i, frame in enumerate(turns):
        yield frame, B | (RIGHT if i < 2 else LEFT)
        yield frame + (27 if pal else 32), B


def check_storm(tmp, pal):
    def shot(frame):
        return tmp / f'storm_{frame:05d}.ppm'

    def count(image, box, matches):
        left, top, right, bottom = box
        total = 0
        for y in range(top, bottom):
            for x in range(left, right):
                i = (400 * y + x) * 3
                total += matches(*image[i:i + 3])
        return total

    def green(r, g, b):
        return r < 80 and g > 75 and g > r + 15 and g > b + 5

    def metal(r, g, b):
        return 145 <= r < 185 and 130 < g < 175 and b < 108 and g > b + 50

    start = picture(shot(3300 if pal else 3200))
    for box in ((52, 46, 125, 155), (245, 44, 297, 157)):
        if count(start, box, green) < 160:
            sys.exit('missing goal post on the raised deck')
    for box in ((33, 133, 142, 209), (258, 124, 362, 202)):
        if count(start, box, lambda r, g, b: r > 213 and g > 180 and b > 132 and r > b + 14) < 400:
            sys.exit('broken coping beside the start stripe')
    check_turn(shot(3475 if pal else 3375), right=True)
    check_turn(shot(3650 if pal else 3600), right=False)

    # A detached banner used to sit below the tops of the poles.
    banner = picture(shot(3925 if pal else 4325))
    if pal:
        cloth = count(banner, (292, 40, 400, 105), lambda r, g, b: b > r + 48 and b > g + 24)
    else:
        cloth = count(banner, (292, 40, 400, 105), lambda r, g, b: r > 175 and g < 72 and b < 96)
    if cloth < 400:
        sys.exit('banner dropped below its posts')

    # The long metal climb beyond the boost used to have diagonal
    # streaks of dirt and raised deck cutting across its surface.
    climb = picture(shot(4175 if pal else 4450))
    if count(climb, (157, 110, 241, 130), metal) < 1150:
        sys.exit('broken metal ramp after the boost')
    hill = picture(shot(4275 if pal else 4550))
    for x in (140, 229):
        if count(hill, (x, 130, x + 30, 170), metal) < 830:
            sys.exit('missing side of the double-height climb')

    # Look for the pale top immediately above the teal shaft. A flat
    # strip still has the green outlines, but none of the tops.
    def pickets(image, left):
        tops = 0
        for y in range(97, 180):
            for x in range(left, left + 110):
                i = (400 * y + x) * 3
                r, g, b = image[i:i + 3]
                if 73 < r < 128 and g > 183 and g == b:
                    r, g, b = image[i + 1200:i + 1203]
                    tops += r == 0 and 94 < g < 180 and g == b
        if tops < 4 or count(image, (left, 97, left + 110, 180), green) < 100:
            sys.exit('missing or flat roadside pickets')

    pickets(picture(shot(4350 if pal else 4650)), 285)
    straight = picture(shot(4525 if pal else 4900))
    for x in (26, 285):
        pickets(straight, x)
    finish = picture(shot(4750 if pal else 5100))
    tiles = (111, 150, 171, 185)
    if (count(finish, tiles, lambda r, g, b: r > 200 and g > 182 and b < 145 and r - g < 30) < 400 or
            count(finish, tiles, lambda r, g, b: r > 205 and g > 184 and b > 157 and r - g < 36) < 400):
        sys.exit('missing chequered ramp back to the start')


if __name__ == '__main__':
    practice('storm', 9, ride, check_storm, end=5225, every=25)
