#!/usr/bin/env python3
# Puts together the PC release folder and archive, both named
# "ProjectMysteryMachine" (ProjectMysteryMachine.zip); an x64 build keeps
# its architecture in the name as it is not the release yet. The version
# lives in the tag, not the file, until the 64-bit port ships: the launcher,
# the game, SDL2.dll + libwinpthread-1.dll,
# recomplauncher.json, a read-me and the third-party licences.
# The version comes from pc/launcher/launcher.rc and the architecture from the
# program itself, so a 32-bit and a 64-bit build name themselves correctly.
# No game data: players extract their own disc with the launcher.
# usage: python pc/tools/package.py   (after sh pc/tools/build.sh)
#
# Before the archive is built the scripted capture check runs
# (pc/tools/captures.py): a visual regression must not reach a release, and a
# release cannot be re-cut once it is out. The check needs the extracted disc;
# without one (CI, a machine with no dump) pass --no-captures, which is the only
# way past it.
# The achievement list is checked too (pc/tools/achievements_emulator.py
# --check): the events the code fires have to match the rows in
# pc/docs/achievements.json, or a row could never unlock. That check needs no
# disc, so --no-captures does not skip it.
import argparse, hashlib, os, re, shutil, struct, subprocess, sys, zipfile
from pathlib import Path

import check_paths  # beside this script: the build-path guard (pc/tools/check_paths.py)

BUILD = Path(os.environ.get('PC_BUILD_DIR', 'build/pc'))
FORBIDDEN = {'.iso', '.gcm', '.rvz', '.wia', '.ciso', '.gcz', '.dol', '.rel', '.hip', '.bik', '.aw', '.txd'}
# PE COFF machine -> the architecture name in the archive.
MACHINES = {0x014c: 'x86', 0x8664: 'x64'}
MSYS_PREFIX = {'x86': 'mingw32', 'x64': 'mingw64'}


def pe_machine(path):
    data = Path(path).read_bytes()
    if data[:2] == b'MZ':
        pe = struct.unpack_from('<I', data, 0x3C)[0]
        if data[pe:pe + 4] == b'PE\0\0':
            return struct.unpack_from('<H', data, pe + 4)[0]
    raise SystemExit('%s is not a Windows program' % path)


def launcher_version():
    rc = (Path(__file__).resolve().parents[1] / 'launcher' / 'launcher.rc').read_text(
        encoding='utf-8', errors='replace').replace('\r', '')
    m = re.search(r'^FILEVERSION\s+(\d+),(\d+),(\d+)', rc, re.M)
    if not m:
        raise SystemExit('pc/launcher/launcher.rc: FILEVERSION not found')
    return '.'.join(m.groups())


for exe in ('scooby.exe', 'scooby_launcher.exe'):
    if not (BUILD / exe).exists():
        raise SystemExit('%s is missing: build it first (sh pc/tools/build.sh)' % (BUILD / exe))
ARCH = MACHINES.get(pe_machine(BUILD / 'scooby.exe'))
if not ARCH:
    raise SystemExit('%s: not an x86 or x64 program' % (BUILD / 'scooby.exe'))
VERSION = launcher_version()
# The 32-bit build is the release, so it takes the plain name that every release
# ships under until the 64-bit one arrives; x64 keeps its architecture in the
# name so the two cannot collide. The version lives in the tag and release title.
NAME = 'ProjectMysteryMachine'
if ARCH != 'x86':
    NAME += ' x64'
OUT = Path('build/dist') / NAME


def find_tool(name):
    exe = name + ('.exe' if os.name == 'nt' else '')
    # The program's own architecture decides which toolchain may touch it.
    candidate = Path('C:/msys64') / MSYS_PREFIX[ARCH] / 'bin' / exe
    if candidate.exists():
        return candidate
    found = shutil.which(exe) or shutil.which(name)
    if found:
        return Path(found)
    raise SystemExit('%s not found: run this from an MSYS2 %s shell (or put its bin on PATH)' % (name, MSYS_PREFIX[ARCH]))


STRIP = find_tool('strip')
OBJDUMP = find_tool('objdump')
BIN = OBJDUMP.parent

