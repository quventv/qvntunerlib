#!/usr/bin/env bash
set -euo pipefail
# A failing command ends the build with its own status and names the line.
trap 'status=$?; echo "The build failed at line $LINENO with status $status." >&2; exit "$status"' ERR

revision=${1:?Expected full source revision}
. /etc/os-release
[[ "$VERSION_CODENAME" == jammy ]]
: "${QVN_CONTAINER_BASE_DIGEST:?Pinned builder base digest required}"
: "${QVN_CONTAINER_IMAGE_ID:?Built image ID required}"
[[ "$QVN_CONTAINER_BASE_DIGEST" =~ ^sha256:[0-9a-f]{64}$ ]]
[[ "$QVN_CONTAINER_IMAGE_ID" =~ ^sha256:[0-9a-f]{64}$ ]]
. /src/cmake/ci/jammy-build-contract.sh
. /src/cmake/ci/build-jobs.sh
jobs=$(qvn_build_jobs)
export VCPKG_MAX_CONCURRENCY="$jobs"
rid=$(qvn_rid_for_machine "$(uname -m)")
qvn_assert_clean_checkout /src "$revision"
work=$(qvn_prepare_revision_work /work "$revision")
export HOME="$work/home"
mkdir -p "$HOME" /work/payloads
git config --global --add safe.directory /src

baseline=$(python3 -c 'import json; print(json.load(open("/src/vcpkg.json"))["builtin-baseline"])')
[[ "$baseline" =~ ^[0-9a-f]{40}$ ]]
if [[ -n "${QVN_BUILD_CACHE:-}" ]]; then
    # Kept across revisions: vcpkg binary archives are keyed by every input of the port they hold.
    export VCPKG_ROOT="$QVN_BUILD_CACHE/vcpkg" VCPKG_DEFAULT_BINARY_CACHE="$QVN_BUILD_CACHE/vcpkg-archives"
    export VCPKG_DOWNLOADS="$QVN_BUILD_CACHE/vcpkg-downloads"
    mkdir -p "$VCPKG_DEFAULT_BINARY_CACHE" "$VCPKG_DOWNLOADS"
else
    export VCPKG_ROOT="$work/vcpkg"
fi
bootstrapped=
[[ -x "$VCPKG_ROOT/vcpkg" ]] && bootstrapped=$(git -c safe.directory="$VCPKG_ROOT" -C "$VCPKG_ROOT" rev-parse HEAD)
qvn_sync_pinned_checkout https://github.com/microsoft/vcpkg.git "$VCPKG_ROOT" "$baseline"
[[ "$bootstrapped" == "$baseline" ]] || "$VCPKG_ROOT/bootstrap-vcpkg.sh" -disableMetrics

cd /src
cmake --preset gcc -B "$work/build" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" \
    -DCMAKE_C_COMPILER=gcc-16 -DCMAKE_CXX_COMPILER=g++-16 -DQVN_SOURCE_COMMIT="$revision" \
    '-DVCPKG_INSTALL_OPTIONS=--clean-buildtrees-after-build;--clean-packages-after-build'
cmake --build "$work/build" --parallel "$jobs"
ctest --test-dir "$work/build" --output-on-failure --timeout 90 -j "$jobs"
qvn_assert_clean_checkout /src "$revision"
pwsh -NoProfile -File /src/cmake/ci/package-linux.ps1 -Rid "$rid" -Build "$work/build" \
    -Output "/work/payloads/$revision" -SourceCommit "$revision" \
    -ContainerDigest "$QVN_CONTAINER_BASE_DIGEST" -ContainerImageId "$QVN_CONTAINER_IMAGE_ID" -TsduckRevisionFile /opt/tsduck-revision
