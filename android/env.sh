#!/bin/bash
# Shared settings for the Android build scripts. Sourced, not run; every value can be overridden
# from the environment.
#
#   ANDROID_SDK_ROOT   Android SDK (default ~/Android/sdk)
#   ANDROID_NDK        NDK 29.x (default <sdk>/ndk/29.0.14206865)
#   ANDROID_API        platform to target (default 28: Android 9, the app's minimum)
#   JAVA_HOME          JDK 17, only needed once the Compose app is added (M1+)
#   JOBS               engine build parallelism (default: half the cores)
#   DEPS_JOBS          dependency build parallelism (default 1: OCCT/OpenVDB/CGAL peak high on RAM,
#                      which is why orcaslicer-android also builds deps with -j1)
R="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

export ANDROID_SDK_ROOT=${ANDROID_SDK_ROOT:-$HOME/Android/sdk}
export ANDROID_NDK=${ANDROID_NDK:-$ANDROID_SDK_ROOT/ndk/29.0.14206865}
export ANDROID_API=${ANDROID_API:-28}
export JAVA_HOME=${JAVA_HOME:-$HOME/Android/jdk17}

: "${JOBS:=$(( ($(nproc) + 1) / 2 ))}"
: "${DEPS_JOBS:=1}"
export JOBS DEPS_JOBS

# cmake >= 3.28 and ninja from a private venv (see README: pip install cmake==3.31.6 ninja)
export PATH="$R/hosttools/pyenv/bin:$JAVA_HOME/bin:$PATH"

export ANDROID_TOOLCHAIN="$ANDROID_NDK/build/cmake/android.toolchain.cmake"
export DEPS_ROOT="$R/deps-android"
export DL_CACHE="$R/dl-cache"

require_ndk() {
    if [ ! -f "$ANDROID_TOOLCHAIN" ]; then
        echo "Android NDK not found: $ANDROID_NDK" >&2
        echo "Install NDK 29.0.14206865 (sdkmanager 'ndk;29.0.14206865') or set ANDROID_NDK." >&2
        exit 1
    fi
    command -v cmake >/dev/null || { echo "cmake not on PATH (see hosttools/pyenv)" >&2; exit 1; }
    command -v ninja >/dev/null || { echo "ninja not on PATH (see hosttools/pyenv)" >&2; exit 1; }
}
