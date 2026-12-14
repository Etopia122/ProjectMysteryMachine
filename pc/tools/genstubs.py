#!/usr/bin/env python3
# Generate <build>/stubs_gen.S: a placeholder definition for every symbol the
# game library needs but nothing on PC provides yet, so the executable links.
#   functions -> log the name once (pc_stub_hit) and return 0
#   data      -> zeroed storage, sized from the decomp's symbols.txt
# Rerun after adding real implementations; anything now defined drops out.
#
# usage: python pc/tools/genstubs.py [build dir]
import os, re, shutil, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BUILD = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / 'build' / 'pc'


def cache(key):
    """A value from the CMake cache. The build knows which architecture and
    which FFmpeg tree it uses, so this works for x86 and x64 alike."""
    try:
        text = (BUILD / 'CMakeCache.txt').read_text(encoding='utf-8', errors='replace')
    except OSError:
        return None
    for line in text.splitlines():
        if line.startswith(key + ':'):
            return line.split('=', 1)[1]
    return None


def find_tool(name):
    exe = name + ('.exe' if os.name == 'nt' else '')
    # PATH first: build.sh puts the toolchain it configured with on it, and the
    # x86 and x64 nm must not be mixed up.
    found = shutil.which(exe) or shutil.which(name)
    if found:
        return Path(found)
    for prefix in (os.environ.get('MINGW_PREFIX'), 'C:/msys64/mingw32', 'C:/msys64/mingw64'):
        if prefix:
            candidate = Path(prefix) / 'bin' / exe
            if candidate.exists():
                return candidate
    raise SystemExit('%s not found: run this from an MSYS2 shell with the port toolchain on PATH' % name)


NM = find_tool('nm')
CXXFILT = find_tool('c++filt')
OBJDUMP = find_tool('objdump')
BIN = NM.parent
env = dict(os.environ, PATH=str(BIN) + os.pathsep + os.environ.get('PATH', ''))


def pointer_bits():
    """32 or 64, read from the objects being stubbed. CMAKE_SIZEOF_VOID_P is
    not always in the cache, and guessing wrong emits the wrong assembly."""
    out = subprocess.run([str(OBJDUMP), '-f', str(BUILD / 'libscoobygame.a')],
                         capture_output=True, text=True, env=env).stdout
    if 'pe-x86-64' in out:
        return 64
    if 'pe-i386' in out:
        return 32
    return 64 if cache('CMAKE_SIZEOF_VOID_P') == '8' else 32


BITS = pointer_bits()
# In the build tree: the 32-bit and 64-bit builds must not share stubs, and the
# checked-in pc/src/stubs_gen.S is only the bootstrap for a first configure.
OUT = BUILD / 'stubs_gen.S'

def nm(*args):
    return subprocess.run([str(NM), *args], capture_output=True, text=True, env=env).stdout

# Everything defined on PC: the game library, the PC sources (excluding old
# stubs) and the achievement client's library, whose C sources are otherwise
# unknown here. The PC objects live in the scooby_pc object library; scooby.dir
# is scanned too because an older configure leaves objects there.
defined, undefined = set(), set()
pc_dirs = [BUILD / 'CMakeFiles' / name for name in ('scooby_pc.dir', 'scooby.dir')]
objs = [p for p in (BUILD / 'libscoobygame.a', BUILD / 'libmod_lib.a',
                    BUILD / 'rl-achievements' / 'librl_achievements.a')
        if p.exists()]
objs += [p for d in pc_dirs for p in d.rglob('*.obj') if 'stubs_gen' not in p.name]
for o in objs:
    for l in nm(str(o)).splitlines():
        parts = l.split()
        if len(parts) == 3 and parts[1] in 'TDBRCVWS':
            defined.add(parts[2])
        elif len(parts) == 2 and parts[0] == 'U':
            undefined.add(parts[1])

# The minimal static FFmpeg the port links (pc/tools/build_ffmpeg.sh), which is
# what the link uses wherever build/ffmpeg/install exists. Only its definitions
# count: its members' undefined symbols are satisfied by that same link. Without
# this the FFmpeg calls in pc/src/fmv.cpp look missing and get stubbed, which
# silently drops the codec code from the executable unless the shared
# mingw-w64-i686-ffmpeg import libraries happen to be installed.
ffmpeg_lib = Path(cache('PC_FFMPEG_DIR') or ROOT / 'build' / 'ffmpeg' / 'install') / 'lib'
for library in sorted(ffmpeg_lib.glob('lib*.a')):
    for l in nm('-g', '--defined-only', str(library)).splitlines():
        parts = l.split()
        if len(parts) == 3:
            defined.add(parts[2])

