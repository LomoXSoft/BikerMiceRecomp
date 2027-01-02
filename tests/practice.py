"""Compare a practice race from behind with switching views after the fade."""
from pathlib import Path
import subprocess
import sys
import tempfile

from lockstep import B, DOWN, START, taps
from chase import picture


# The regular 25-frame samples can miss a single wrong drawing. In these
# stretches the rider holds the same heading while the camera clears a wall
# or rail, or while the bike bounces backwards on the first island.
STABLE_POSE = {
    'usa': {'maze': 3472, 'mercury': 3923, 'black': 3457, 'across': 3489},
    'eur': {'jupiter': 4159, 'island': 4467},
}


def check_stable_pose(tmp, name, frame):
    centres = []
    for n in range(frame - 1, frame + 2):
        pixels = picture(tmp / f'{name}_{n:05d}.ppm')
        # Track the jacket's blues, excluding the blue road on Jupiter.
        xs = []
        for y in range(145, 176):
            for x in range(168, 233):
                i = (400 * y + x) * 3
                r, g, b = pixels[i:i + 3]
                if r < 80 and b > 130 and b > r + 110 and b > g + 70:
                    xs.append(x)
        if len(xs) < 120:
            sys.exit(f'rider missing at {name} frame {n}')
        centres.append(sum(xs) / len(xs))
    if max(centres) - min(centres) > 6:
        sys.exit(f'rider shifted at {name} frame {frame}: {centres}')


def practice_input(rom, course, ride):
    data = Path(rom).read_bytes()
    pal = data[len(data) % 1024 + 0x7fd9] >= 2
    delay = 100 if pal else 0
    events = [(1000, START), (1004, 0), (1060, DOWN), (1064, 0), (1110, DOWN), (1114, 0)]
    events += taps(B, 1170, 1870, 80)
    # Practice asks for the scenery first and then the course within it.
    round_index, style = divmod(course - 1, 5)
    events += taps(DOWN, 1890, 1890 + style * 20, 20)
    events += [(1970, B), (1974, 0)]
    events += taps(DOWN, 2010, 2010 + round_index * 20, 20)
    events += taps(B, max(2050, 2010 + round_index * 20), 3220, 80) + [(3300, B)] + list(ride(pal))
    script = ','.join(f'{f + delay}:{m:#x}' for f, m in events)
    return script, delay


def practice(name, course, ride, check, end, every):
    exe, rom = sys.argv[1:3]
    script, delay = practice_input(rom, course, ride)
    end += delay
    cmd = [exe, rom, '--frames', str(end), '--hash', '50', '--extra', '72', '--input', script]
    with tempfile.TemporaryDirectory() as tmp:
        early = ['--behind', '--shots', str(Path(tmp) / name), '--every', str(every)]
        focus = STABLE_POSE['eur' if delay else 'usa'].get(name)
        if focus:
            early += ['--burst', f'{focus - 1},{focus + 1}']
        late = ['--behind-from', str(2800 + delay)]
        runs = [subprocess.Popen(cmd + mode, stdout=subprocess.PIPE, text=True) for mode in (early, late)]
        a, b = [p.communicate()[0].splitlines() for p in runs]
        if any(p.returncode for p in runs) or any(len(out) != end // 50 for out in (a, b)):
            sys.exit(f'incomplete {name} race')
        switch = (2800 + delay) // 50
        if a[switch - 2] == b[switch - 2] or a[switch + 1:] != b[switch + 1:]:
            sys.exit(f'switching cameras changed the {name} race')
        check(Path(tmp), bool(delay))
        if focus:
            check_stable_pose(Path(tmp), name, focus)
    print(f'same {name} race through the fade and the camera switch')
