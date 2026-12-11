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
. /src/cmake/ci/linux-presets.sh
. /src/cmake/ci/version-suffix.sh
version_suffix=$(qvn_version_suffix)
preset=${QVN_PRESET:-gcc}
qvn_preset_plan "$preset"
jobs=$(qvn_build_jobs)
test_jobs=$(qvn_preset_test_jobs "$jobs" "$preset_divisor")
export VCPKG_MAX_CONCURRENCY="$jobs"
rid=$(qvn_rid_for_machine "$(uname -m)")
qvn_assert_clean_checkout /src "$revision"
incremental=${QVN_INCREMENTAL:-0}
[[ "$incremental" =~ ^[01]$ ]]
if [[ "$incremental" == 1 ]]; then
    # The tree and the build of the preset stay between revisions; a package is never built over them.
    [[ "$preset_package" == 0 ]]
    work=$(qvn_prepare_incremental_work /work "$preset")
elif [[ "$preset_package" == 1 ]]; then
    work=$(qvn_prepare_revision_work /work "$revision")
    mkdir -p /work/payloads
else
    work=$(qvn_prepare_preset_work /work "$revision")
fi
export HOME="$work/home"
mkdir -p "$HOME"
git config --global --get-all safe.directory | grep -qx /src || git config --global --add safe.directory /src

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
build="$work/$preset_dir"
build_type=()
[[ -z "$preset_build_type" ]] || build_type=(-DCMAKE_BUILD_TYPE="$preset_build_type")
cmake --preset "$preset_cmake" -B "$build" ${build_type[@]+"${build_type[@]}"} ${preset_cmake_options[@]+"${preset_cmake_options[@]}"} \
    -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" \
    -DCMAKE_C_COMPILER=gcc-16 -DCMAKE_CXX_COMPILER=g++-16 -DQVN_SOURCE_COMMIT="$revision" ${version_suffix:+-DQVN_VERSION_SUFFIX="$version_suffix"} \
    '-DVCPKG_INSTALL_OPTIONS=--clean-buildtrees-after-build;--clean-packages-after-build'
# The sanitizer options apply to the build too: a test is listed by running it.
qvn_preset_environment "$preset"
cmake --build "$build" --parallel "$jobs"
for target in ${preset_targets[@]+"${preset_targets[@]}"}; do
    cmake --build "$build" --target "$target"
done
ctest --test-dir "$build" --output-on-failure --timeout "$preset_timeout" -j "$test_jobs" ${preset_ctest_filter[@]+"${preset_ctest_filter[@]}"}
qvn_assert_clean_checkout /src "$revision"
if [[ "$preset_coverage" == 1 ]]; then
    bash /src/cmake/ci/coverage-summary.sh "$build" /src "/work/coverage-$revision.txt" "${qvn_coverage_layers[@]}"
fi
if [[ "$preset_package" == 1 ]]; then
    pwsh -NoProfile -File /src/cmake/ci/package-linux.ps1 -Rid "$rid" -Build "$build" \
        -Output "/work/payloads/$revision" -SourceCommit "$revision" \
        -ContainerDigest "$QVN_CONTAINER_BASE_DIGEST" -ContainerImageId "$QVN_CONTAINER_IMAGE_ID" -TsduckRevisionFile /opt/tsduck-revision
fi
