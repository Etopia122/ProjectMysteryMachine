#!/bin/sh
# Builds the minimal static FFmpeg the PC port links: Bink video and audio
# from files, nothing else (LGPL, no external libraries, no DLLs).
# 32-bit is the release build; the 64-bit one belongs to the in-progress x64
# port and is only built when asked for.
# Needs MSYS2 with mingw-w64-i686-gcc (x86) or mingw-w64-x86_64-gcc (x64),
# make and diffutils:
#   pacman -S --needed make diffutils
# usage: sh pc/tools/build_ffmpeg.sh              # x86 -> build/ffmpeg
#        PC_ARCH=x64 sh pc/tools/build_ffmpeg.sh  # x64 -> build/ffmpeg-x64
set -e
VER=8.1.1
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
case "${PC_ARCH:-x86}" in
    x86) ARCH=x86; FF_ARCH=x86;    MSYS_DIR=mingw32; DIR="$ROOT/build/ffmpeg" ;;
    x64) ARCH=x64; FF_ARCH=x86_64; MSYS_DIR=mingw64; DIR="$ROOT/build/ffmpeg-x64" ;;
    *)   echo "PC_ARCH must be x86 or x64 (not '$PC_ARCH')" >&2; exit 1 ;;
esac
PREFIX="${MINGW_PREFIX:-/c/msys64/$MSYS_DIR}"
# MINGW_PREFIX is inherited from whichever MSYS2 shell started this, so it can
# name another environment. configure would use that gcc and fail with only
# "gcc is unable to create an executable file", so check the target first.
WANT_TRIPLE=$([ "$ARCH" = x64 ] && echo x86_64-w64-mingw32 || echo i686-w64-mingw32)
GOT_TRIPLE=$("$PREFIX/bin/gcc.exe" -dumpmachine 2>/dev/null || echo '')
if [ "$GOT_TRIPLE" != "$WANT_TRIPLE" ]; then
    echo "$PREFIX/bin/gcc.exe is '$GOT_TRIPLE', but PC_ARCH=$ARCH needs $WANT_TRIPLE: unset MINGW_PREFIX or point it at /c/msys64/$MSYS_DIR." >&2
    exit 1
fi
mkdir -p "$DIR" && cd "$DIR"

if [ ! -d ffmpeg-$VER ]; then
    [ -f ffmpeg-$VER.tar.xz ] || curl -fsSLO https://ffmpeg.org/releases/ffmpeg-$VER.tar.xz
    [ -f ffmpeg-$VER.tar.xz.asc ] || curl -fsSLO https://ffmpeg.org/releases/ffmpeg-$VER.tar.xz.asc
    # Check the release signature against FFmpeg's release signing key.
    if command -v gpg >/dev/null; then
        export GNUPGHOME="$DIR/gnupg"
        mkdir -p "$GNUPGHOME"
        [ -f ffmpeg-devel.asc ] || curl -fsSLO https://ffmpeg.org/ffmpeg-devel.asc
        gpg -q --import ffmpeg-devel.asc
        gpg --verify ffmpeg-$VER.tar.xz.asc ffmpeg-$VER.tar.xz 2>&1 |
            grep -q "FCF9 86EA 15E6 E293 A564  4F10 B432 2F04 D676 58D8" ||
            { echo "ffmpeg-$VER.tar.xz: bad or unknown signature"; exit 1; }
    fi
    tar xf ffmpeg-$VER.tar.xz
fi

export PATH="$PREFIX/bin:/usr/bin:$PATH"
mkdir -p obj && cd obj
../ffmpeg-$VER/configure --prefix="$DIR/install" \
    --arch="$FF_ARCH" --target-os=mingw32 --cc=gcc \
    --enable-static --disable-shared \
    --disable-programs --disable-doc --disable-network --disable-autodetect \
    --disable-everything --disable-avdevice --disable-avfilter \
    --enable-avformat --enable-avcodec --enable-swscale --enable-swresample \
    --enable-demuxer=bink --enable-decoder=bink,binkaudio_rdft,binkaudio_dct \
    --enable-protocol=file --disable-x86asm --enable-w32threads >configure.log
# Reproducible objects: the compiler records the path of every file it compiles,
# and FFmpeg puts __FILE__ into its log messages, so without these maps the
# archive would depend on where the build tree sits. configure rewrites
# --extra-cflags and chokes on the "=" in a map, so they go into the generated
# config.mak instead. Each path is mapped in every spelling it reaches the
# compiler in: MSYS2 passes /c/... to some commands and C:/... to others, and a
# map only rewrites the exact string. The executable gets the same treatment in
# pc/CMakeLists.txt.
maps=""
map_path() {  # map_path ABSOLUTE_PATH MAPPED_NAME
    for p in "$(cygpath -u "$1" 2>/dev/null || echo "$1")" \
             "$1" \
             "$(cygpath -m "$1" 2>/dev/null || echo "$1")"; do
        maps="$maps -ffile-prefix-map=$p=$2"
    done
}
map_path "$DIR/ffmpeg-$VER" /ffmpeg
map_path "$PREFIX" /toolchain
printf 'CFLAGS := $(CFLAGS)%s\n' "$maps" >> ffbuild/config.mak
# configure also writes its own command line into config.h, and that literal
# keeps the absolute --prefix; a path map cannot rewrite a string literal. No
# program is built here and the string is informational only, but it names the
# builder's tree, so record the prefix relative to the install instead.
sed -i 's|--prefix=[^ "]*|--prefix=install|' config.h
make -j"$(nproc)" >make.log 2>&1
make install >>make.log 2>&1
echo "FFmpeg $VER ($FF_ARCH) installed to $DIR/install"
