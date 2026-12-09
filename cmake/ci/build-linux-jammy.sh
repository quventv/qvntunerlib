#!/usr/bin/env bash
set -euo pipefail

revision=${1:?Expected full source revision}
. /etc/os-release
[[ "$VERSION_CODENAME" == jammy ]]
: "${QVN_CONTAINER_BASE_DIGEST:?Pinned builder base digest required}"
: "${QVN_CONTAINER_IMAGE_ID:?Built image ID required}"
[[ "$QVN_CONTAINER_BASE_DIGEST" =~ ^sha256:[0-9a-f]{64}$ ]]
[[ "$QVN_CONTAINER_IMAGE_ID" =~ ^sha256:[0-9a-f]{64}$ ]]
. /src/cmake/ci/jammy-build-contract.sh
rid=$(qvn_rid_for_machine "$(uname -m)")
qvn_assert_clean_checkout /src "$revision"
work=$(qvn_prepare_revision_work /work "$revision")
export HOME="$work/home"
mkdir -p "$HOME" /work/payloads
git config --global --add safe.directory /src

baseline=$(python3 -c 'import json; print(json.load(open("/src/vcpkg.json"))["builtin-baseline"])')
[[ "$baseline" =~ ^[0-9a-f]{40}$ ]]
export VCPKG_ROOT="$work/vcpkg"
git clone --filter=blob:none --no-checkout https://github.com/microsoft/vcpkg.git "$VCPKG_ROOT"
git -C "$VCPKG_ROOT" checkout --detach "$baseline"
qvn_assert_clean_checkout "$VCPKG_ROOT" "$baseline"
"$VCPKG_ROOT/bootstrap-vcpkg.sh" -disableMetrics

cd /src
cmake --preset gcc -B "$work/build" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" \
    -DCMAKE_C_COMPILER=gcc-16 -DCMAKE_CXX_COMPILER=g++-16 -DQVN_SOURCE_COMMIT="$revision"
cmake --build "$work/build" --parallel 2
ctest --test-dir "$work/build" --output-on-failure --timeout 90 -j 2
qvn_assert_clean_checkout /src "$revision"
pwsh -NoProfile -File /src/cmake/ci/package-linux.ps1 -Rid "$rid" -Build "$work/build" \
    -Output "/work/payloads/$revision" -SourceCommit "$revision" \
    -ContainerDigest "$QVN_CONTAINER_BASE_DIGEST" -ContainerImageId "$QVN_CONTAINER_IMAGE_ID" -TsduckRevisionFile /opt/tsduck-revision
