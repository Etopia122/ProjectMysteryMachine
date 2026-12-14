#!/bin/sh
# Build only the PC port (the New 3DS build is separate: n3ds/tools/rebuild.sh).
# Produces build/pc/scooby.exe (release, no console window), build/pc/scooby_debug.exe
# (console, for testing; never packaged) and build/pc/scooby_launcher.exe.
# 32-bit is the release build. PC_ARCH=x64 builds the 64-bit port, which is
# still work in progress, into build/pc-x64 (see pc/PORTING.md).
# usage: sh pc/tools/build.sh
#        PC_ARCH=x64 sh pc/tools/build.sh
set -e
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
cd "$ROOT"
case "${PC_ARCH:-x86}" in
    x86) ARCH=x86; MSYS_DIR=mingw32; BUILD=${PC_BUILD_DIR:-build/pc}; ARCH_FLAGS= ;;
    x64) ARCH=x64; MSYS_DIR=mingw64; BUILD=${PC_BUILD_DIR:-build/pc-x64}; ARCH_FLAGS=-DPC_EXPERIMENTAL_64BIT=ON ;;
    *)   echo "PC_ARCH must be x86 or x64 (not '$PC_ARCH')" >&2; exit 1 ;;
esac
# Put the selected MSYS2 environment's bin first even when MINGW_PREFIX is set:
# CI's msys2 shell can expose only /usr/bin, and gcc, cmake and ninja live in
# the environment's bin. A local Git Bash shell has no MINGW_PREFIX and uses
# the usual C:/msys64 install.
if [ -n "$MINGW_PREFIX" ]; then
    export PATH="$MINGW_PREFIX/bin:$PATH"
elif [ -d "/c/msys64/$MSYS_DIR/bin" ]; then
    export PATH="/c/msys64/$MSYS_DIR/bin:$PATH"
fi
# The compiler has to be the one this architecture needs. A shell from another
# MSYS2 environment carries its own MINGW_PREFIX, and a 32-bit build done with
# a 64-bit gcc (or the reverse) only shows up late, after the long build.
WANT_TRIPLE=$([ "$ARCH" = x64 ] && echo x86_64-w64-mingw32 || echo i686-w64-mingw32)
GCC_BIN=$(command -v gcc || echo "/c/msys64/$MSYS_DIR/bin/gcc")
GOT_TRIPLE=$("$GCC_BIN" -dumpmachine 2>/dev/null || echo '')
if [ "$GOT_TRIPLE" != "$WANT_TRIPLE" ]; then
    echo "gcc is '$GOT_TRIPLE', but PC_ARCH=$ARCH needs $WANT_TRIPLE: run this from an MSYS2 $MSYS_DIR shell, or unset MINGW_PREFIX." >&2
    exit 1
fi
PYTHON=${PYTHON:-python}

cmake -S pc -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release $ARCH_FLAGS
cmake --build "$BUILD" --target scoobygame
# Compile the PC sources once so genstubs can see which symbols they define.
# The link may fail here (the old stub file is still in place); the objects are
# what matter, and the final build below links with the regenerated stubs.
cmake --build "$BUILD" --target scooby || true
"$PYTHON" pc/tools/genstubs.py "$BUILD"
# The stub file is new in the build tree, so configure again to link with it.
cmake -S pc -B "$BUILD" $ARCH_FLAGS
cmake --build "$BUILD"
