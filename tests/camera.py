#!/usr/bin/env python3
"""Compare the steady and moving chase cameras over the same city race."""
from pathlib import Path
import subprocess
import sys
import tempfile

from chase import picture
from lockstep import SCRIPTS


def jacket_x(shot):
    # The blue jacket jumps sideways when the camera swaps the straight
    # and three-quarter drawings in the middle of one steering input.
    pixels = picture(shot)
    xs = []
    for y in range(151, 172):
        for x in range(174, 217):
            i = (y * 400 + x) * 3
            r, g, b = pixels[i:i + 3]
            if b > r + 55 and b > g + 40:
                xs.append(x)
    if len(xs) < 100:
        sys.exit(f'missing rider in {shot.name}')
    return sum(xs) / len(xs)


def main():
    exe, rom = sys.argv[1:3]
    data = Path(rom).read_bytes()
    delay = 100 if data[len(data) % 1024 + 0x7fd9] >= 2 else 0
    script = ','.join(f'{f + delay}:{m:#x}' for f, m in SCRIPTS['race'][1])
    end = 4500 + delay
    every = 100 if delay else 113  # include the US steering transition at 3390
    cmd = [exe, rom, '--behind', '--night', '--input', script, '--extra', '72',
           '--frames', str(end), '--hash', '100', '--every', str(every)]
    motion = ['--camera', '65,100,100,100']
    modes = {'steady': [], 'moving': motion, 'tween': motion + ['--tween', '0.5', '--in-turn'],
             'wide': ['--camera', '100,90,110,110'], 'close': ['--camera', '100,110,90,90']}
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        runs = {}
        for name, options in modes.items():
            args = cmd + options + ['--wram', str(root / name)]
            if name in ('steady', 'moving') or (name == 'tween' and not delay):
                args += ['--shots', str(root / name)]
            runs[name] = subprocess.Popen(args, stdout=subprocess.PIPE)
        hashes = {k: p.communicate()[0].splitlines() for k, p in runs.items()}
        if any(p.returncode for p in runs.values()) or any(len(h) != end // 100 for h in hashes.values()):
            sys.exit('incomplete camera replay')
        if len({(root / k).read_bytes() for k in modes}) != 1:
            sys.exit('camera settings changed the race')
        # The runner hashes game frames before drawing any in-between picture.
        if hashes['moving'] != hashes['tween']:
            sys.exit('interpolation or worker scheduling changed camera motion')
        if len({tuple(h[-10:]) for h in hashes.values()}) != 4:
            sys.exit('camera motion or framing had no effect')
        if not delay:
            tick, between = [jacket_x(root / f'{mode}_03390.ppm') for mode in ('moving', 'tween')]
            if abs(tick - between) > 1:
                sys.exit('rider changes direction between game ticks')
        for frame in range(every, end + 1, every):
            if frame < 3300 + delay:
                continue
            a, b = [picture(root / f'{mode}_{frame:05d}.ppm') for mode in ('steady', 'moving')]
            for y in range(6, 15):
                i = (y * 400 + 190) * 3
                if a[i:i+60] != b[i:i+60]:
                    sys.exit(f'camera moved the item slot at frame {frame}')
    print('same race and panel, camera motion independent of display frames')


if __name__ == '__main__':
    main()
