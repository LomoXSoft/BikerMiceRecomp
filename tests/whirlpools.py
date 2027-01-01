"""Ride Whirlpools from the island jumps through the stake-lined channels."""
from chase import check_turn, picture
from lockstep import B, LEFT, RIGHT
from practice import practice


def ride(pal):
    turns = ((3390, 3623, 3898, 4004, 4178, 4408, 4506, 4544, 4728, 4854) if pal else
             (3416, 3697, 4036, 4162, 4370, 4652, 4771, 4819, 5033, 5178))
    for i, frame in enumerate(turns):
        yield frame, B | (LEFT if 2 <= i <= 6 else RIGHT)
        yield frame + (27 if pal else 32), B


def check_whirlpools(tmp, pal):
    def shot(frame):
        return tmp / f'whirlpools_{frame:05d}.ppm'

    def require(image, box, matches, minimum, feature):
        left, top, right, bottom = box
        count = 0
        for y in range(top, bottom):
            for x in range(left, right):
                i = (y * 400 + x) * 3
                count += matches(*image[i:i + 3])
        if count < minimum:
            raise SystemExit(f'Whirlpools lost {feature} ({count} pixels)')

    def check(r, g, b):
        return r > 238 and 209 < g < 222 and 181 < b < 198

    def plank(r, g, b):
        return r > 237 and 206 < g < 223 and 164 < b < 180

    def palm(r, g, b):
        return g > 65 and g > r - 10 and b < 64

    def ramp(r, g, b):
        return 226 < r < 237 and 175 < g < 188 and 133 < b < 147

    def shallows(r, g, b):
        return 176 < r < 186 and 109 < g < 121 and 126 < b < 140

    start = picture(shot(3325 if pal else 3225))
    require(start, (85, 155, 181, 178), check, 300, 'the left half of the stripe')
    require(start, (219, 155, 266, 178), check, 120, 'the right half of the stripe')
    check_turn(shot(3450 if pal else 3400), right=True)
    check_turn(shot(4475 if pal else 4600), right=False)

    climb = picture(shot(3575 if pal else 3525))
    require(climb, (99, 114, 295, 182), plank, 2800, 'the first jump')
    require(climb, (160, 78, 239, 112), plank, 650, 'the climb beyond it')
    ridge = picture(shot(3700 if pal else 3650))
    require(ridge, (30, 20, 181, 93), palm, 720, 'the palms on the first headland')
    launch = picture(shot(3800 if pal else 3775))
    require(launch, (121, 71, 260, 145), ramp, 2300, 'the southbound launch')

    # The rider drops beside the pier. The way back up to the
    # headland must stay open on the right of the wooden deck.
    pier = picture(shot(3875))
    require(pier, (60, 85, 200, 145), lambda r, g, b: r > 231 and 198 < g < 213 and 147 < b < 163,
            520, 'the landing pier')
    gap = (116, 144, 151, 177) if pal else (137, 153, 165, 195)
    require(pier, gap, lambda r, g, b: 117 < r < 132 and 73 < g < 85 and 83 < b < 99,
            500, 'the shaded water between the piles')
    low = picture(shot(3925))
    require(low, (162, 85, 245, 152), ramp, 925, 'the narrow ramp')
    require(low, (222, 150, 280, 220), shallows, 860, 'the shallow route')
    west = picture(shot(4350 if pal else 4450))
    require(west, (120, 71, 268, 152), ramp, 2980, 'the westbound launch')

    channel = picture(shot(4575 if pal else 4725))
    for left in (0, 269):
        require(channel, (left, 115, left + 131, 215), plank, 750, 'the timber stakes')
    require(channel, (142, 128, 257, 218), shallows, 3400, 'the clear lane between the stakes')
    pool = picture(shot(4775 if pal else 4900))
    require(pool, (90, 112, 320, 190), lambda r, g, b: 149 < r < 163 and 93 < g < 106 and 117 < b < 129,
            310, 'the whirlpools in the channel')
    finish = picture(shot(5200 if pal else 5475))
    require(finish, (135, 103, 278, 162), check, 160, 'the stripe on the return')


if __name__ == '__main__':
    practice('whirlpools', 27, ride, check_whirlpools, end=5625, every=25)