# Whatever the C/C++ runtime and Windows import libraries provide.
libs = ['libmsvcrt.a', 'libstdc++.a', 'libgcc.a', 'libkernel32.a', 'libmingwex.a', 'libmingw32.a',
        'libucrt.a', 'libucrtbase.a', 'libmoldname.a', 'libgcc_eh.a', 'libwinpthread.a', 'libpthread.a',
        'crt2.o', 'crtbegin.o', 'crtend.o', 'libuser32.a', 'libgdi32.a', 'libopengl32.a', 'libwinmm.a',
        'libSDL2.dll.a', 'libSDL2.a', 'libavformat.dll.a', 'libavcodec.dll.a', 'libswscale.dll.a',
        'libswresample.dll.a', 'libavutil.dll.a']
# PREFIX/lib/gcc/<triplet>/<version>: whichever toolchain is on PATH.
gcclib = next((d for d in (BIN.parent / 'lib' / 'gcc').glob('*/*') if (d / 'libgcc.a').exists()), None)
for name in libs:
    for d in [BIN.parent / 'lib', BIN.parent / 'i686-w64-mingw32' / 'lib', gcclib]:
        if d and (d / name).exists():
            for l in nm('-g', '--defined-only', str(d / name)).splitlines():
                parts = l.split()
                if len(parts) == 3:
                    defined.add(parts[2])
                    defined.add(parts[2].replace('__imp_', ''))

need = sorted(s for s in undefined if s not in defined and not s.startswith('__imp_'))

# Data symbols and sizes from the decomp (C names carry a leading underscore on
# i386). The sizes are the GameCube's: a 64-bit build needs the layouts widened,
# which is part of the x64 port (pc/PORTING.md).
sizes = {}
for l in open(ROOT / 'config' / 'GIHE78' / 'symbols.txt'):
    m = re.match(r'(\S+) = \.\w+:0x\w+; // type:(\w+) size:0x(\w+)', l)
    if m:
        sizes[m.group(1)] = (m.group(2), int(m.group(3), 16))
demangled = dict(zip(need, subprocess.run([str(CXXFILT)], input='\n'.join(need), capture_output=True,
                                          text=True, env=env).stdout.splitlines()))

lines = ['# Generated by pc/tools/genstubs.py -- do not edit.', '    .text']
data = []
for i, s in enumerate(need):
    plain = s[1:] if s.startswith('_') and not s.startswith('__Z') else s
    dm = demangled.get(s, s)
    kind, size = sizes.get(plain, (None, 0))
    is_data = kind == 'object' or (s.startswith('__Z') and '(' not in dm)
    if is_data:
        data.append((s, max(size, 0x100)))
        continue
    if BITS == 64:
        # Windows x64: the name goes in rcx, and the call needs 32 bytes of
        # shadow space (subq $40 keeps the stack 16-byte aligned).
        lines += ['    .globl %s' % s, '%s:' % s, '    subq $40, %rsp',
                  '    leaq Lname%d(%%rip), %%rcx' % i, '    call pc_stub_hit',
                  '    addq $40, %rsp', '    xorl %eax, %eax', '    ret']
    else:
        lines += ['    .globl %s' % s, '%s:' % s, '    pushl $Lname%d' % i, '    call _pc_stub_hit',
                  '    addl $4, %esp', '    xorl %eax, %eax', '    ret']
lines.append('    .section .rdata,"dr"')
for i, s in enumerate(need):
    lines.append('Lname%d: .asciz "%s"' % (i, demangled.get(s, s).replace('"', '')))
lines.append('    .bss')
for s, size in data:
    lines += ['    .globl %s' % s, '    .balign 32', '%s: .space %d' % (s, size)]
OUT.write_text('\n'.join(lines) + '\n')
print('%d stubs for %d-bit (%d functions, %d data) -> %s' %
      (len(need), BITS, len(need) - len(data), len(data), OUT))
