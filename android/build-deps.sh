#!/bin/bash
# Cross-compile the engine dependencies for Android (Boost, TBB, CGAL, OCCT, OpenVDB, OpenCV, …)
# into deps-android/<abi>/usr/local. GUI-only packages (wxWidgets, GLFW, OpenCSG, Sentry) are
# skipped by deps/deps-android.cmake.
#
# usage: android/build-deps.sh [arm64-v8a|x86_64]
#        DEPS_JOBS=2 android/build-deps.sh          (more parallelism, more RAM)
set -e
ABI=${1:-arm64-v8a}
source "$(cd "$(dirname "$0")" && pwd)/env.sh"
require_ndk

B="$R/build/deps-$ABI"
cmake -S "$R/deps" -B "$B" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$ANDROID_TOOLCHAIN" \
    -DANDROID_ABI="$ABI" -DANDROID_PLATFORM="android-$ANDROID_API" -DANDROID_STL=c++_shared \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$DEPS_ROOT/$ABI/usr/local" \
    -DDESTDIR="$DEPS_ROOT/$ABI" \
    -DDEP_DOWNLOAD_DIR="$DL_CACHE"

# -k 0: keep going so one broken dep does not hide the others' state (as in the reference build)
cmake --build "$B" -j "$DEPS_JOBS" -- -k 0
echo "deps for $ABI installed into $DEPS_ROOT/$ABI/usr/local"
