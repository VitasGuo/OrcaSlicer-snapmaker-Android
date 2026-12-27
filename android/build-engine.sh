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

PREFIX="$DEPS_ROOT/$ABI/usr/local"
if [ ! -d "$PREFIX/include" ]; then
    echo "Dependencies for $ABI are missing: run android/build-deps.sh $ABI first" >&2
    exit 1
fi

B="$R/build/engine-$ABI"
if [ -z "$SKIP_CONFIGURE" ]; then
    # OpenCV installs into the Android SDK layout (sdk/native/jni[/abi-<abi>]), not lib/cmake/opencv4,
    # so CMAKE_PREFIX_PATH alone cannot find it (CI run 52026958528).
    OPENCV_DIR="$PREFIX/sdk/native/jni"
    [ -d "$OPENCV_DIR/abi-$ABI" ] && OPENCV_DIR="$OPENCV_DIR/abi-$ABI"

    # OpenCV 4.6 builds its own libjpeg-turbo even with -DBUILD_JPEG=OFF (the Android path forces it),
    # and the SDK layout links that archive into opencv_imgcodecs. Linking the engine then pulls both
    # jpeg implementations and ld.lld stops at "duplicate symbol: jpeg_stdio_dest" (run 52032281037).
    # Orca's own libjpeg.a provides the same API, so drop OpenCV's copy from its CMake package files.
    python3 - "$PREFIX" <<'PY'
import pathlib, re, sys
prefix = pathlib.Path(sys.argv[1])
replacement = str(prefix / "lib" / "libjpeg.a")
rewritten = 0
for cfg in prefix.glob("sdk/native/jni/**/OpenCVModules*.cmake"):
    text = cfg.read_text()
    new = re.sub(r"[^;\s\"]*liblibjpeg-turbo\.a", replacement, text)
    if new != text:
        cfg.write_text(new)
        rewritten += 1
print(f"opencv: pointed bundled libjpeg-turbo at {replacement} in {rewritten} package file(s)")
PY

    # SLIC3R_STATIC=ON keeps BOOST_LOG_DYN_LINK undefined: the dependency prefix is static archives, and
    # the DLL namespace (v2_mt_posix) does not exist in libboost_log.a, only v2s_mt_posix (run 52034695639).
    cmake -S "$R" -B "$B" -G Ninja \
        -DCMAKE_TOOLCHAIN_FILE="$ANDROID_TOOLCHAIN" \
        -DANDROID_ABI="$ABI" -DANDROID_PLATFORM="android-$ANDROID_API" -DANDROID_STL=c++_shared \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_PREFIX_PATH="$PREFIX" \
        -DCMAKE_FIND_ROOT_PATH="$PREFIX" \
        -DOpenCV_DIR="$OPENCV_DIR" \
        -DSLIC3R_GUI=OFF \
        -DSLIC3R_SENTRY=OFF \
        -DSLIC3R_PCH=OFF \
        -DSLIC3R_BUILD_PERF_TEST=ON \
        -DSLIC3R_STATIC_EXCLUDE_CURL=ON \
        -DBUILD_TESTS=OFF \
        -DSLIC3R_STATIC=ON \
        -DCMAKE_INSTALL_PREFIX="$PREFIX"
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
