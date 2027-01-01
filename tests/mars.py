"""Ride Mars Base over the grate and the high crossing, then miss the shortcut."""
from chase import check_turn, picture
from lockstep import B, LEFT, RIGHT
from practice import practice


def ride(pal, shortcut=False):
    # The US line catches the third gust and needs a lift. The European
    # rider clears the fans, so the final three turns come much sooner.
    frames = ((3382, 3500, 3529, 3650, 3714, 3760, 3830, 3907,
               3976, 4114, 4157, 4351, 4659, 4920, 5121, 5197) if pal else
              (3407, 3548, 3582, 3728, 3809, 3866, 3950, 4043,
               4125, 4291, 4343, 4575, 4956, 5538, 5792, 5880))
    if shortcut:
        frames = frames[:5] + (3825 if pal else 3944,)
    for frame, direction in zip(frames, 'RLRRR' 'LLRR' 'LLLLL' 'RR'):
        yield frame, B | (LEFT if direction == 'L' else RIGHT)
        yield frame + (27 if pal else 32), B


def require(image, box, matches, minimum, feature):
    left, top, right, bottom = box
    count = 0
    for y in range(top, bottom):
        for x in range(left, right):
            i = (y * 400 + x) * 3
            count += matches(*image[i:i + 3])
    if count < minimum:
        raise SystemExit(f'Mars Base lost {feature} ({count} pixels)')


def red(r, g, b):
    return r > 216 and g < 72 and b < 94


def check_crane(image):
    require(image, (158, 16, 258, 107), lambda r, g, b: r > 135 and abs(r - g) < 12 and abs(g - b) < 16,
            500, 'the recovery chain')
    require(image, (153, 113, 257, 204), lambda r, g, b: r > 157 and 46 < g < 165 and g > b + 27,
            65, 'the bike under the claw')


def check_mars(tmp, pal):
    def shot(frame):
        return tmp / f'mars_{frame:05d}.ppm'

    start = picture(shot(3325 if pal else 3225))
    for x in (88, 129, 168, 220):
        require(start, (x, 154, x + 23, 181), lambda r, g, b: r > 235 and g > 180 and b > 204,
                64, 'a dash on the starting straight')
    # Both green rails have a lit upper face and a shaded underside.
    for left in (0, 268):
        shaded = 0
        for y in range(101, 204):
            for x in range(left, left + 132):
                i = (y * 400 + x) * 3
                r, g, b = start[i:i + 3]
                if g > 175 and g > r + 60 and g > b + 60:
                    r, g, b = start[i + 9600:i + 9603]
                    shaded += g > r + 25 and 75 < g < 145 and b > r + 15
        if shaded < 100:
            raise SystemExit('flat or missing pipe on Mars Base')

    # The signs share a mast, with different artwork in each release.
    if pal:
        require(start, (88, 23, 205, 83), lambda r, g, b: b > r + 38 and b > g + 25,
                90, 'the European board')
    else:
        require(start, (108, 24, 207, 90), lambda r, g, b: b > r + 25 and b > g + 16,
                65, 'the suspended machine')
    check_turn(shot(3600 if pal else 3500), right=False)
    check_turn(shot(3700 if pal else 3675), right=True)

    def stripes(r, g, b):
        return r > 218 and g > 177 and b < 97

    under = picture(shot(3550 if pal else 3500))
    require(under, (226, 96, 390, 218), stripes, 345, 'the striped drop below the jump')
    lights = picture(shot(3725 if pal else 3700))
    require(lights, (83, 106, 305, 211), lambda r, g, b: r > 219 and b > 178 and g > 151,
            390, 'the inset lights')
    climb = picture(shot(4500 if pal else 4650))
    y = 114 if pal else 155
    require(climb, (138, y, 176, y + 45), lambda r, g, b: r > 163 and b > 155 and g < 140,
            1250, 'the foot of the climb')
    fans = picture(shot(4900 if pal else 5100))
    require(fans, (276, 93, 396, 212), lambda r, g, b: r > 215 and 76 < g < 193 and b < 86,
            205, 'the rotors of the side fans')
    require(fans, (25, 100, 177, 221), stripes, 440, 'the open edge opposite the fans')
    if not pal:
        require(picture(shot(4750)), (134, 153, 280, 212), red, 64, 'the grate under the first jump')
        check_crane(picture(shot(5250)))
    boost = picture(shot(5050 if pal else 5600))
    require(boost, (85, 88, 306, 215), lambda r, g, b: r > 220 and 82 < g < 205 and b < 96,
            185, 'the boost leading to the high crossing')


def check_shortcut(tmp, pal):
    def shot(frame):
        return picture(tmp / f'mars_gap_{frame:05d}.ppm')

    # This lip is half a lane out of phase with the high jump.
    # Both red lines must run along the outside, clear of the rider.
    lip = shot(3975 if pal else 4000)
    for left in (52, 261):
        require(lip, (left, 151, left + 84, 216), red, 120, 'a side of the shortcut ramp')
    check_crane(shot(4075 if pal else 4100))


if __name__ == '__main__':
    practice('mars', 30, ride, check_mars, end=6150, every=25)
    practice('mars_gap', 30, lambda pal: ride(pal, shortcut=True), check_shortcut, end=4200, every=25)
