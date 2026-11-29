#!/usr/bin/env python3
# Check a packaged PC release: the launcher must be present, the game must be
# present, and no game assets or disc images may be inside.
# The archive and its top-level folder are named
# "ProjectMysteryMachine-Windows <version>" (an x64 build adds " x64"), so the
# folder name is read from the archive instead of being assumed.
# usage: python pc/tools/verify_release.py [ARCHIVE]
import json, sys, zipfile
from pathlib import Path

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
    # The launcher reads this beside the programs; a broken one is skipped and
    # players lose Easy Setup, so it has to parse.
    manifest = json.loads(z.read(root + '/recomplauncher.json'))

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
