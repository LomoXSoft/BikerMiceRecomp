"""Compare a practice race from behind with switching views after the fade."""
from pathlib import Path
import subprocess
import sys
import tempfile

from lockstep import B, DOWN, START, taps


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
        late = ['--behind-from', str(2800 + delay)]
        runs = [subprocess.Popen(cmd + mode, stdout=subprocess.PIPE, text=True) for mode in (early, late)]
        a, b = [p.communicate()[0].splitlines() for p in runs]
        if any(p.returncode for p in runs) or any(len(out) != end // 50 for out in (a, b)):
            sys.exit(f'incomplete {name} race')
        switch = (2800 + delay) // 50
        if a[switch - 2] == b[switch - 2] or a[switch + 1:] != b[switch + 1:]:
            sys.exit(f'switching cameras changed the {name} race')
        check(Path(tmp), bool(delay))
    print(f'same {name} race through the fade and the camera switch')
