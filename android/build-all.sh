#!/bin/bash
# One entry point for the Android engine build (M0). Runs the same steps as the CI workflow
# (.github/workflows/android-engine.yml), so a local machine and a runner behave identically.
#
# usage: android/build-all.sh [arm64-v8a|x86_64]
#        SKIP_DEPS=1 android/build-all.sh        (deps already in deps-android/<abi>)
set -e
ABI=${1:-arm64-v8a}
HERE="$(cd "$(dirname "$0")" && pwd)"
source "$HERE/env.sh"
require_ndk

if [ -z "$SKIP_DEPS" ] && [ ! -d "$DEPS_ROOT/$ABI/usr/local/include" ]; then
    echo "== deps ($ABI), DEPS_JOBS=$DEPS_JOBS"
    "$HERE/build-deps.sh" "$ABI"
fi

echo "== engine ($ABI), JOBS=$JOBS"
"$HERE/build-engine.sh" "$ABI"
