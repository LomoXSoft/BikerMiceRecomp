"""Ride over Snake City's bridge, pass under it and cross the stripe again."""
import sys

from chase import check_turn, picture
from lockstep import B, LEFT, RIGHT
from practice import practice


def ride(pal):
    turns = ((3482, 3576, 3768, 3997, 4209, 4300, 4593, 4832) if pal else
             (3518, 3631, 3856, 4131, 4322, 4432, 4782, 5058))
    for i, frame in enumerate(turns):
        yield frame, B | (RIGHT if 2 <= i < 6 else LEFT)
        yield frame + (27 if pal else 32), B


def check_snake(tmp, pal):
    def shot(frame):
        return tmp / f'snake_{frame:05d}.ppm'

    def count(image, box, matches):
        left, top, right, bottom = box
        total = 0
        for y in range(top, bottom):
            for x in range(left, right):
                i = (400 * y + x) * 3
                total += matches(*image[i:i + 3])
        return total

    def light(r, g, b):
        return 140 <= r < 165 and g > 200 and b > 194

    def asphalt(r, g, b):
        return 61 < r < 83 and 98 < g < 117 and 101 < b < 126

    start = picture(shot(3325 if pal else 3225))
    if count(start, (88, 163, 181, 178), light) < 280 or count(start, (227, 163, 270, 178), light) < 100:
        sys.exit('short or thin start stripe on Snake City')
    check_turn(shot(3575 if pal else 3475), right=False)
    check_turn(shot(3850 if pal else 3800), right=True)

    # Pale kerbs track both sides of the climb and the elevated straight.
    ramp = picture(shot(3800 if pal else 3750))
    deck = picture(shot(3925))
    for left, right in ((0, 155), (230, 400)):
        if count(ramp, (left, 69, right, 220), light) < 130:
            sys.exit('missing edge of the climb on Snake City')
    for left, right in ((0, 170), (265, 400)):
        if count(deck, (left, 102, right, 224), light) < 90:
            sys.exit('open edge of the elevated straight')
    if count(deck, (110, 100, 290, 216), asphalt) < 12000:
        sys.exit('obstructed bridge deck')
    for frame in (3875, 4125 if pal else 4150):
        if count(picture(shot(frame)), (0, 65, 338, 206),
                 lambda r, g, b: r > 180 and 67 < g < 205 and r > g + 28 and g > b + 24) < 650:
            sys.exit('missing amber rail at a high bend')

    ruins = picture(shot(4375))
    for left, right in ((0, 132), (248, 400)):
        if count(ruins, (left, 92, right, 177), lambda r, g, b: r < 67 and g > 106 and g > b + 14 and b > 73) < 3400:
            sys.exit('missing boarded buildings beside the dirt corner')

    # The girder crosses the whole street above the rider. The same
    # piece of road has a shaded foreground and a sunlit exit below it.
    approach = picture(shot(4550 if pal else 4600))
    rows = sum(count(approach, (120, y, 330, y + 1), lambda r, g, b: r < 80 and g < 100 and b < 126) > 166
               for y in range(26, 92))
    if rows < 8 or count(approach, (149, 119, 251, 215), asphalt) < 4800:
        sys.exit('broken bridge or blocked lower street')
    under = picture(shot(4600 if pal else 4650))
    if count(under, (38, 20, 344, 33), lambda r, g, b: r < 73 and g < 95 and b < 105) < 2100:
        sys.exit('sky showing through the underside of the bridge')
    if count(under, (134, 175, 264, 224), lambda r, g, b: 35 < r < 55 and 60 < g < 77 and 67 < b < 82) < 3900:
        sys.exit('missing road in the bridge shadow')
    if count(under, (145, 95, 241, 140), asphalt) < 2000:
        sys.exit('no clear exit under the bridge')
    finish = picture(shot(5075 if pal else 5250))
    if count(finish, (98, 148, 264, 197), light) < 280:
        sys.exit('lost the stripe on the return to the start')


if __name__ == '__main__':
    practice('snake', 21, ride, check_snake, end=5350, every=25)
