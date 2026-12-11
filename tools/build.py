"""Builds the playable game folder straight from the original files, no installer.

    python tools/build.py [--src <ISO, folder, ZIP or setup.exe>] [--out game] [--no-port]

The source is the game's CD: its ISO image, a folder or ZIP holding setup.exe, setup-1.bin and setup-2.bin (Inno
Setup 5.1.10), or the setup.exe itself; by default the first ISO (else ZIP) in the repository folder. An ISO is read
with 7-Zip, the installer with innoextract (deps\\innoextract): setup.exe is never run. The game folder gets:

- what setup.exe installs ({app}: LaPallastrike.exe, audio\\, dati\\, font_new\\, grafica_2d\\, grafica_3d\\,
  script\\);
- with the port (default): ddraw.dll (build.bat), PallastrikeRevived.ini (our settings; an existing one is kept),
  README-Revived.txt, Revived\\interfaccia_inizio.mnz (the start page with all five resolutions) and, in a new
  folder, the start page's choice set to 1600x1200 with high effects.

Files already in the folder that are not in the installer (PallastrikeRevived.ini, Extra\\) are kept, and so are the
ones the game rewrites (dati\\inizio.mnz, dati\\salva.mnz, its logs); the installer's other files are rewritten only
when they differ.
"""
import argparse
import hashlib
import os
import shutil
import subprocess
import sys
import zipfile
from glob import glob

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SETUP_MD5 = 'cf6ee5a073ef40367145cf8750aefe43'
EXE_MD5 = '322dcb535de2428868be7f207891c479'
INNOEXTRACT = os.path.join(ROOT, 'deps', 'innoextract', 'innoextract.exe')
SEVENZIP = [os.path.join(os.environ.get(v, ''), '7-Zip', '7z.exe') for v in ('ProgramFiles', 'ProgramW6432')]

OURS = [  # (source, path in the game folder, overwrite)
    (os.path.join(ROOT, 'wrapper', 'build', 'out', 'Release', 'ddraw.dll'), 'ddraw.dll', True),
    (os.path.join(ROOT, 'wrapper', 'PallastrikeRevived.ini'), 'PallastrikeRevived.ini', False),
    (os.path.join(ROOT, 'docs', 'README-Revived.txt'), 'README-Revived.txt', True),
]