README = '''Project: Mystery Machine
========================
Scooby-Doo! Night of 100 Frights - PC port

This is a native Windows version of the GameCube game, built from the
decompiled game code. It contains no game data: you need your own copy of the
game on GameCube (the USA release, disc ID GIHE78) as a disc image (.iso or
.gcm) dumped from your disc.

This archive is the {BUILD} build.

Fan project
-----------
This is an unofficial, non-commercial fan project. It is not affiliated with,
sponsored by or endorsed by Warner Bros. Discovery, Hanna-Barbera, Cartoon
Network, THQ, Heavy Iron Studios or Nintendo. Scooby-Doo! Night of 100
Frights, Scooby-Doo and all related characters and logos belong to their
respective owners. This archive holds no game data and no part of the game;
you must own the disc to use it.

The launcher uses third-party clip art for its Scooby-Doo badge and Mystery
Machine van. Those images are offered by their sources for personal use only,
are not licensed for redistribution or commercial use, and are embedded in
scooby_launcher.exe. Treat this archive as a personal fan build: do not sell it
or republish the artwork on its own. The full statement is in
licences/FAN-PROJECT-NOTICE.txt; the project's CC0 licence does not cover the
artwork or the game.

Getting started
---------------
1. Run scooby_launcher.exe.
2. On the "Game files" page, choose your disc image and press "Extract game
   files". The game's files (about 1.1 GB) are copied into the "data" folder
   here. You only do this once. Compressed images (RVZ, WIA, CISO, GCZ) have
   to be converted to a plain ISO first, e.g. with Dolphin's Convert File.
3. Pick your display, graphics and control settings, then press Play.

The settings are kept in scooby.ini; scooby.exe can also be started directly.
Your saves go in the "save" folder here.

Settings
--------
Display:  resolution, windowed / borderless / exclusive fullscreen, aspect
          ratio (widescreen shows more at the sides, with the HUD in the
          corners; the title screen and movies stay 4:3), anti-aliasing,
          vertical sync.
Graphics: draw distance (moves the far edge of the view and the fog back),
          effects distance (how far particle effects show), texture filtering,
          frame rate (30 as on the GameCube, or 60 with the same jumps and
          timings), field of view, brightness, shadow quality.
Controls: every GameCube button for the keyboard (one or more keys) and for a
          controller (any button or trigger), swapping the analog sticks, and
          the debug menu toggle (off by default).
Game:     skipping the company logo movies at start, and launch options:
          extra switches for scooby.exe, e.g. PC_STATS=1, which are
          handed over as environment variables when it starts.

Default controls
----------------
Keyboard:   WASD or arrows move, I J K L turn the camera (C-stick),
            Space = A, Shift = B, E = X, R = Y, Enter = Start, Q = L, Tab = R,
            F = Z, number pad 8 4 2 6 = D-pad.
Controller: buttons as labelled, triggers = L and R, right bumper = Z, left
            stick moves, right stick is the camera.
While playing: Alt+Enter or F11 switches fullscreen. With the debug menu
enabled in Controls, F1 (or the controller's Back / View button) opens it and
F3 shows Scooby's position.

Third-party software
--------------------
SDL2 and zlib (zlib licence), libwinpthread (mingw-w64 runtime, MIT licence), FFmpeg
(LGPL 2.1 or later; only its Bink decoders, linked into scooby.exe) and Recomp
Achievements with rcheevos and cJSON (MIT) - see the licences folder. FFmpeg's source:
https://ffmpeg.org/releases/ffmpeg-8.1.1.tar.xz, built with
pc/tools/build_ffmpeg.sh from this port's source.

Licence
-------
What this archive contains and under what terms:

- The launcher and port tooling are project code, released under CC0 1.0 by
  their authors. The decompiled game code they are built from is not ours to
  license: it stays the copyright of the game's owners.
- SDL2, zlib, libwinpthread, FFmpeg and Recomp Achievements (with rcheevos and
  cJSON) keep their own licences (see above); their texts are in the licences
  folder.
- The launcher's Scooby-Doo badge, Mystery Machine van and file icon are
  third-party clip art licensed for personal use only. They are not licensed
  to you for redistribution, reuse or commercial use, and are removed on
  request. See licences/FAN-PROJECT-NOTICE.txt and the project page for the
  takedown contact.

This archive contains no game data. Do not sell it, and do not republish the
artwork or the game on their own.
'''


def strip_copy(src, dst):
    shutil.copy2(src, dst)
    subprocess.run([str(STRIP), '--strip-debug', str(dst)], check=True)
    # strip stamps the copy in the PE header with the current time, and a
    # checksum over it, so the same source would pack differently on every
    # build. Both fields are cleared: nothing reads them in an exe, and the
    # archive has to hash the same each time for a rebuild to be checkable.
    data = bytearray(dst.read_bytes())
    if data[:2] == b'MZ':
        pe = struct.unpack_from('<I', data, 0x3C)[0]
        if data[pe:pe + 4] == b'PE\0\0':
            struct.pack_into('<I', data, pe + 8, 0)     # COFF TimeDateStamp
            struct.pack_into('<I', data, pe + 0x58, 0)  # optional header CheckSum
            dst.write_bytes(bytes(data))


