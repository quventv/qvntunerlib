#!/usr/bin/env bash
# Builds the pinned Ubuntu 22.04 builder for one platform and runs the build, tests and packaging in it.
#
# QVN_BUILD_CACHE may name a folder kept between runs for vcpkg, its binary archives and its downloads.
set -euo pipefail
platform=${1:?Docker platform, such as linux/amd64 or linux/arm64}
work=${2:?Writable work root}
revision=${3:?Full source revision}
src=$(cd "$(dirname "$0")/../.." && pwd)
. "$src/cmake/ci/jammy-build-contract.sh"
qvn_assert_clean_checkout "$src" "$revision"
tag="qvntuner-jammy:${platform//\//-}"
docker build --platform "$platform" -f "$src/cmake/ci/linux-jammy.Dockerfile" -t "$tag" "$src/cmake/ci"
image_id=$(docker image inspect --format '{{.Id}}' "$tag")
mkdir -p "$work"
cache=()
if [[ -n "${QVN_BUILD_CACHE:-}" ]]; then
    mkdir -p "$QVN_BUILD_CACHE"
    cache=(-v "$QVN_BUILD_CACHE:/cache" -e QVN_BUILD_CACHE=/cache)
fi
docker run --rm --platform "$platform" --user "$(id -u):$(id -g)" -e QVN_CONTAINER_IMAGE_ID="$image_id" \
    -v "$src:/src:ro" -v "$work:/work" ${cache[@]+"${cache[@]}"} "$tag" bash /src/cmake/ci/build-linux-jammy.sh "$revision"
