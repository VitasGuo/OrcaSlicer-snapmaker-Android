# Android (NDK) dependency bundle for the engine-only build of the Android app.
#
# Only what libslic3r (and the future liborcacore) links: the GUI stack (wxWidgets, GLFW, OpenCSG,
# Sentry, WebView2, mesa) is not built. The NDK toolchain is supplied by the caller
# (android/configure-engine.sh passes the NDK's android.toolchain.cmake).
#
# The Android specifics below (autotools compilers, oneTBB's libc++_shared copy, OpenSSL's
# Android targets) follow the ones orcaslicer-android proved on NDK 29 / API 28.

if (ANDROID_ABI STREQUAL "arm64-v8a")
    set(TOOLCHAIN_PREFIX aarch64-linux-android)
elseif (ANDROID_ABI STREQUAL "x86_64")
    set(TOOLCHAIN_PREFIX x86_64-linux-android)
else ()
    message(FATAL_ERROR "Unsupported ANDROID_ABI '${ANDROID_ABI}' (arm64-v8a, x86_64)")
endif ()

set(DEP_CMAKE_OPTS
    "-DCMAKE_POSITION_INDEPENDENT_CODE=ON"
    "-DANDROID_ABI=${ANDROID_ABI}"
    "-DANDROID_PLATFORM=${ANDROID_PLATFORM}"
    "-DANDROID_STL=${ANDROID_STL}"
    # the NDK toolchain restricts find_* to its sysroot; make our prefix part of it
    "-DCMAKE_FIND_ROOT_PATH=${DESTDIR}")

set(ZLIB_FOUND FALSE)

# Bare NDK clang targets the host; the per-API wrappers add --target.
get_filename_component(_ndk_bin "${CMAKE_C_COMPILER}" DIRECTORY)
string(REGEX REPLACE "^android-" "" _api "${ANDROID_PLATFORM}")
if (NOT _api MATCHES "^[0-9]+$")
    set(_api "28")
endif ()
set(ANDROID_AUTOTOOLS_CC  "${_ndk_bin}/${TOOLCHAIN_PREFIX}${_api}-clang")
set(ANDROID_AUTOTOOLS_CXX "${_ndk_bin}/${TOOLCHAIN_PREFIX}${_api}-clang++")
if (NOT EXISTS "${ANDROID_AUTOTOOLS_CC}")
    message(FATAL_ERROR "NDK compiler wrapper not found: ${ANDROID_AUTOTOOLS_CC}")
endif ()

# GUI-only packages: the engine-only app has no wxWidgets / GLFW / OpenCSG / Sentry.
set(WXWIDGETS_PKG "")
set(GLFW_PKG "")
set(OPENCSG_PKG "")
set(SENTRY_PKG "")
set(SLIC3R_SENTRY OFF CACHE BOOL "" FORCE)
