#!/bin/bash
# Engine-only Android build: libslic3r + the U1C kernel + the headless slicer CLI (slicer_perf_test),
# no wxWidgets, no GUI, no GL. This is the M0 gate: if slicer_perf_test slices a 3MF on a device,
# the engine baseline is proven and the mobile core can be retargeted onto it.
#
# usage: android/build-engine.sh [arm64-v8a|x86_64]        (deps must be built first: build-deps.sh)
#        SKIP_CONFIGURE=1 android/build-engine.sh          (reuse the last configure)
set -e
ABI=${1:-arm64-v8a}
source "$(cd "$(dirname "$0")" && pwd)/env.sh"
require_ndk
source "$R/android/configure-engine.sh"

PREFIX="$DEPS_ROOT/$ABI/usr/local"
if [ ! -d "$PREFIX/include" ]; then
    echo "Dependencies for $ABI are missing: run android/build-deps.sh $ABI first" >&2
    exit 1
fi

B="$R/build/engine-$ABI"
if [ -z "$SKIP_CONFIGURE" ]; then
    configure_engine "$ABI" "$B" -DSLIC3R_BUILD_PERF_TEST=ON
fi

cmake --build "$B" -j "$JOBS" --target slicer_perf_test

# The Release binary keeps symbols and statically links the dependency archives (~830 MB); strip it so
# the artifact is small enough to push to a phone.
BIN="$B/src/slicer_perf_test/slicer_perf_test"
STRIP="$ANDROID_NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip"
if [ -x "$STRIP" ]; then
    before=$(du -h "$BIN" | cut -f1)
    "$STRIP" "$BIN"
    echo "stripped $BIN: $before -> $(du -h "$BIN" | cut -f1)"
else
    echo "llvm-strip not found, leaving $BIN unstripped" >&2
fi

echo
echo "engine built: $B/src/slicer_perf_test/slicer_perf_test"
echo "next: adb push it with resources and run it on a device. The binary links libc++_shared.so," 
echo "(ANDROID_STL=c++_shared) which is not in /system, so push it too:"
echo "  adb push \"$ANDROID_NDK/toolchains/llvm/prebuilt/linux-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so\" /data/local/tmp/"
echo "  adb push $B/src/slicer_perf_test/slicer_perf_test /data/local/tmp/"
echo "  adb push <model>.3mf /data/local/tmp/"
echo "  adb push $R/resources /data/local/tmp/resources"
echo "  adb shell 'LD_LIBRARY_PATH=/data/local/tmp /data/local/tmp/slicer_perf_test /data/local/tmp/<model>.3mf --resources /data/local/tmp/resources'"
