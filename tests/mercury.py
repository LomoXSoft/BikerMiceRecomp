"""Ride Mercury Base past both fan banks and jump over the grating."""
import sys

from chase import check_turn, picture
from lockstep import B, LEFT, RIGHT
from practice import practice


def ride(pal):
    # Steer into the first gust, then straighten up for the chicane.
    turns = ((3383, 3428, 3480, 3532, 3625, 3792, 3832, 3995, 4277, 4514) if pal else
             (3400, 3454, 3524, 3582, 3699, 3886, 3943, 4135, 4481, 4767))
    correction, quarter = (7, 27) if pal else (8, 32)
    for i, frame in enumerate(turns):
        yield frame, B | (LEFT if i in (0, 2, 6) else RIGHT)
        yield frame + (correction if i < 2 else quarter), B


def check_mercury(tmp, pal):
    def shot(frame):
        return tmp / f'mercury_{frame:05d}.ppm'

    def row(data, y, start, end):
        for x in range(start, end):
            i = (400 * y + x) * 3
            yield data[i:i + 3]

    # The US gantry carries a blue machine, the European one a red board.
    start = picture(shot(3400 if pal else 3300))
    arm = (rgb for y in range(16, 82) for rgb in row(start, y, 125, 265))
    if pal:
        visible = sum(r > 145 and r > b + 50 and r > g + 52 for r, g, b in arm) > 200
    else:
        visible = sum(b > 139 and b > r + 30 and b > g + 18 for r, g, b in arm) > 1000
    if not visible:
        sys.exit('missing gantry beyond the start stripe')

    # Both banks blow from the left towards a striped, unguarded edge.
    for frame in ((3550, 3700) if pal else (3500, 3650)):
        fan = picture(shot(frame))
        if sum(g > 85 and g > r + 15 and g > b + 6 for y in range(92, 213)
               for r, g, b in row(fan, y, 0, 135)) < 350:
            sys.exit('missing crosswind fan')
        if sum(r > 180 and g > 155 and b < 96 for y in range(93, 205)
               for r, g, b in row(fan, y, 245, 400)) < 400:
            sys.exit('missing warning stripes by the open edge')
    check_turn(shot(3550 if pal else 3500), right=False)
    check_turn(shot(3725 if pal else 3675), right=True)

    def orange(r, g, b):
        return r > 204 and 75 < g < 231 and b < 96 and g > b + 53

    straight = picture(shot(4200 if pal else 4300))
    for x in (5, 250):
        if sum(any(orange(*rgb) for rgb in row(straight, y, x, x + 145)) for y in range(94, 184)) < 60:
            sys.exit('broken orange pipe on the back straight')

    boost = picture(shot(4475 if pal else 4600))
    if sum(g > 100 and g > r + 15 and g > b + 6 for y in range(100, 195)
           for r, g, b in row(boost, y, 80, 310)) < 130:
        sys.exit('missing green arrows before the launch ramp')
    jump = picture(shot(4500 if pal else 4650))
    if sum(r > 147 and r > g + 76 and r > b + 48 and b > 33 and b > g + 10
           for y in range(150, 220) for r, g, b in row(jump, y, 130, 260)) < 140:
        sys.exit('missing lamps in the grate under the jump')

    # The bike brushes the left rail on the way back to the start.
    finish = picture(shot(4650 if pal else 4850))
    if sum(orange(*rgb) for y in range(115, 216) for rgb in row(finish, y, 0, 200)) < 220:
        sys.exit('lost the rail beside the rider')


def check_rescue(tmp, pal):
    # Without the steering correction the first gust takes the bike
    # over the edge. Follow the chain all the way down to the rider.
    frame = 3650 if pal else 3600
    data = picture(tmp / f'rescue_{frame:05d}.ppm')
    links = 0
    for y in range(22, 111):
        for x in range(181, 219):
            i = (400 * y + x) * 3
            r, g, b = data[i:i + 3]
            if r > 135 and abs(r - g) < 12 and abs(b - g) < 16:
                links += 1
                break
    rider = 0
    for y in range(121, 194):
        for x in range(178, 223):
            i = (400 * y + x) * 3
            r, g, b = data[i:i + 3]
            rider += r > 155 and 44 < g < 167 and b < 96 and g > b + 28
    if links < 80 or rider < 90:
        sys.exit('lost the crane or the bike during recovery')


if __name__ == '__main__':
    practice('mercury', 10, ride, check_mercury, end=4925, every=25)
    practice('rescue', 10, lambda pal: (), check_rescue, end=3650, every=50)
