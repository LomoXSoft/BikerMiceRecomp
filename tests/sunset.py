"""Cross Sunset City's upper span and jump, then ride underneath both."""
from chase import check_turn, picture
from lockstep import B, LEFT, RIGHT
from practice import practice


def ride(pal):
    turns = ((3355, 3419, 3577, 3767, 3950, 4088, 4331, 4401, 4550, 4687, 4742, 4848, 4893, 4959) if pal else
             (3375, 3452, 3643, 3870, 4089, 4255, 4546, 4631, 4809, 4972, 5038, 5163, 5217, 5296))
    for i, frame in enumerate(turns):
        yield frame, B | (LEFT if i in (3, 8, 10, 11, 12) else RIGHT)
        yield frame + (27 if pal else 32), B


def check_sunset(tmp, pal):
    def shot(frame):
        return tmp / f'sunset_{frame:05d}.ppm'

    def require(image, box, matches, minimum, feature):
        left, top, right, bottom = box
        count = 0
        for y in range(top, bottom):
            for x in range(left, right):
                i = (y * 400 + x) * 3
                count += matches(*image[i:i + 3])
        if count < minimum:
            raise SystemExit(f'Sunset City lost {feature} ({count} pixels)')

    def pale(r, g, b):
        return r > 216 and 190 < g < 219 and 160 < b < 195

    def asphalt(r, g, b):
        return 192 < r < 215 and 78 < g < 101 and b < 12

    def pier(r, g, b):
        return 73 < r < 115 and 19 < g < 39 and b < 13

    def underside(r, g, b):
        return 92 < r < 165 and 42 < g < 116 and b < 84

    start = picture(shot(3325 if pal else 3225))
    require(start, (63, 160, 174, 182), pale, 350, 'the left half of the stripe')
    require(start, (219, 160, 250, 182), pale, 50, 'the right end of the stripe')
    check_turn(shot(3375 if pal else 3325), right=True)
    check_turn(shot(3850), right=False)

    climb = picture(shot(3575 if pal else 3525))
    for left, right in ((75, 181), (225, 325)):
        require(climb, (left, 58, right, 175), pale, 85, 'a kerb on the climb')
    high = picture(shot(3675 if pal else 3650))
    require(high, (20, 77, 212, 213), lambda r, g, b: r > 231 and 147 < g < 195 and b < 83,
            250, 'the amber rail at the first high bend')
    require(picture(shot(3775)), (110, 97, 290, 220), asphalt, 8500, 'the open bridge deck')
    ramp = picture(shot(3925))
    require(ramp, (130, 87, 264, 160), lambda r, g, b: r > 200 and 112 < g < 134 and 22 < b < 46,
            2200, 'the second ramp')
    require(picture(shot(4000 if pal else 4025)), (105, 113, 290, 214), asphalt, 6500, 'the landing')

    corner = picture(shot(4175 if pal else 4225))
    for left in (0, 290):
        require(corner, (left, 80, left + 110, 210), lambda r, g, b: 145 < r < 225 and 88 < g < 155 and 53 < b < 125,
                4200, 'a boarded wall at the brick corner')

    # The first passage on the return runs between two decks. It
    # should show the underside of the jump but sky over the rider.
    gap = picture(shot(4700 if pal else 4875))
    for left in (0, 232):
        require(gap, (left, 46, left + 168, 160), pier, 650, 'the supports beside the jump')
    require(gap, (46, 22, 149, 54), underside, 1150, 'the sloping underside')
    require(gap, (170, 23, 230, 57), lambda r, g, b: b > r + 12 and b > 130, 1350, 'the open jump gap')
    require(gap, (143, 110, 258, 220), asphalt, 6300, 'the lane through the gap')

    # The second crossing is a continuous span with a shaded lane.
    under = picture(shot(5175 if pal else 5425))
    require(under, (46, 24, 351, 41), underside, 3700, 'the underside of the bridge')
    require(under, (127, 170, 280, 222), lambda r, g, b: 123 < r < 146 and 50 < g < 68 and b < 10,
            2350, 'the road in the bridge shadow')
    require(under, (150, 100, 242, 140), asphalt, 1400, 'the sunlit exit')
    require(picture(shot(5275 if pal else 5550)), (123, 145, 282, 169), pale, 260, 'the finish stripe')


if __name__ == '__main__':
    practice('sunset', 26, ride, check_sunset, end=5625, every=25)
