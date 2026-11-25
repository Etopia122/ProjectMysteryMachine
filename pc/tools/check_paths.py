#!/usr/bin/env python3
# Fail when a packaged program still names the machine that built it.
#
# The archive has to be reproducible, but "build twice and compare" cannot see a
# broken -ffile-prefix-map: both builds run in the same checkout, so both leak
# the same path and produce the same hash. This looks for the paths of this
# machine instead, wherever the repository sits and in the MSYS2 install.
#
# The release workflow runs it on the packaged programs; package.py runs it on
# a local release folder too.
#
# usage: python pc/tools/check_paths.py EXE [EXE ...]
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def needles():
    """The absolute strings a program built here must not contain."""
    posix = ROOT.as_posix()
    forms = {posix, posix.replace('/', '\\')}
    if len(posix) > 2 and posix[1] == ':' and posix[2] == '/':
        # MSYS2 spells C:/... as /c/..., and both spellings reach the compiler.
        forms.add('/' + posix[0].lower() + posix[2:])
    # The toolchain's install prefix is mapped to /toolchain, so a program that
    # ships should mention MSYS2 nowhere at all.
    return sorted({f.lower() for f in forms if len(f) > 3} | {'msys64'})


def leaks(path):
    """Which needles `path` contains. mingw-w64's assert() puts __FILE__ in a
    wide string, so the path can be there as UTF-16LE as well."""
    data = Path(path).read_bytes().lower()
    return [n for n in needles()
            if n.encode('utf-8') in data or n.encode('utf-16-le') in data]


def main():
    programs = sys.argv[1:]
    if not programs:
        raise SystemExit('usage: python pc/tools/check_paths.py EXE [EXE ...]')
    bad = 0
    for program in programs:
        if not Path(program).is_file():
            raise SystemExit('%s does not exist' % program)
        for needle in leaks(program):
            bad += 1
            print('%s: contains the build path %r' % (program, needle))
    if bad:
        raise SystemExit('%d build path(s) in the packaged programs: the path maps in pc/CMakeLists.txt '
                         "(and pc/tools/build_ffmpeg.sh for FFmpeg's objects) are not covering every path. "
                         'Delete build/ffmpeg and rebuild when its objects predate the maps.' % bad)
    print('%s: no build paths (checkout or MSYS2)' % ', '.join(programs))


if __name__ == '__main__':
    main()
