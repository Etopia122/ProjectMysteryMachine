#!/usr/bin/env python3
# Check a packaged PC release: the launcher must be present, the game must be
# present, and no game assets or disc images may be inside.
# The archive is named ProjectMysteryMachine.zip (an x64 build adds " x64"),
# and its top-level folder is read from the archive instead of being assumed.
# The expected file name comes from the architecture of the packaged programs,
# so a release cannot quietly drift back to a versioned or differently spelled
# name: the download link in the notes and README depends on it.
# usage: python pc/tools/verify_release.py [ARCHIVE]
import json, struct, sys, zipfile
from pathlib import Path

# PE COFF machine -> (architecture, the name that architecture ships under).
# 32-bit is the release and takes the plain name; x64 keeps its architecture in
# the name because both will ship once the 64-bit port is done. Keep in step
# with pc/tools/package.py.
NAMES = {0x014c: ('x86', 'ProjectMysteryMachine.zip'),
         0x8664: ('x64', 'ProjectMysteryMachine x64.zip')}


def pe_machine(data):
    if data[:2] == b'MZ':
        pe = struct.unpack_from('<I', data, 0x3C)[0]
        if data[pe:pe + 4] == b'PE\0\0':
            return struct.unpack_from('<H', data, pe + 4)[0]
    return None


if len(sys.argv) > 1:
    archive = Path(sys.argv[1])
else:
    found = sorted(Path('build/dist').glob('ProjectMysteryMachine*.zip'))
    if len(found) != 1:
        raise SystemExit('usage: python pc/tools/verify_release.py ARCHIVE\n'
                         'archives in build/dist: ' + (', '.join(p.name for p in found) or 'none'))
    archive = found[0]
if not archive.exists():
    raise SystemExit('%s does not exist' % archive)

forbidden_suffixes = {'.iso', '.gcm', '.rvz', '.wia', '.ciso', '.gcz', '.dol', '.rel', '.hip', '.bik', '.aw', '.txd'}

with zipfile.ZipFile(archive) as z:
    names = set(z.namelist())
    roots = {n.split('/')[0] for n in names if '/' in n}
    if len(roots) != 1:
        raise SystemExit('the archive needs exactly one top-level folder, found %d' % len(roots))
    root = roots.pop()
    required = {root + '/' + name for name in (
        'scooby.exe',
        'scooby_launcher.exe',
        'SDL2.dll',
        'libwinpthread-1.dll',
        'README.txt',
        'recomplauncher.json',
        'licences/FAN-PROJECT-NOTICE.txt',
    )}
    missing = sorted(required - names)
    if missing:
        raise SystemExit('release is missing: ' + ', '.join(missing))
    # The archive's name is part of the release: the notes, the README and the
    # download links all quote it. Read the architecture the archive actually
    # contains rather than trusting the build that produced it.
    machine = pe_machine(z.read(root + '/scooby.exe'))
    # The launcher reads this beside the programs; a broken one is skipped and
    # players lose Easy Setup, so it has to parse.
    manifest = json.loads(z.read(root + '/recomplauncher.json'))

if machine not in NAMES:
    raise SystemExit('%s/scooby.exe: not an x86 or x64 program' % root)
arch, expected = NAMES[machine]
if archive.name != expected:
    raise SystemExit('%s: the %s build ships as %s, so every release keeps the same '
                     'download name (rename pc/tools/package.py, not the archive)'
                     % (archive.name, arch, expected))

if manifest.get('format') != 1:
    raise SystemExit('recomplauncher.json: format must be 1')
# The console build is for testing only.
debug_exes = sorted(n for n in names if '_debug' in n.lower())
if debug_exes:
    raise SystemExit('release contains a debug build: ' + ', '.join(debug_exes))
forbidden_roots = tuple(root + '/' + p for p in ('data/', 'game/', 'orig/'))
bad = sorted(n for n in names
             if n.lower().endswith(tuple(forbidden_suffixes)) or n.startswith(forbidden_roots))
if bad:
    raise SystemExit('release contains game data: ' + ', '.join(bad))

print('%s: launcher present, no game assets, %d files' % (archive, len(names)))
