"""Ride Big Rock Island from the low bridge to the summit and back."""
import sys

from chase import check_turn, picture
from lockstep import B, LEFT, RIGHT
from practice import practice


def ride(pal):
    turns = ((3569, 3708, 3863, 3938, 4039, 4137, 4451, 4781) if pal else
             (3623, 3789, 3997, 4072, 4198, 4334, 4722, 5120))
    for i, frame in enumerate(turns):
        yield frame, B | (RIGHT if i in (2, 3) else LEFT)
        yield frame + (27 if pal else 32), B


def check_big_rock(tmp, pal):
    def shot(frame):
        return tmp / f'big_rock_{frame:05d}.ppm'

    def count(image, box, matches):
        left, top, right, bottom = box
        total = 0
        for y in range(top, bottom):
            for x in range(left, right):
                i = (400 * y + x) * 3
                total += matches(*image[i:i + 3])
        return total

    def stripe(r, g, b):
        return r > 230 and g > 210 and b > 200 and r > b + 22

    def timber(r, g, b):
        return 190 <= r < 220 and 95 <= b < 120 and g > 157

    start = picture(shot(3325 if pal else 3225))
    if count(start, (80, 160, 155, 182), stripe) < 280 or count(start, (218, 160, 240, 182), stripe) < 55:
        sys.exit('short finish stripe on Big Rock Island')
    if count(start, (208, 40, 300, 152), lambda r, g, b: r < 148 and g > 70 and g > b + 45 and g > r) < 1250:
        sys.exit('missing palm at the start')

    bridge = picture(shot(3500 if pal else 3400))
    seams = sum(count(bridge, (120, y, 180, y + 1), lambda r, g, b: r <= 202 and b < 137) > 50
                for y in range(120, 210))
    if seams < 3:
        sys.exit('boards do not run across the long bridge')

    # The twin rock stays in the shallows as the camera swings past
    # the palms. Its crags sit below the far sandbar in both regions.
    def rock(r, g, b):
        return r > 181 and 116 < g < 219 and r > g + 32 and b < 137

    channel = picture(shot(3850))
    if count(channel, (30, 100, 148, 120), rock) > 180 or count(channel, (30, 140, 148, 160), rock) < 550:
        sys.exit('twin rock missing or floating above the channel')

    # Near the horizon the flat water plane must not cut through the bank.
    bank = picture(shot(3900))
    if count(bank, (190, 70, 270, 84), lambda r, g, b: b > g + 40 and b > r + 40) > 30:
        sys.exit('water across the sand bank')
    def shaded_face(r, g, b):
        return 75 <= r < 163 and r > g + 25 and g < 106 and b < 104

    climb_in = picture(shot(3975 if pal else 4000))
    if count(climb_in, (162, 183, 238, 211), shaded_face) > 85:
        sys.exit('cutaway across the straight approach to the bank')
    inside = picture(shot(4025 if pal else 4050))
    if count(inside, (158, 172, 184, 210), shaded_face) < 160:
        sys.exit('filled cutaway beside the rider on the bank')
    check_turn(shot(3925), right=True)
    check_turn(shot(4100 if pal else 4150), right=False)
    posts = picture(shot(4100 if pal else 4150))
    for left, right, minimum in ((0, 120, 800), (260, 399, 220)):
        if count(posts, (left, 92, right, 166), timber) < minimum:
            sys.exit('missing row of posts beside the sandbar')

    climb = picture(shot(4500 if pal else 4625))
    if count(climb, (156, 114, 252, 205), timber) < 3500:
        sys.exit('broken timber climb')
    top = picture(shot(4550 if pal else 4725))
    if count(top, (130, 34, 228, 102), lambda r, g, b: 100 < r < 179 and 55 < g <= 110 and b <= 110) < 260:
        sys.exit('missing carved posts at the summit')

    # Pass beside the landing to see both the lit and shaded faces of the piles.
    side = picture(shot(4700 if pal else 4900))
    box = (244, 110, 400, 220)
    if count(side, box, lambda r, g, b: 171 <= r <= 175 and 132 < g < 138 and 99 <= b <= 106) < 400:
        sys.exit('missing shaded faces under the jump')
    finish = picture(shot(4975 if pal else 5225))
    if count(finish, (210, 130, 320, 192), stripe) < 180:
        sys.exit('lost the stripe on the return to the start')


if __name__ == '__main__':
    practice('big_rock', 22, ride, check_big_rock, end=5350, every=25)
