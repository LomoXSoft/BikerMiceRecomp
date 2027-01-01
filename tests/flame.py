"""Ride both levels of Flame Hall, through the four arches and the trap room."""
import sys

from chase import check_turn, picture
from lockstep import B, LEFT, RIGHT
from practice import practice


def ride(pal):
    if pal:
        turns = (3380, 3569, 3677, 3830, 4010, 4204, 4265, 4390)
        corner, bend = 27, 13
    else:
        turns = (3402, 3626, 3754, 3936, 4150, 4380, 4452, 4593)
        corner, bend = 32, 16
    # Cross the trap room diagonally to reach the lower exit.
    for frame, length in zip(turns, (-corner, -corner, corner, -corner, -corner, bend, -bend, -corner)):
        yield frame, B | (LEFT if length > 0 else RIGHT)
        yield frame + abs(length), B


def check_flame(tmp, pal):
    def shot(frame):
        return tmp / f'flame_{frame:05d}.ppm'

    def count(pixels, box, matches):
        left, top, right, bottom = box
        total = 0
        for y in range(top, bottom):
            for x in range(left, right):
                i = (400 * y + x) * 3
                total += matches(*pixels[i:i + 3])
        return total

    def road(r, g, b):
        return r < 89 and g > r + 22 and g > b and g > 87

    check_turn(shot(3475 if pal else 3375), right=True)
    arches = (3650, 4025, 4275, 4625) if pal else (3600, 4075, 4350, 4750)
    for frame in arches:
        pixels = picture(shot(frame))
        if count(pixels, (100, 28, 300, 100), lambda r, g, b: r < 65 and g > r + 20 and 58 < b <= g + 8) < 1100:
            sys.exit(f'missing masonry over the road at {frame}')
        if count(pixels, (173, 100, 228, 139), road) < 400:
            sys.exit(f'blocked passage under the arch at {frame}')

    # On the upper straight a wall based at the lower floor leaves
    # a gap between the pipe and the ceiling.
    upper = picture(shot(arches[0]))
    for x in (0, 310):
        if count(upper, (x, 65, x + 90, 136), lambda r, g, b: b > 110 and b > r > g + 18) < 1200:
            sys.exit('gap in the upper passage wall')
    # The European run brushes the pillar before the boost strip.
    bike = picture(shot(3750))
    if count(bike, (130, 92, 270, 216), lambda r, g, b: b > 130 and b > r + 70 and b > g + 40) < 170:
        sys.exit('pillar hides the bike on the outside line')
    boost = picture(shot(3850))
    if count(boost, (85, 116, 173, 210), lambda r, g, b: r > 181 and r > g + 37 and g > b + 7) < 2000:
        sys.exit('lost the boost arrows on the upper floor')

    # From the crest, the roof dips below the horizon. Once the bike
    # is airborne the camera must still see the road ahead of it.
    crest = 4200 if pal else 4250
    if count(picture(shot(crest)), (175, 70, 245, 95), lambda r, g, b: max(r, g, b) <= 76) < 1150:
        sys.exit('ceiling does not follow the descent')
    if count(picture(shot(crest + 25)), (210, 96, 260, 122), road) < 600:
        sys.exit('lost sight of the landing')

    def metal(r, g, b):
        return r > 92 and abs(r - g) < 12 and abs(g - b) < 13

    room = picture(shot(4400 if pal else 4450))
    climb = picture(shot(4600 if pal else 4725))
    for x in (65, 255):
        box = (x, 110, x + 93, 198)
        if count(room, box, metal) < 350:
            sys.exit('missing floor plates beside the bike')
        if count(climb, box, metal) < 3000:
            sys.exit('broken ramp out of the trap room')


if __name__ == '__main__':
    practice('flame', 8, ride, check_flame, end=4975, every=25)
