"""Ride through the first two arches and the trap rooms of The Maze."""
import sys

from chase import check_start, check_turn, picture
from lockstep import B, LEFT
from practice import practice


def ride(pal):
    for turn in ((3406, 3739, 4052) if pal else (3436, 3835, 4210)):
        yield turn, B | LEFT
        yield turn + (27 if pal else 32), B


def check_maze(tmp, pal):
    check_start(tmp / ('maze_03300.ppm' if pal else 'maze_03200.ppm'), yellow=True)

    # Near the first elbow the camera used to retreat into the wall
    # or move so close the bottom of the picture cut through the bike.
    turn = picture(tmp / ('maze_03550.ppm' if pal else 'maze_03475.ppm'))

    def count(frame, rect, matches):
        x0, y0, x1, y1 = rect
        total = 0
        for y in range(y0, y1):
            for x in range(x0, x1):
                i = (400 * y + x) * 3
                total += matches(*frame[i:i + 3])
        return total

    if count(turn, (167, 135, 233, 179), lambda r, g, b: b > 130 and b > r + 70 and b > g + 40) < 120:
        sys.exit('the rider left the frame at the first corner')

    # The pipe continues on both sides. The stone arch spans the road
    # with a clear view of the floor under it, including on the far side.
    arch = picture(tmp / ('maze_03600.ppm' if pal else 'maze_03550.ppm'))
    for x in (0, 306):
        if count(arch, (x, 96, x + 94, 190), lambda r, g, b: r > 160 and r > g + 65 and r > b + 25) < 90:
            sys.exit('missing pipe beside the first arch')
    for rect in ((120, 51, 280, 70), (94, 75, 126, 142), (270, 75, 302, 142)):
        if count(arch, rect, lambda r, g, b: r < 80 and g > 65 and g > r + 15 and g >= b) < 750:
            sys.exit('broken arch over the sewer')
    # A narrow opening can look fine from the middle while hiding a
    # bike against the wall. Check the inside edge of the nearer post.
    if count(arch, (124, 101, 134, 133), lambda r, g, b: r <= 66 and g <= 126 and b < g and g > r + 8) > 225:
        sys.exit('arch support reaches into the racing line')
    if count(arch, (175, 95, 225, 125), lambda r, g, b: g > 105 and b > 135 and b > g > r + 26) < 800:
        sys.exit('blocked road under the arch')

    room = picture(tmp / 'maze_03950.ppm')
    for x in (72, 224):
        if count(room, (x, 125, x + 105, 201), lambda r, g, b: r > 160 and r > g + 65 and r > b + 25) < 18:
            sys.exit('lost a row of floor traps')
    if not pal:
        check_turn(tmp / 'maze_04175.ppm', right=False)


if __name__ == '__main__':
    practice('maze', 3, ride, check_maze, end=4250, every=25)
