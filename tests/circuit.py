"""Ride a lap of Jumping Square, including the raised route and boost jump."""
import sys

from chase import check_start, check_turn, picture
from lockstep import B, LEFT, RIGHT
from practice import practice


def ride(pal):
    # Change lanes after the high road to line up with the next ramp.
    turns = (3361, 3645, 3800, 3840, 4002, 4294) if pal else (3373, 3710, 3878, 3915, 4118, 4508)
    quarter, eighth = (27, 14) if pal else (32, 16)
    for i, frame in enumerate(turns):
        yield frame, B | (RIGHT if i == 2 else LEFT)
        yield frame + (eighth if i in (2, 3) else quarter), B


def check_circuit(tmp, pal):
    check_start(tmp / ('circuit_03300.ppm' if pal else 'circuit_03200.ppm'))

    def pixels(frame, x0, y0, x1, y1):
        data = picture(tmp / f'circuit_{frame:05d}.ppm')
        for y in range(y0, y1):
            for x in range(x0, x1):
                i = (400 * y + x) * 3
                yield data[i:i + 3]

    # The two regions have different ads. The cloth belongs high
    # between the poles, clear of the track behind the start stripe.
    banner = pixels(3300 if pal else 3200, 124, 55, 166, 82)
    if pal:
        visible = sum(b > r + 45 and b > g + 25 for r, g, b in banner) > 100
    else:
        visible = sum(g > r + 40 and g > b + 30 for r, g, b in banner) > 300
    if not visible:
        sys.exit('banner detached from its posts')

    # Look across the centre of each metal ramp. The old projection
    # left diagonal streaks of dirt and yellow deck through the metal.
    for frame in ((3550, 3625) if pal else (3450, 3550)):
        ramp = pixels(frame, 158, 119, 227, 131)
        metal = sum(abs(r - g) < 26 and abs(g - b) < 46 and b > 45 for r, g, b in ramp)
        if metal < 800:
            sys.exit(f'broken ramp surface at frame {frame}')
    check_turn(tmp / ('circuit_03725.ppm' if pal else 'circuit_03675.ppm'), right=False)

    # Coming back towards the finish, the wide chequered jump should
    # fill the view above the rider without any lip cutting across it.
    jump = pixels(4450 if pal else 4575, 130, 100, 260, 130)
    if sum(min(pixel) > 135 and max(pixel) - min(pixel) < 48 for pixel in jump) < 3500:
        sys.exit('missing chequered jump')


if __name__ == '__main__':
    practice('circuit', 4, ride, check_circuit, end=4800, every=25)