def imports(path):
    out = subprocess.run([str(OBJDUMP), '-p', str(path)], capture_output=True, text=True).stdout
    return re.findall(r'DLL Name: (\S+)', out)


def msys_file(*parts):
    """A licence text from the toolchain this build used, else from the default
    install of that architecture."""
    for base in (BIN.parent, Path('C:/msys64') / MSYS_PREFIX[ARCH]):
        candidate = base.joinpath(*parts)
        if candidate.exists():
            return candidate
    return None


def sdl_license():
    found = msys_file('share', 'licenses', 'SDL2', 'LICENSE.txt')
    if not found:
        raise SystemExit('SDL2 licence not found; install the %s SDL2 package' % MSYS_PREFIX[ARCH])
    return found


def winpthread_license():
    return msys_file('share', 'licenses', 'winpthreads', 'COPYING')


def zlib_license():
    found = msys_file('share', 'licenses', 'zlib', 'LICENSE')
    if not found:
        raise SystemExit('zlib licence not found; install the %s zlib package' % MSYS_PREFIX[ARCH])
    return found


def ffmpeg_source():
    # Only the licence texts come from here, and they are the same release in
    # either tree; prefer the one this architecture was built against.
    roots = [Path('build/ffmpeg-x64'), Path('build/ffmpeg')] if ARCH == 'x64' else [Path('build/ffmpeg')]
    for root in roots:
        for candidate in sorted(root.glob('ffmpeg-*')):
            if (candidate / 'COPYING.LGPLv2.1').exists() and (candidate / 'LICENSE.md').exists():
                return candidate
    raise SystemExit('minimal FFmpeg source not found: run sh pc/tools/build_ffmpeg.sh first')


parser = argparse.ArgumentParser(description='Package the PC release archive.')
parser.add_argument('--no-captures', action='store_true',
                    help='skip the capture check (no disc data, e.g. CI)')
args = parser.parse_args()
# The list and the code must name the same events, or a renamed event ships as a
# row that never unlocks. No disc or GPU needed, so this runs on every package.
print('achievement check: pc/tools/achievements_emulator.py --check', flush=True)
achievements = subprocess.run(
    [sys.executable, str(Path(__file__).with_name('achievements_emulator.py')), '--check'])
if achievements.returncode != 0:
    raise SystemExit('the achievement list and the code disagree: fix the names in pc/docs/achievements.json')
if not args.no_captures:
    data = Path(os.environ.get('SCOOBY_DATA') or Path(__file__).resolve().parents[2] / 'game' / 'files')
    if not data.is_dir():
        raise SystemExit('the capture check needs the extracted disc (%s): extract your disc, or pass '
                         '--no-captures to package without the visual check' % data)
    print('capture check: pc/tools/captures.py', flush=True)
    check = subprocess.run([sys.executable, str(Path(__file__).with_name('captures.py'))])
    if check.returncode != 0:
        raise SystemExit('the capture check failed: fix the regression, or run '
                         'pc/tools/captures.py --force-update if the new look is intended')

if OUT.exists():
    shutil.rmtree(OUT)
(OUT / 'licences').mkdir(parents=True)
for exe in ('scooby.exe', 'scooby_launcher.exe'):
    strip_copy(BUILD / exe, OUT / exe)
# The MinGW DLLs the programs import (SDL2.dll, plus the launcher's
# libwinpthread-1.dll). Everything else is static.
dlls, todo = set(), [OUT / 'scooby.exe', OUT / 'scooby_launcher.exe']
while todo:
    for name in imports(todo.pop()):
        if name.lower() not in dlls and (BIN / name).exists():
            dlls.add(name.lower())
            shutil.copy2(BIN / name, OUT / name)
            todo.append(BIN / name)
readme = README.replace('{BUILD}', '%s (%s-bit)' % (ARCH, 32 if ARCH == 'x86' else 64))
(OUT / 'README.txt').write_text(readme.replace('\n', '\r\n'), encoding='utf-8', newline='')
shutil.copy2(sdl_license(), OUT / 'licences' / 'SDL2.txt')
# The mod importer uses zlib (static), so its licence travels with the archive.
shutil.copy2(zlib_license(), OUT / 'licences' / 'zlib.txt')
wp = winpthread_license()
if wp and (OUT / 'libwinpthread-1.dll').exists():
    shutil.copy2(wp, OUT / 'licences' / 'libwinpthread.txt')
