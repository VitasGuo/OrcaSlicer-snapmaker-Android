#!/bin/bash
# Re-vendor the two upstream submodules (src/projectcore/3mf_engine, submodules/Profiles) as regular
# files, so that configure/build never needs network or git submodule support.
#
# The pinned revisions live in android/submodules.lock; update that file and this script's commits
# when moving the baseline. README.md of this fork explains why the submodules are vendored.
#
# usage: android/vendor-submodules.sh [<baseline-commit>]
set -e
R="$(cd "$(dirname "$0")/.." && pwd)"
cd "$R"

LOCK=android/submodules.lock
profiles_commit=$(sed -n 's/^PROFILES_COMMIT=//p' "$LOCK")
kernel_commit=$(sed -n 's/^3MF_ENGINE_COMMIT=//p' "$LOCK")

if git ls-files -s | awk '$1=="160000"' | grep -q .; then
    echo "gitlinks still present; re-creating them from upstream before vendoring" >&2
    git submodule update --init --recursive
fi

vendor() { # <path> <commit>
    local path=$1 commit=$2
    if [ ! -d "$path" ]; then
        echo "missing $path (run: git submodule update --init --recursive)" >&2
        exit 1
    fi
    rm -f "$path/.git"
    git rm -q --cached "$path"
    git add "$path"
    echo "vendored $path @ $commit"
}

vendor src/projectcore/3mf_engine "$kernel_commit"
vendor submodules/Profiles "$profiles_commit"

# The sync scripts switch to their offline path when .gitmodules is gone.
if [ -f .gitmodules ]; then
    git rm -q .gitmodules
fi

echo "done. verify with:"
echo "  cmake -P cmake/Sync3mfEngine.cmake"
echo "  cmake -DSUB=$R/submodules/Profiles -DDST=/tmp/profiles-check -DVERSION_STAMP=/tmp/profiles-check/.stamp -P cmake/SyncSnapmakerProfiles.cmake"
