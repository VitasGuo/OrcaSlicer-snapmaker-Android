#!/bin/bash
# Shared CMake configuration of the Android engine builds. Sourced by build-engine.sh (the headless
# slicer CLI, M0) and build-app.sh (liborcacore.so, M1); both link the same static libslic3r, so the
# flags must not drift apart.
#
#   configure_engine <abi> <build-dir> [extra cmake args...]
configure_engine()
{
    local abi=$1 build_dir=$2
    shift 2
    local prefix="$DEPS_ROOT/$abi/usr/local"

    # OpenCV installs into the Android SDK layout (sdk/native/jni[/abi-<abi>]), not lib/cmake/opencv4,
    # so CMAKE_PREFIX_PATH alone cannot find it (CI run 52026958528).
    local opencv_dir="$prefix/sdk/native/jni"
    [ -d "$opencv_dir/abi-$abi" ] && opencv_dir="$opencv_dir/abi-$abi"

    # OpenCV 4.6 builds its own libjpeg-turbo even with -DBUILD_JPEG=OFF (the Android path forces it),
    # and the SDK layout links that archive into opencv_imgcodecs. Linking the engine then pulls both
    # jpeg implementations and ld.lld stops at "duplicate symbol: jpeg_stdio_dest" (run 52032281037).
    # Orca's own libjpeg.a provides the same API, so drop OpenCV's copy from its CMake package files.
    python3 - "$prefix" <<'PY'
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
    cmake -S "$R" -B "$build_dir" -G Ninja \
        -DCMAKE_TOOLCHAIN_FILE="$ANDROID_TOOLCHAIN" \
        -DANDROID_ABI="$abi" -DANDROID_PLATFORM="android-$ANDROID_API" -DANDROID_STL=c++_shared \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_PREFIX_PATH="$prefix" \
        -DCMAKE_FIND_ROOT_PATH="$prefix" \
        -DOpenCV_DIR="$opencv_dir" \
        -DSLIC3R_GUI=OFF \
        -DSLIC3R_SENTRY=OFF \
        -DSLIC3R_PCH=OFF \
        -DSLIC3R_BUILD_PERF_TEST=OFF \
        -DSLIC3R_STATIC_EXCLUDE_CURL=ON \
        -DBUILD_TESTS=OFF \
        -DSLIC3R_STATIC=ON \
        -DCMAKE_INSTALL_PREFIX="$prefix" \
        "$@"
}
