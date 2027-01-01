"""Follow Silent Circuit from the launch spur through the infield and back."""
import sys

from chase import check_turn, picture
from lockstep import B, LEFT, RIGHT
from practice import practice


def ride(pal):
    # Round the bank, descend the three jumps and hug the banner side
    # of the high terrace before turning back across the infield.
    turns = ((3590, 3626, 3986, 4344, 4700, 4875, 5030, 5140, 5220, 5430) if pal else
             (3645, 3688, 4114, 4540, 4970, 5180, 5370, 5500, 5600, 5850))
    for i, frame in enumerate(turns):
        yield frame, B | (RIGHT if i < 7 else LEFT)
        yield frame + (27 if pal else 32), B


def check_silent(tmp, pal):
    def shot(frame):
        return tmp / f'silent_{frame:05d}.ppm'

    def count(image, box, matches):
        x, y, w, h = box
        total = 0
        for row in range(y, y + h):
            for col in range(x, x + w):
                i = (row * 400 + col) * 3
                total += matches(*image[i:i + 3])
        return total

    def purple(r, g, b):
        return r < 125 and g < 85 and b > r

    def cloth(r, g, b):
        return b > g + 55 and b > r + 70 if pal else r < 35 and g > 145 and b > 145

    start = picture(shot(3425 if pal else 3325))
    if count(start, (116, 144, 56, 70), purple) < 40:
        sys.exit('missing start stripe on the launch spur')

    # Bright blue caps catch the light above the dark sides of the posts.
    posts = picture(shot(3600 if pal else 3550))
    edge = (10, 104, 96, 98)
    if (count(posts, edge, lambda r, g, b: 70 < r < 130 and g > 180 and b > 220) < 10 or
            count(posts, edge, lambda r, g, b: r < 12 and 78 < g < 120 and b > 145) < 55):
        sys.exit('flat or missing pickets beside the dirt jumps')

    turn = shot(3650 if pal else 3600)
    check_turn(turn, right=True)
    bank = picture(turn)
    if count(bank, (185, 40, 120, 21), purple) < 180 or count(bank, (236, 20, 60, 24), cloth) < 140:
        sys.exit('missing crest fence or banner above the bank')

    # The second goal post used to cut diagonally across the ramp.
    climb = picture(shot(3950))
    if count(climb, (209, 111, 55, 26), lambda r, g, b: 52 < r < 160 and 68 < g < 155 and b < 149 and abs(r - g) < 27) < 1330:
        sys.exit('broken metal climb to the finish')
    gate = picture(shot(3975))
    for x in (138, 315):
        if count(gate, (x, 23, 47, 108), lambda r, g, b: r < 32 and g > 80 and b > 160) < 220:
            sys.exit('missing upright goal post at the top of the climb')

    landing = picture(shot(4200 if pal else 4275))
    if (count(landing, (155, 201, 78, 23), lambda r, g, b: r > 216 and g > 120 and b < 70) < 120 or
            count(landing, (155, 201, 78, 23), lambda r, g, b: r < 155 and g < 95 and b < 40) < 200):
        sys.exit('missing ridges below the high jump')

    terrace = picture(shot(4925 if pal else 5125))
    if count(terrace, (108, 46, 72, 92), cloth) < 400:
        sys.exit('terrace banner no longer beside the rider')
    check_turn(shot(5200 if pal else 5450), right=False)


if __name__ == '__main__':
    practice('silent', 14, ride, check_silent, end=6000, every=25)
