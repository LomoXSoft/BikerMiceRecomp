"""Ride Saturn Base over both gaps, then check a fall opposite the side fans."""
from chase import check_turn, picture
from lockstep import B, LEFT, RIGHT
from practice import practice


def ride(pal, fall=False):
    turns = ((3353, 3645, 3872, 3932, 4109, 4260, 4468, 4564, 4635, 4787) if pal else
             (3373, 3721, 3993, 4065, 4297, 4465, 4716, 4832, 4916, 5097))
    if fall:
        turns = turns[:4] + (4102 if pal else 4285,)
    for i, frame in enumerate(turns):
        yield frame, B | (RIGHT if 4 <= i <= 6 else LEFT)
        yield frame + (27 if pal else 32), B
    if fall:
        # Catch the gust and steer across the unguarded yellow strip.
        start, stop, duration = (4172, 4206, 12) if pal else (4344, 4374, 7)
        yield start, B | RIGHT
        yield start + duration, B
        yield stop, B | LEFT
        yield stop + duration, B


def count(image, box, matches):
    left, top, right, bottom = box
    total = 0
    for y in range(top, bottom):
        for x in range(left, right):
            i = (y * 400 + x) * 3
            total += matches(*image[i:i + 3])
    return total


def check_saturn(tmp, pal):
    def shot(frame):
        return tmp / f'saturn_{frame:05d}.ppm'

    start = picture(shot(3325 if pal else 3225))
    for x in (76, 108, 139, 167):
        if count(start, (x, 163, x + 20, 191), lambda r, g, b: r > 212 and g > 163 and b > 166 and r > g + 12) < 60:
            raise SystemExit('thin or missing start stripe on Saturn Base')

    # The orange pipe has a bright upper face over a darker lower one.
    for left in (0, 270):
        shaded = 0
        for y in range(109, 215):
            for x in range(left, left + 130):
                i = (y * 400 + x) * 3
                r, g, b = start[i:i + 3]
                if r > 216 and 108 < g < 190 and b < 70:
                    r, g, b = start[i + 9600:i + 9603]
                    shaded += r > 195 and 50 < g < 100 and b < 55
        if shaded < 130:
            raise SystemExit('flat or missing pipe along the starting straight')

    check_turn(shot(3700), right=False)
    check_turn(shot(4550 if pal else 4675), right=True)
    # The US release hangs a machine above the road. Europe has a red board.
    arm = picture(shot(3525 if pal else 3700))
    if pal:
        visible = count(arm, (89, 0, 298, 80), lambda r, g, b: r > 167 and r > g + 32 and r > b + 17)
    else:
        visible = count(arm, (89, 0, 298, 80), lambda r, g, b: b > 111 and b > g + 12 and b > r + 35)
    if visible < 450:
        raise SystemExit('missing overhead gantry on Saturn Base')

    first = picture(shot(3875))
    second = picture(shot(4125 if pal else 4200))
    if (count(first, (113, 143, 276, 213), lambda r, g, b: g > r + 20 and g > 61 and r < 84 and b < 111) < 8550 or
            count(second, (120, 166, 280, 218), lambda r, g, b: 108 < r < 158 and b > 112 and b > g + 18) < 4350):
        raise SystemExit('obstructed jump lip on Saturn Base')

    fans = picture(shot(4300 if pal else 4375))
    if count(fans, (0, 90, 163, 200), lambda r, g, b: 48 < r < 70 and g > 111 and 95 < b < g) < 100:
        raise SystemExit('lost the rotor on the side of the road')
    edge = picture(shot(4300 if pal else 4350))
    if count(edge, (246, 107, 400, 210), lambda r, g, b: r > 209 and g > 176 and b < 94 and r < g + 45) < 650:
        raise SystemExit('missing stripes at the drop opposite the fans')

    lights = picture(shot(4800 if pal else 5000))
    if count(lights, (75, 127, 309, 222), lambda r, g, b: r > 213 and g > 148 and b > 174 and r > g + 7) < 110:
        raise SystemExit('lost the inset lights on the lower straight')
    climb = picture(shot(5000 if pal else 5250))
    if count(climb, (110, 130, 274, 214), lambda r, g, b: 118 <= r < 145 and 78 < g < 115 and b > 135) < 2650:
        raise SystemExit('missing ramp on the stepped climb')


def check_rescue(tmp, pal):
    # The crane starts moving sideways while still below the deck.
    # Neither the chain nor the rider should disappear inside a girder.
    frame = 4420 if pal else 4480
    image = picture(tmp / f'saturn_rescue_{frame:05d}.ppm')
    chain = count(image, (155, 17, 243, 92), lambda r, g, b: r > 135 and abs(r - g) < 12 and abs(b - g) < 16)
    bike = count(image, (158, 122, 238, 199), lambda r, g, b: r > 155 and 44 < g < 167 and b < 96 and g > b + 28)
    if chain < 560 or bike < 80:
        raise SystemExit('lost the crane or the bike below the fan straight')


if __name__ == '__main__':
    practice('saturn', 25, ride, check_saturn, end=5475, every=25)
    practice('saturn_rescue', 25, lambda pal: ride(pal, fall=True), check_rescue, end=4580, every=20)
