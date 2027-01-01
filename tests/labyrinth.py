"""Ride King's Labyrinth through the four arches, both jumps and the five currents."""
from chase import check_turn, picture
from lockstep import B, LEFT, RIGHT
from practice import practice


def ride(pal):
    turns = ((3416, 3750, 3984, 4041, 4227, 4351, 4430, 4564, 4622, 4816) if pal else
             (3447, 3846, 4132, 4208, 4412, 4623, 4707, 4870, 4938, 5165))
    for i, frame in enumerate(turns):
        yield frame, B | (LEFT if 4 <= i <= 6 else RIGHT)
        yield frame + (27 if pal else 32), B


def check_labyrinth(tmp, pal):
    def shot(frame):
        return tmp / f'labyrinth_{frame:05d}.ppm'

    def require(image, box, matches, minimum, feature):
        left, top, right, bottom = box
        count = 0
        for y in range(top, bottom):
            for x in range(left, right):
                i = (y * 400 + x) * 3
                count += matches(*image[i:i + 3])
        if count < minimum:
            raise SystemExit(f"King's Labyrinth lost {feature} ({count} pixels)")

    def stripe(r, g, b):
        return r > 245 and g > 220 and 205 < b < 220

    def brick(r, g, b):
        return 95 < r < 132 and 39 < g < 60 and 68 < b < 96

    def floor(r, g, b):
        return r > 185 and 78 < g < 137 and b < 22

    def slope(r, g, b):
        return r > 234 and 142 < g < 171 and 48 < b < 72

    def water(r, g, b):
        return 144 < r < 191 and g > r + 30 and g > b + 92

    start = picture(shot(3325 if pal else 3225))
    require(start, (54, 158, 177, 182), stripe, 450, 'the left end of the stripe')
    require(start, (220, 158, 261, 182), stripe, 88, 'the right end of the stripe')
    require(start, (120, 21, 278, 51), lambda r, g, b: r < 78 and g < 46 and b < 42,
            2500, 'the brick ceiling')
    check_turn(shot(3500 if pal else 3400), right=True)
    check_turn(shot(4300 if pal else 4375), right=False)

    # Three arches before the climb, then one on the upper return.
    arches = (3575, 3625, 3650, 4300) if pal else (3525, 3575, 3625, 4375)
    for frame in arches:
        passage = picture(shot(frame))
        require(passage, (55, 25, 365, 99), brick, 2700, f'the arch at {frame}')
        require(passage, (146, 115, 254, 145), floor, 930, f'the open lane at {frame}')
    require(picture(shot(3725 if pal else 3700)), (90, 93, 310, 202), slope, 3800, 'the climb')

    first = picture(shot(3925 if pal else 3950))
    require(first, (86, 126, 313, 223), lambda r, g, b: r > 173 and 95 < g < 161 and b > 119,
            235, 'the boost arrows')
    require(first, (127, 88, 275, 162), slope, 1700, 'the first launch')
    second = picture(shot(4025 if pal else 4050))
    require(second, (110, 108, 291, 196), slope, 3850, 'the second launch')
    for frame in ((3975, 4050) if pal else (4000, 4075)):
        air = picture(shot(frame))
        require(air, (30, 25, 367, 84), lambda r, g, b: r > 90 and r > g + 58 and b > 36,
                4500, 'the upper walls in the jump chamber')

    # Cross the short channels with a drop to the right, then ride
    # upstream past the grates and the two rows of trap plates.
    cross = picture(shot(4500 if pal else 4675))
    require(cross, (55, 104, 286, 212), water, 4800, 'the crossing currents')
    require(cross, (240, 114, 371, 217), lambda r, g, b: max(r, g, b) < 52,
            1700, 'the drop beside the crossing')
    grate = picture(shot(4575 if pal else 4775))
    require(grate, (6, 90, 101, 151), lambda r, g, b: max(r, g, b) < 50,
            230, 'the barred drain')
    require(grate, (136, 108, 380, 221), water, 3100, 'the upstream channel')
    traps = picture(shot(4625 if pal else 4825))
    require(traps, (301, 125, 391, 204), lambda r, g, b: b > r + 35 and b > g + 49,
            42, 'the purple trap plates')
    require(picture(shot(4775 if pal else 5100)), (68, 109, 270, 218), water, 3950, 'the last current')
    if pal:
        # The European wall signs replace lamps on both axes.
        for frame, box in ((3825, (290, 76, 399, 177)), (4700, (12, 72, 107, 145))):
            require(picture(shot(frame)), box, lambda r, g, b: b > 90 and b > g + 42 and b > r + 41,
                    435, 'a European wall sign')
    require(picture(shot(5100 if pal else 5400)), (78, 124, 319, 190), stripe, 245, 'the finish')


if __name__ == '__main__':
    practice('labyrinth', 28, ride, check_labyrinth, end=5500, every=25)
