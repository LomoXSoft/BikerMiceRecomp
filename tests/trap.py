"""Ride both channels of Sewer Trap and recover from the last spike wall."""
import sys

from chase import check_turn, picture
from lockstep import B, LEFT, RIGHT
from practice import practice


def ride(pal):
    # Take the dry lane beside the first current. On the second pass
    # let the US rider hit the spikes, then follow the claw to the exit.
    turns = ((3463, 3504, 3552, 3631, 3689, 3800, 3854, 3955, 4129, 4298, 4407, 4588) if pal else
             (3494, 3543, 3600, 3694, 3763, 3895, 3960, 4066, 4268, 4467, 4607, 4801))
    corner, bend = (27, 13) if pal else (32, 16)
    for i, frame in enumerate(turns):
        yield frame, B | (RIGHT if i in (1, 4, 5, 9) else LEFT)
        yield frame + (bend if i in (1, 2) else corner), B


def check_trap(tmp, pal):
    def shot(frame):
        return tmp / f'trap_{frame:05d}.ppm'

    def count(pixels, box, matches):
        x, y, w, h = box
        total = 0
        for row in range(y, y + h):
            for col in range(x, x + w):
                i = (row * 400 + col) * 3
                total += matches(*pixels[i:i + 3])
        return total

    arch = picture(shot(3525 if pal else 3450))
    if count(arch, (112, 26, 170, 24), lambda r, g, b: g + 18 < r < 92 and g > b + 3) < 2800:
        sys.exit('open sky above the starting straight')
    if count(arch, (100, 45, 165, 90), lambda r, g, b: b > g + 14 and b + 9 < r < 139) < 2400:
        sys.exit('missing arch on the starting straight')
    if count(arch, (160, 120, 60, 22), lambda r, g, b: r > 152 and r > g + 42 and g > b + 33) < 950:
        sys.exit('blocked lane under the arch')
    for x in (0, 310):
        if count(arch, (x, 98, 90, 99), lambda r, g, b: b > r + 15 and r > g + 15) < 150:
            sys.exit('lost the pipe beside the arch')
    check_turn(shot(3550 if pal else 3450), right=False)

    def tips(r, g, b):
        return r > 211 and b > 175 and b > g + 6

    for frame in ((4375, 4675) if pal else (4450, 4725)):
        lane = picture(shot(frame))
        if count(lane, (190, 126, 180, 90), lambda r, g, b: g > r + 11 and r > b + 30) < 4900:
            sys.exit(f'missing current at {frame}')
        if count(lane, (186, 65, 84, 48), tips) < 85:
            sys.exit(f'missing spikes at the end of the current at {frame}')
    # Turning across the first channel exposes the sides of the teeth.
    across = picture(shot(4425 if pal else 4500))
    if count(across, (5, 61, 154, 90), tips) < 850:
        sys.exit('spikes lost their depth at the turn')

    if not pal:
        rescue = picture(shot(4800))
        links = count(rescue, (178, 20, 44, 114), lambda r, g, b: r > 115 and abs(r - g) < 12 and abs(g - b) < 13)
        bike = count(rescue, (169, 130, 62, 70), lambda r, g, b: b > 125 and b > r + 63 and b > g + 34)
        if links < 650 or bike < 140:
            sys.exit('recovery claw separated from the rider')


if __name__ == '__main__':
    practice('trap', 13, ride, check_trap, end=5050, every=25)
