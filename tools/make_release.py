#!/usr/bin/env python3
"""Pack a commit as BikerMiceRecomp-v<VERSION>-Windows-x64.zip and write SHA256SUMS.txt.

    make_release.py [--ref v0.0.1] [--out dist]

The zip is what RecompLauncher installs (recomplauncher.json, prepare.bat) and what players
can unpack themselves (install.bat). It holds source code only; the source is in src/.
Two runs on the same commit give the same file.
"""
import argparse
import hashlib
import io
import json
import subprocess
import tarfile
import time
import zipfile
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
SKIP = {'.gitignore', '.gitattributes', 'recomplauncher.json', 'install.bat', 'tools/prepare.bat', 'tools/make_release.py'}
README = """Biker Mice from Mars Recomp {version}

Unofficial. Contains no game: you need your own cartridge dump (SNES, USA or Europe).

1. Unpack this whole ZIP file into a folder of your own.
2. Double-click install.bat and choose your dump.
   The first time it downloads about 270 MB of free build tools into this folder.
3. Play: game\\bikermice.exe

With RecompLauncher, install it there instead; it does all of this for you.
Controls and options: src\\README.md
"""


def git(*args):
    return subprocess.run(['git', '-C', str(REPO), *args], check=True, capture_output=True).stdout


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--ref', default='HEAD')
    ap.add_argument('--out', type=Path, default=REPO / 'dist')
    a = ap.parse_args()
    commit = git('rev-parse', '--verify', a.ref + '^{commit}').decode().strip()
    stamp = time.gmtime(int(git('show', '-s', '--format=%ct', commit)))[:6]
    with tarfile.open(fileobj=io.BytesIO(git('-c', 'core.autocrlf=false', '-c', 'core.eol=lf', 'archive', '--format=tar', commit))) as t:
        files = {m.name: t.extractfile(m).read() for m in t.getmembers() if m.isfile()}

    version = files['VERSION'].decode().strip()
    # Easy Setup can open a local release newer than the store's checked version.
    launcher = json.loads(files['recomplauncher.json'])
    launcher['prepare']['label'] += f' (v{version})'
    for name, data in files.items():
        if name.lower().endswith(('.sfc', '.smc', '.exe', '.dll', '.zip', '.state')) or len(data) > 1 << 20:
            raise SystemExit(f'{name} does not belong in a release')
    pack = {
        'recomplauncher.json': (json.dumps(launcher, indent=2, ensure_ascii=False) + '\n').encode(),
        'prepare.bat': files['tools/prepare.bat'],
        'install.bat': files['install.bat'],
        'README.txt': README.format(version=version).replace('\n', '\r\n').encode(),
        'LICENSE.txt': files['LICENSE'],
    }
    pack.update({'src/' + n: d for n, d in sorted(files.items()) if n not in SKIP})

    a.out.mkdir(parents=True, exist_ok=True)
    out = a.out / f'BikerMiceRecomp-v{version}-Windows-x64.zip'
    with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED) as z:
        for name, data in pack.items():
            info = zipfile.ZipInfo(name, stamp)
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o644 << 16
            z.writestr(info, data)
    digest = hashlib.sha256(out.read_bytes()).hexdigest()
    (a.out / 'SHA256SUMS.txt').write_bytes(f'{digest} *{out.name}\n'.encode())
    print(f'commit {commit}\n{out}\n{len(pack)} files, {out.stat().st_size} bytes\nsha256 {digest}')


if __name__ == '__main__':
    main()
