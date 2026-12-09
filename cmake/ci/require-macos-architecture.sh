#!/usr/bin/env bash
# Fails when a Mach-O file below a folder is not built for exactly the given architecture.
#
# bash cmake/ci/require-macos-architecture.sh <arm64|x86_64> <folder>
set -euo pipefail

arch=${1:?Expected an architecture}
folder=${2:?Expected a folder}
[[ -d "$folder" ]] || { echo "No folder at $folder" >&2; exit 2; }
while IFS= read -r -d '' file; do
    [[ "$(file -b "$file")" == Mach-O* ]] || continue
    if [[ "$(lipo -archs "$file")" != "$arch" ]]; then
        echo "$file is not built for $arch" >&2
        exit 1
    fi
done < <(find "$folder" -type f -print0)
