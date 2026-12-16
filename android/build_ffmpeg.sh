#!/bin/sh
# Builds FFmpeg for the Android version (cutscenes, music and sounds: the Steam copy's and mods'), only the parts
# runtime/movie.c, music.c and sound_mod.c use, as shared libraries (LGPL, loaded beside libmain.so).
#
#   android/build_ffmpeg.sh [arm64-v8a] [armeabi-v7a]      (both by default)
#
# Into build-android-ffmpeg/<abi>/{include,lib}, where CMakeLists.txt and android/build_apk.py look. Linux, macOS or
# Git Bash on Windows; needs the NDK (ANDROID_NDK_HOME, else the SDK's newest) and a C compiler for the machine
# itself (HOST_CC, default clang). The NDK brings make.
set -e
VERSION=8.1.4
API=26
ROOT=$(cd "$(dirname "$0")/.." && pwd)
WORK=$ROOT/build-android-ffmpeg
TAR=$WORK/ffmpeg-$VERSION.tar.xz

case $(uname -s) in
    MINGW*|MSYS*) HOST=windows-x86_64 EXE=.exe SDK=$(cygpath -u "${ANDROID_HOME:-$LOCALAPPDATA/Android/Sdk}") ;;
    Darwin) HOST=darwin-x86_64 EXE= SDK=${ANDROID_HOME:-$HOME/Library/Android/sdk} ;;
    *) HOST=linux-x86_64 EXE= SDK=${ANDROID_HOME:-$HOME/Android/Sdk} ;;
esac
NDK=${ANDROID_NDK_HOME:-$(ls -d "$SDK"/ndk/* | sort -V | tail -1)}
[ "$HOST" != windows-x86_64 ] || NDK=$(cygpath -m "$NDK")
BIN=$NDK/toolchains/llvm/prebuilt/$HOST/bin
MAKE=$NDK/prebuilt/$HOST/bin/make$EXE
JOBS=$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)

mkdir -p "$WORK"
[ -f "$TAR" ] || curl -sSLfo "$TAR" "https://ffmpeg.org/releases/ffmpeg-$VERSION.tar.xz"
echo "8155bdaf6640bfcec206d543a152832d1737a225eb64edf7d9e4f912f0f04bac  $TAR" | sha256sum -c -

[ $# -gt 0 ] || set -- arm64-v8a armeabi-v7a
for ABI in "$@"; do
    case $ABI in
        arm64-v8a) ARCH=aarch64 CPU=armv8-a TARGET=aarch64-linux-android$API ;;
        armeabi-v7a) ARCH=arm CPU=armv7-a TARGET=armv7a-linux-androideabi$API ;;
        *) echo "unknown ABI: $ABI" >&2; exit 1 ;;
    esac
    OBJ=$WORK/obj-$ABI
    rm -rf "$OBJ" "$WORK/$ABI"
    mkdir -p "$OBJ"
    tar xf "$TAR" -C "$OBJ" --strip-components=1 # built in its source folder: relative paths, which Windows' make reads
    cd "$OBJ"
    export TMPDIR="$OBJ" # on Windows the default has backslashes, which configure loses
    # Formats and codecs: what the mods' readme files promise (MP4 with H.264 or H.265; Ogg Vorbis, Opus, FLAC, MP3,
    # WAV, M4A, AAC), and the Steam copy's (H.264 and AAC in MP4; HCA and PCM).
    ./configure --prefix="../$ABI" --enable-cross-compile --target-os=android --arch=$ARCH --cpu=$CPU \
        --cc="$BIN/clang$EXE --target=$TARGET" --cxx="$BIN/clang++$EXE --target=$TARGET" --host-cc="${HOST_CC:-clang}" \
        --ar="$BIN/llvm-ar$EXE" --ranlib="$BIN/llvm-ranlib$EXE" --nm="$BIN/llvm-nm$EXE" --strip="$BIN/llvm-strip$EXE" \
        --enable-pic --enable-neon --enable-shared --disable-static --disable-programs --disable-doc --disable-debug \
        --disable-autodetect --disable-network --disable-avdevice --disable-avfilter --disable-everything \
        --enable-protocol=file --enable-demuxer=mov,matroska,ogg,flac,mp3,wav,aac,hca,pcm_s16le \
        --enable-decoder=h264,hevc,aac,hca,vorbis,opus,flac,mp3float,alac,pcm_u8,pcm_s16le,pcm_s16be,pcm_s24le,pcm_s32le,pcm_f32le,pcm_f64le \
        --enable-parser=h264,hevc,aac,vorbis,opus,flac,mpegaudio \
        --extra-ldflags="-Wl,-z,max-page-size=16384" || { tail -30 ffbuild/config.log; exit 1; }
    "$MAKE" -j"$JOBS" SHELL="$(command -v sh)"
    "$MAKE" install SHELL="$(command -v sh)"
    cp "COPYING.LGPLv2.1" "$WORK/$ABI/"
done
