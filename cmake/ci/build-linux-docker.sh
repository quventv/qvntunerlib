#!/usr/bin/env bash
# Builds the pinned Ubuntu 22.04 builder for one platform and runs the build, tests and packaging in it.
#
# QVN_BUILD_CACHE may name a folder kept between runs for vcpkg, its binary archives and its downloads.
# QVN_TSDUCK_SOURCE may name a local clone of the TSDuck fork, which the builder reads instead of cloning it from
# GitHub; it must be clean and at the revision cmake/ci/tsduck-revision pins.
# QVN_PRESET names what to build: gcc, the default, builds in Release, tests and packages; gcc-asan and gcc-tsan build
# the sanitizers under <revision>/build-<preset> and run the tests, with no package; gcc-coverage runs the tests and
# writes the coverage of each layer to <work>/coverage-<revision>.txt; gcc-docs builds the documentation of the public headers
# with Doxygen required and runs the tests labelled package, with no package of its own.
set -euo pipefail
platform=${1:?Docker platform, such as linux/amd64 or linux/arm64}
work=${2:?Writable work root}
revision=${3:?Full source revision}
src=$(cd "$(dirname "$0")/../.." && pwd)
. "$src/cmake/ci/jammy-build-contract.sh"
. "$src/cmake/ci/linux-presets.sh"
preset=${QVN_PRESET:-gcc}
qvn_preset_plan "$preset"
qvn_assert_clean_checkout "$src" "$revision"
# A preset runs in the stage its plan names. The release stage is the image of the release and keeps its tag; gcovr and Doxygen
# are in stages of their own, so that no other preset builds or runs them.
target=$preset_stage
tag="qvntuner-jammy:${platform//\//-}"
[[ "$target" == release ]] || tag="qvntuner-jammy-$target:${platform//\//-}"
tsduck_source=()
if [[ -n "${QVN_TSDUCK_SOURCE:-}" ]]; then
    pinned=$(tr -d '[:space:]' < "$src/cmake/ci/tsduck-revision")
    [[ "$(git -C "$QVN_TSDUCK_SOURCE" rev-parse HEAD)" == "$pinned" ]] || { echo "QVN_TSDUCK_SOURCE is not at the pinned TSDuck revision" >&2; exit 2; }
    [[ -z "$(git -C "$QVN_TSDUCK_SOURCE" status --porcelain)" ]] || { echo "QVN_TSDUCK_SOURCE has changes that are not committed" >&2; exit 2; }
    tsduck_source=(--build-context "tsduck-source=$QVN_TSDUCK_SOURCE")
fi
docker build --platform "$platform" --target "$target" -f "$src/cmake/ci/linux-jammy.Dockerfile" ${tsduck_source[@]+"${tsduck_source[@]}"} -t "$tag" "$src/cmake/ci"
image_id=$(docker image inspect --format '{{.Id}}' "$tag")
mkdir -p "$work"
cache=()
if [[ -n "${QVN_BUILD_CACHE:-}" ]]; then
    mkdir -p "$QVN_BUILD_CACHE"
    cache=(-v "$QVN_BUILD_CACHE:/cache" -e QVN_BUILD_CACHE=/cache)
fi
# LeakSanitizer stops the program it follows, which a container allows only with this capability.
capabilities=()
[[ "$preset" != gcc-asan ]] || capabilities=(--cap-add SYS_PTRACE)
status=0
docker run --rm --platform "$platform" --user "$(id -u):$(id -g)" -e QVN_CONTAINER_IMAGE_ID="$image_id" -e QVN_PRESET="$preset" \
    ${capabilities[@]+"${capabilities[@]}"} -v "$src:/src:ro" -v "$work:/work" ${cache[@]+"${cache[@]}"} "$tag" \
    bash /src/cmake/ci/build-linux-jammy.sh "$revision" || status=$?
# A build that failed says so and leaves with its own status, whatever reads the output.
if [[ "$status" -ne 0 ]]; then
    echo "The build in the container failed with status $status." >&2
    exit "$status"
fi
echo "The build in the container succeeded."