# Recomp Achievements (pc/third_party/rl-achievements), linked into scooby.exe,
# with the MIT parts it carries.
sdk = Path(__file__).resolve().parents[1] / 'third_party' / 'rl-achievements'
shutil.copy2(sdk / 'LICENSE', OUT / 'licences' / 'Recomp-Achievements.txt')
shutil.copy2(sdk / 'third_party' / 'rcheevos' / 'LICENSE', OUT / 'licences' / 'rcheevos.txt')
shutil.copy2(sdk / 'third_party' / 'cjson' / 'LICENSE', OUT / 'licences' / 'cJSON.txt')
ffmpeg = ffmpeg_source()
shutil.copy2(ffmpeg / 'COPYING.LGPLv2.1', OUT / 'licences' / 'FFmpeg-LGPL-2.1.txt')
shutil.copy2(ffmpeg / 'LICENSE.md', OUT / 'licences' / 'FFmpeg-LICENSE.md')
# The fan-project / artwork notice travels with every archive.
shutil.copy2('NOTICE', OUT / 'licences' / 'FAN-PROJECT-NOTICE.txt')
# RecompLauncher reads this beside the programs: the disc check, the windowless
# extraction step and the settings it shows on the game's page. It has to sit at
# the top of the archive, so it cannot be left behind.
if not Path('recomplauncher.json').exists():
    raise SystemExit('recomplauncher.json is missing: it ships at the top of every release')
shutil.copy2('recomplauncher.json', OUT / 'recomplauncher.json')

# Guard the "no game assets" promise. This is deliberately checked after the
# folder is assembled, before it becomes an archive.
bad = [p for p in OUT.rglob('*') if p.is_file() and p.suffix.lower() in FORBIDDEN]
if bad:
    raise SystemExit('game data leaked into the release: ' + ', '.join(str(p) for p in bad))
if not (OUT / 'scooby_launcher.exe').exists():
    raise SystemExit('the launcher is missing from the release')
# The same guard the release workflow runs: a package must not name the machine
# that built it (pc/tools/check_paths.py explains why a rebuild cannot show it).
for exe in ('scooby.exe', 'scooby_launcher.exe'):
    found = check_paths.leaks(OUT / exe)
    if found:
        raise SystemExit('%s names the machine it was built on (%s): fix the path maps in '
                         'pc/CMakeLists.txt / pc/tools/build_ffmpeg.sh and rebuild'
                         % (exe, ', '.join(found)))

# Reproducible archive: a fixed timestamp, mode and order for every entry, so
# two builds of the same source produce the same bytes (and so the same
# SHA-256 the release publishes). Without this the zip records each file's
# mtime, and no two builds agree. The programs themselves are kept free of
# build timestamps by the link flags in pc/CMakeLists.txt.
ZIP_TIME = (1980, 1, 1, 0, 0, 0)
archive = OUT.parent / (NAME + '.zip')
if archive.exists():
    archive.unlink()
with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for f in sorted(p for p in OUT.rglob('*') if p.is_file()):
        name = '%s/%s' % (NAME, f.relative_to(OUT).as_posix())
        info = zipfile.ZipInfo(name, date_time=ZIP_TIME)
        info.compress_type = zipfile.ZIP_DEFLATED
        info.create_system = 3  # Unix, so the archive does not depend on the host
        info.external_attr = 0o100644 << 16
        z.writestr(info, f.read_bytes())
digest = hashlib.sha256()
with open(archive, 'rb') as f:
    for chunk in iter(lambda: f.read(1 << 20), b''):
        digest.update(chunk)
size = sum(f.stat().st_size for f in OUT.rglob('*') if f.is_file())
print('%s (v%s): %d files, %.1f MB (%s, %.1f MB); DLLs: %s' % (OUT, VERSION, sum(1 for f in OUT.rglob('*') if f.is_file()),
      size / 1e6, archive, archive.stat().st_size / 1e6, ', '.join(sorted(dlls))))
checksum = digest.hexdigest()
checksum_file = archive.parent / (archive.name + '.sha256')
# LF endings so sha256sum -c works on other platforms too.
checksum_file.write_text('%s  %s\n' % (checksum, archive.name), encoding='ascii', newline='\n')
print('SHA-256: %s' % checksum)
