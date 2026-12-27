#!/bin/bash
# M1 APK build: liborcacore.so (the JNI surface over the M0 engine baseline) + the Snapmaker profile
# payload, staged for Gradle, then the Compose app itself.
#
# usage: android/build-app.sh [arm64-v8a]        (deps + SDK/NDK must exist; see android/env.sh)
#        GRADLE=./gradlew android/build-app.sh   (use a wrapper instead of a gradle on PATH)
set -e
ABI=${1:-arm64-v8a}
source "$(cd "$(dirname "$0")" && pwd)/env.sh"
require_ndk
source "$R/android/configure-engine.sh"
GRADLE=${GRADLE:-gradle}

PREFIX="$DEPS_ROOT/$ABI/usr/local"
if [ ! -d "$PREFIX/include" ]; then
    echo "Dependencies for $ABI are missing: run android/build-deps.sh $ABI first" >&2
    exit 1
fi
if [ -z "$ANDROID_SDK_ROOT" ] || [ ! -d "$ANDROID_SDK_ROOT" ]; then
    echo "Android SDK not found (ANDROID_SDK_ROOT=$ANDROID_SDK_ROOT): Gradle needs it to package the APK" >&2
    exit 1
fi

B="$R/build/engine-$ABI"
# The engine build dir is shared with build-engine.sh on purpose: libslic3r is the expensive half, and
# reconfiguring this dir only adds the JNI target. The perf-test target stays configured so that a
# build-engine.sh run after this one is incremental too.
configure_engine "$ABI" "$B" -DSLIC3R_BUILD_PERF_TEST=ON -DSLIC3R_BUILD_MOBILE_JNI=ON
cmake --build "$B" -j "$JOBS" --target orcacore

# Gradle picks the native library and the assets from here (android/app/app/build.gradle.kts), the
# same "staging" split the reference port uses instead of an externalNativeBuild step.
STAGE="$R/android/app/staging"
rm -rf "$STAGE"
mkdir -p "$STAGE/jni/$ABI" "$STAGE/assets"

STRIP="$ANDROID_NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip"
SO="$B/android/mobile/liborcacore.so"
[ -x "$STRIP" ] && "$STRIP" "$SO"
cp "$SO" "$STAGE/jni/$ABI/"

# Everything is built with ANDROID_STL=c++_shared (deps + engine), and libc++_shared.so is not part of
# the platform, so the APK has to carry it next to liborcacore.so.
case "$ABI" in
    arm64-v8a) TRIPLE=aarch64-linux-android ;;
    x86_64)    TRIPLE=x86_64-linux-android ;;
    *) echo "unsupported ABI: $ABI" >&2; exit 1 ;;
esac
CXX_SHARED="$ANDROID_NDK/toolchains/llvm/prebuilt/linux-x86_64/sysroot/usr/lib/$TRIPLE/libc++_shared.so"
cp "$CXX_SHARED" "$STAGE/jni/$ABI/"

# The vendored profile tree (submodules/Profiles) is the source: resources/profiles only receives a
# copy at CMake configure time, and the payload ships just the Snapmaker catalog.
python3 "$R/android/mobile/make_resources_zip.py" "$R/submodules/Profiles" "$STAGE/assets/resources.zip"

echo "staged:"
du -h "$STAGE/jni/$ABI/"* "$STAGE/assets/resources.zip"

"$GRADLE" -p "$R/android/app" :app:assembleDebug --no-daemon

APK="$R/android/app/app/build/outputs/apk/debug/app-debug.apk"
[ -f "$APK" ] || { echo "APK missing: $APK" >&2; exit 1; }
echo
echo "apk built: $APK ($(du -h "$APK" | cut -f1))"