def md5(path):
    h = hashlib.md5()
    with open(path, 'rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            h.update(block)
    return h.hexdigest()


def sevenzip():
    exe = next((p for p in SEVENZIP if os.path.isfile(p)), None) or shutil.which('7z')
    if not exe:
        sys.exit('7-Zip not found: needed to read the ISO (winget install 7zip.7zip)')
    return exe


def find_setup(src):
    """The path of setup.exe (with its .bin files) in an ISO, folder or ZIP (an ISO or ZIP is unpacked into
    scratch\\disc)."""
    if os.path.isfile(src) and src.lower().endswith('.exe'):
        return src
    if os.path.isfile(src) and src.lower().endswith('.iso'):
        out = os.path.join(ROOT, 'scratch', 'disc')
        stamp = os.path.join(out, '.source')
        key = '%s %d' % (os.path.abspath(src), os.path.getsize(src))
        if not (os.path.exists(stamp) and open(stamp).read() == key):
            shutil.rmtree(out, ignore_errors=True)
            print('reading %s with 7-Zip' % src)
            if subprocess.run([sevenzip(), 'x', '-y', '-bso0', '-o' + out, src, 'setup.exe', 'setup-1.bin',
                               'setup-2.bin']).returncode:
                sys.exit('7-Zip could not read %s' % src)
            open(stamp, 'w').write(key)
        src = out
    elif os.path.isfile(src) and src.lower().endswith('.zip'):
        out = os.path.join(ROOT, 'scratch', 'disc')
        stamp = os.path.join(out, '.source')
        key = '%s %d' % (os.path.abspath(src), os.path.getsize(src))
        if not (os.path.exists(stamp) and open(stamp).read() == key):
            shutil.rmtree(out, ignore_errors=True)
            print('unpacking %s' % src)
            with zipfile.ZipFile(src) as z:
                z.extractall(out)
            open(stamp, 'w').write(key)
        src = out
    for d, _, files in os.walk(src):
        if 'setup.exe' in (f.lower() for f in files) and 'setup-1.bin' in (f.lower() for f in files):
            return os.path.join(d, next(f for f in files if f.lower() == 'setup.exe'))
    sys.exit('setup.exe with setup-1.bin not found in %s' % src)


def extract(setup):
    """The installer's {app} files, unpacked into scratch\\inno\\app (once per setup.exe)."""
    out = os.path.join(ROOT, 'scratch', 'inno')
    stamp = os.path.join(out, '.source')
    key = md5(setup)
    if key != SETUP_MD5:
        print('warning: setup.exe is not the known one (MD5 %s)' % key)
    if not (os.path.exists(stamp) and open(stamp).read() == key):
        shutil.rmtree(out, ignore_errors=True)
        print('reading %s with innoextract' % setup)
        if subprocess.run([INNOEXTRACT, '-e', '-q', '-d', out, setup]).returncode:
            sys.exit('innoextract could not read %s' % setup)
        open(stamp, 'w').write(key)
    return os.path.join(out, 'app')


def same(a, b):
    return os.path.exists(b) and os.path.getsize(a) == os.path.getsize(b) and md5(a) == md5(b)


# files the game rewrites (its settings, the saved game, its logs): an existing copy is the player's, never replaced
KEEP = {os.path.join('dati', f) for f in ('inizio.mnz', 'salva.mnz', 'log.txt', 'log1.txt')}


def copy_tree(src, dst):
    n = 0
    for d, _, files in os.walk(src):
        for f in files:
            s = os.path.join(d, f)
            rel = os.path.relpath(s, src)
            t = os.path.join(dst, rel)
            if f.lower() == 'thumbs.db' or same(s, t) or (rel.lower() in KEEP and os.path.exists(t)):
                continue
            os.makedirs(os.path.dirname(t), exist_ok=True)
            shutil.copy2(s, t)
            n += 1
    return n


def start_page_layout(game):
    """Revived\\interfaccia_inizio.mnz: the start page's layout with places for its 1280x960 and 1600x1200 buttons
    (the original puts them over the others), right of "Risoluzione". The port reads it instead of the original
    (wrapper\\src\\startpage.c)."""
    src = os.path.join(game, 'script', 'interfaccia_inizio.mnz')
    lines = open(src, 'rb').read().split(b'\r\n')
    places = {b'1280': (b'120', b'118'), b'1600': (b'206', b'118')}
    for i, line in enumerate(lines):
        for key, (x, y) in places.items():
            if line.startswith(b';') and key in line:
                lines[i + 1], lines[i + 2] = x, y
    out = os.path.join(game, 'Revived', 'interfaccia_inizio.mnz')
    os.makedirs(os.path.dirname(out), exist_ok=True)
    data = b'\r\n'.join(lines)
    if not (os.path.exists(out) and open(out, 'rb').read() == data):
        open(out, 'wb').write(data)
        print('port: Revived\\interfaccia_inizio.mnz')


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--src', help='ISO, folder, ZIP or setup.exe (default: the first ISO or ZIP in the repository folder)')
    ap.add_argument('--out', default=os.path.join(ROOT, 'game'))
    ap.add_argument('--no-port', action='store_true', help='only the original files')
    args = ap.parse_args()

    src = args.src or next(iter(sorted(glob(os.path.join(ROOT, '*.iso'))) + sorted(glob(os.path.join(ROOT, '*.zip')))), None)
    if not src:
        sys.exit('no source: give --src')
    app = extract(find_setup(src))
    if md5(os.path.join(app, 'LaPallastrike.exe')) != EXE_MD5:
        print('warning: LaPallastrike.exe is not the known build')
    settings = os.path.join(args.out, 'dati', 'inizio.mnz')
    fresh = not os.path.exists(settings)
    print('%d files copied into %s' % (copy_tree(app, args.out), args.out))
    if fresh and not args.no_port:
        # the start page's choice in a new folder: 1600x1200, shadows, bloom, high effects (the installer's file:
        # 640x480, low effects); the player changes it there at every start
        open(settings, 'wb').write(b'4\r\n1\r\n1\r\n2\r\n0.7\r\n')
    if not args.no_port:
        start_page_layout(args.out)
        for s, rel, overwrite in OURS:
            t = os.path.join(args.out, rel)
            if not os.path.exists(s):
                sys.exit('%s missing: run build.bat first' % s)
            if overwrite or not os.path.exists(t):
                shutil.copy2(s, t)
                print('port: %s' % rel)


if __name__ == '__main__':
    main()
