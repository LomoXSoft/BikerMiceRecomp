"""Ride Dragon's Valley from the starting spur over the bank and back up the finish climb."""
from chase import check_turn, picture
from lockstep import B, LEFT, RIGHT
from practice import practice


def ride(pal):
    # Two short countersteers line up the diagonal between the rows of bales.
    quarter = 27 if pal else 32
    frames = ((3370, 3494, 3590, 3772, 3817, 3991, 4045, 4083, 4355, 4403,
               4632, 4824, 4857, 4899, 4937, 4981, 5181, 5354, 5547) if pal else
              (3392, 3539, 3653, 3870, 3923, 4130, 4194, 4239, 4561, 4618,
               4994, 5225, 5266, 5314, 5359, 5411, 5642, 5823, 6065))
    for i, (frame, direction) in enumerate(zip(frames, 'LRRLL' 'RL' 'LRRRR' 'LLRRRRR')):
        yield frame, B | (LEFT if direction == 'L' else RIGHT)
        yield frame + ((14 if pal else 16) if i in (5, 6) else quarter), B


def check_valley(tmp, pal):
    def shot(frame):
        return tmp / f'valley_{frame:05d}.ppm'

    def require(image, box, matches, minimum, feature, height=1):
        left, top, right, bottom = box
        count = 0
        for y in range(top, bottom - height + 1):
            for x in range(left, right):
                i = (y * 400 + x) * 3
                if all(matches(*image[j:j + 3]) for j in range(i, i + 1200 * height, 1200)):
                    count += 1
        if count < minimum:
            raise SystemExit(f"Dragon's Valley lost {feature} ({count} pixels)")

    def pale(r, g, b):
        return min(r, g, b) > 210

    def blue(r, g, b):
        return b > r + 65 and g > r + 50 and b > 140

    start = picture(shot(3325 if pal else 3225))
    for x in (105, 150, 223):
        require(start, (x, 154, x + 36, 178), pale, 90, 'the starting checks')
    first = 3450 if pal else 3375
    check_turn(shot(first), right=False)
    check_turn(shot(4700 if pal else 4975), right=True)
    require(picture(shot(first)), (41, 118, 130, 205), blue, 80, 'the striped stakes', height=5)

    def boost(r, g, b):
        return r > g + 48 and b > g + 55

    pair = picture(shot(4575 if pal else 4700))
    for x in (49, 209):
        require(pair, (x, 131, x + 99, 220), boost, 130, 'the split boost')
    # The shaded sides of the raised teeth make vertical runs above each plate.
    teeth = picture(shot(4600 if pal else 4800))
    box = (97, 134, 184, 218) if pal else (209, 137, 291, 212)
    require(teeth, box, lambda r, g, b: r < 80 and g < 55 and b < 55, 30, 'the spike teeth', height=5)

    banners = picture(shot(4900 if pal else 5150))
    require(banners, (5, 35, 136, 117), lambda r, g, b: b > r + 82 and g > r + 20,
            175, 'the banners on the upper straight')
    launch = picture(shot(5125 if pal else 5475))
    require(launch, (90, 110, 305, 195), boost, 1000, 'the elevated boost')
    # Both kerb tops must be visible from the landing straight.
    bank = picture(shot(5250 if pal else 5600))
    for x in (0, 295):
        require(bank, (x, 103, x + 105, 208), pale, 200, 'the raised kerb')

    # The finish sits on the high bend, separate from the starting stripe.
    goal = picture(shot(5600 if pal else 6025))
    for x in (57, 245):
        require(goal, (x, 26, x + 90, 137), blue, 40, 'a striped goal post', height=4)
    require(goal, (119, 131, 175, 206), lambda r, g, b: 140 <= r <= 205 and g >= r and b >= 130,
            2300, 'the metal climb to the goal')


if __name__ == '__main__':
    practice('valley', 29, ride, check_valley, end=6100, every=25)
