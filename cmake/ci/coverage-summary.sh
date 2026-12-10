#!/usr/bin/env bash
# Prints the coverage of each layer of the library after a run of the gcc-coverage preset, and writes it to a file.
#
# $1: the build folder, with the .gcda files its tests wrote. $2: the source root. $3: the file to write.
# The other arguments are the layers, each a folder of src.
set -euo pipefail
build=${1:?Build folder}
source_root=${2:?Source root}
output=${3:?Output file}
shift 3
(( $# > 0 )) || { echo "No layer was named" >&2; exit 64; }
trace="$build/coverage.json"
python3 -m gcovr --root "$source_root" --object-directory "$build" --gcov-executable gcov-16 --exclude-throw-branches \
    --filter "$source_root/src/" --json "$trace"
{
    printf 'Coverage of the tests by layer, from the sources under src.\n'
    for layer in "$@"; do
        printf '\n%s\n' "$layer"
        python3 -m gcovr --root "$source_root" --add-tracefile "$trace" --filter "$source_root/src/$layer/" --print-summary --output /dev/null
    done
} | tee "$output"
