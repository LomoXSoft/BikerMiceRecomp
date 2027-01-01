"""Ride Venus Base through the crosswinds and take the lift back to the start."""
import sys

from chase import check_turn, picture
from lockstep import B, LEFT, RIGHT
from practice import practice


def ride(pal, fall=False):
    turns = ((3406, 3436, 3515, 3550, 3620, 3919, 4244, 4547) if pal else
             (3426, 3462, 3556, 3598, 3690, 4038, 4434, 4786))
    if fall:
        # Enter early for a fall on the right, or steer into the
        # second gust to reach the deeper pit on the left.
        turns = turns[:5] + (3903,) if pal else turns[:6]
    for i, frame in enumerate(turns):
        yield frame, B | (LEFT if i in (1, 2) else RIGHT)
        yield frame + (27 if pal else 32), B
    if fall and not pal:
        yield 4215, B | LEFT
        yield 4223, B
        yield 4240, B | RIGHT
        yield 4248, B


def count(image, x, y, width, height, matches):
    total = 0
    for row in range(y, y + height):
        start = (row * 400 + x) * 3
        for i in range(start, start + width * 3, 3):
            total += matches(*image[i:i + 3])
    return total


def check_venus(tmp, pal):
    def shot(frame):
        return tmp / f'venus_{frame:05d}.ppm'

    def orange(r, g, b):
        return r > 194 and g > 90 and g > b + 45 and b < 96 and r > g + 34

    start = picture(shot(3400 if pal else 3250))
    for x in (0, 255):
        if count(start, x, 80, 145, 144, lambda r, g, b: r < 130 and g > r + 30 and g > b + 15) < 200:
            sys.exit('missing green pipe on the start straight')
    # Seen along the rail, the nearest bracket has a broad pink top.
    if count(start, 265, 196 if pal else 188, 75, 10, lambda r, g, b: r > 245 and b > 240 and 200 < g < 225) < 370:
        sys.exit('lost the top of the pipe bracket')
    check_turn(shot(3475 if pal else 3375), right=True)
    check_turn(shot(3600 if pal else 3550), right=False)

    # The US gantry carries a machine with a blue lamp. The European
    # one carries a red advertising board at the same height.
    arm = picture(shot(3875))
    if pal:
        visible = count(arm, 155, 15, 115, 65, lambda r, g, b: r > 160 and r > g + 60 and r > b + 25)
    else:
        visible = count(arm, 155, 15, 115, 65, lambda r, g, b: b > 140 and b > r + 35 and b > g + 10)
    if visible < 240:
        sys.exit('missing overhead gantry on the descent')

    # The rotors alternate sides. Keep them out of the lane and leave
    # the yellow strip visible along the opposite edge.
    frames = (4150, 4200, 4225) if pal else (4200, 4250, 4300)
    for frame, x in zip(frames, (0, 251, 0)):
        deck = picture(shot(frame))
        if count(deck, x, 75, 149, 149, orange) < 120 or count(deck, 150, 95, 100, 110, orange) > 290:
            sys.exit(f'misplaced side fan at frame {frame}')
        if count(deck, 280 if x == 0 else 0, 100, 120, 124,
                 lambda r, g, b: r > 180 and g > 155 and b < 90 and r < g + 50) < 240:
            sys.exit(f'missing warning stripes at frame {frame}')

    approach = picture(shot(4300 if pal else 4375))
    for i in range(3):
        if (count(approach, (140 if pal else 150) + i * 22, 118, 20, 8, orange) < 10 or
                count(approach, (127 if pal else 138) + i * 27, 131, 22, 10, orange) < 20):
            sys.exit('missing floor fan at the lift')
    lift = picture(shot(4325 if pal else 4400))
    # Both pipes on the upper deck face the rider here. Check the
    # darker centre and the lighter rim of each circular end.
    y = 82 if pal else 78
    for x in ((97, 226) if pal else (116, 237)):
        if (count(lift, x - 7, y - 7, 14, 14, lambda r, g, b: 50 < r < 65 and 80 < g < 100 and 72 < b < 90) < 55 or
                count(lift, x - 7, y - 7, 14, 14, lambda r, g, b: 50 < r < 65 and 115 < g < 135 and 105 < b < 125) < 35):
            sys.exit('missing round pipe end above the lift')
    if count(lift, 100, 96, 132, 51, lambda r, g, b: r > 205 and r > g + 96 and r > b + 84) < 220:
        sys.exit('missing arrows on the lift face')


def check_rescue(tmp, pal):
    if not pal:
        # A rebound at the bottom used to turn the camera into the
        # girder and hide the blue flash of the impact.
        hit = picture(tmp / 'venus_rescue_04290.ppm')
        if count(hit, 178, 142, 66, 80, lambda r, g, b: b > 155 and b > r + 44) < 950:
            sys.exit('lost the impact below the left edge')
    frame = 4200 if pal else 4350
    image = picture(tmp / f'venus_rescue_{frame:05d}.ppm')
    if count(image, 224 if pal else 96, 164, 80, 60, lambda r, g, b: r < 80 and g < 70 and b < 90) < 4100:
        sys.exit('false platform below the open edge')
    chain = count(image, 180, 22, 40, 90, lambda r, g, b: r > 135 and abs(r - g) < 12 and abs(b - g) < 16)
    bike = count(image, 179, 121, 45, 75, lambda r, g, b: r > 155 and 44 < g < 167 and b < 96 and g > b + 28)
    if chain < 740 or bike < 90:
        sys.exit('lost the crane or the bike during recovery')


if __name__ == '__main__':
    practice('venus', 15, ride, check_venus, end=4950, every=25)
    practice('venus_rescue', 15, lambda pal: ride(pal, fall=True), check_rescue, end=4500, every=15)
