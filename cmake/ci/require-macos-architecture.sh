#!/usr/bin/env bash
# Fails when a Mach-O file below a folder is not built for exactly the given architecture, or when the folder holds none.
#
# bash cmake/ci/require-macos-architecture.sh <arm64|x86_64> <folder>
#
# Exit status: 0 right, 1 another architecture, 2 no folder,
# 3 no Mach-O file, 4 a folder walked in part.
set -euo pipefail

arch=${1:?Expected an architecture}
folder=${2:?Expected a folder}
[[ -d "$folder" ]] || { echo "No folder at $folder" >&2; exit 2; }
# Both statuses are read: a partial walk is its own failure.
set +e
find "$folder" -type f -print0 | {
    examined=0
    while IFS= read -r -d '' file; do
        [[ "$(file -b "$file")" == Mach-O* ]] || continue
        examined=$((examined + 1))
        if [[ "$(lipo -archs "$file")" != "$arch" ]]; then
            echo "$file is not built for $arch" >&2
            exit 1
        fi
    done
    (( examined > 0 )) || exit 3
}
statuses=("${PIPESTATUS[@]}")
set -e
(( statuses[1] != 1 )) || exit 1
(( statuses[0] == 0 )) || { echo "could not walk $folder" >&2; exit 4; }
(( statuses[1] != 3 )) || { echo "No Mach-O file below $folder" >&2; exit 3; }
(( statuses[1] == 0 )) || exit "${statuses[1]}"
