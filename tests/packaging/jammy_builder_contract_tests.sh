#!/usr/bin/env bash
# Proves the contracts of the scripts the Linux builder runs.
#
# bash tests/packaging/jammy_builder_contract_tests.sh <jammy-build-contract.sh>
#
# The script runs on Linux with bash and git, over a repository it makes and removes.
set -euo pipefail
. "${1:?Path to jammy-build-contract.sh}"
fixture=$(mktemp -d)
trap 'rm -rf -- "$fixture"' EXIT
repo="$fixture/source"
mkdir "$repo" "$fixture/work"
git init -q "$repo"
git -C "$repo" config user.name Fixture
git -C "$repo" config user.email fixture@example.invalid
printf 'source\n' > "$repo/source.txt"
git -C "$repo" add source.txt
git -C "$repo" commit -qm 'Fixture source'
revision=$(git -C "$repo" rev-parse HEAD)
qvn_assert_clean_checkout "$repo" "$revision"
work=$(qvn_prepare_revision_work "$fixture/work" "$revision")
[[ "$work" == "$fixture/work/$revision" && -d "$work" ]]
if qvn_prepare_revision_work "$fixture/work" "$revision" >/dev/null 2>&1; then exit 1; fi
printf 'dirty\n' >> "$repo/source.txt"
if qvn_assert_clean_checkout "$repo" "$revision" >/dev/null 2>&1; then exit 1; fi
if qvn_assert_clean_checkout "$fixture/work" "$revision" >/dev/null 2>&1; then exit 1; fi
other=bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb
[[ "$(qvn_prepare_revision_work "$fixture/work" "$other")" == "$fixture/work/$other" ]]
if qvn_prepare_revision_work "$fixture/work" '../escape' >/dev/null 2>&1; then exit 1; fi
[[ "$(qvn_rid_for_machine x86_64)" == linux-x64 ]]
[[ "$(qvn_rid_for_machine aarch64)" == linux-arm64 ]]
if qvn_rid_for_machine armv7l >/dev/null 2>&1; then exit 1; fi
if qvn_rid_for_machine '' >/dev/null 2>&1; then exit 1; fi
git -C "$repo" checkout -q -- source.txt
printf 'cache/\n' > "$repo/.gitignore"
git -C "$repo" add .gitignore
git -C "$repo" commit -qm 'Fixture ignore'
newer=$(git -C "$repo" rev-parse HEAD)
kept="$fixture/kept"
qvn_sync_pinned_checkout "$repo" "$kept" "$revision" 2>/dev/null
[[ "$(git -C "$kept" rev-parse HEAD)" == "$revision" && ! -e "$kept/.gitignore" ]]
mkdir "$kept/cache"
printf 'tool\n' > "$kept/cache/tool"
printf 'stray\n' > "$kept/stray.txt"
# A tree moved to a newer revision keeps the files that did not change, as they were, so that a build over it redoes only the rest.
sleep 1
untouched_time=$(stat -c %Y "$kept/source.txt")
qvn_sync_pinned_checkout "$repo" "$kept" "$newer" 2>/dev/null
[[ "$(git -C "$kept" rev-parse HEAD)" == "$newer" && -f "$kept/cache/tool" && ! -e "$kept/stray.txt" ]]
[[ "$(stat -c %Y "$kept/source.txt")" == "$untouched_time" ]]
if qvn_sync_pinned_checkout "$repo" "$kept" "$other" >/dev/null 2>&1; then exit 1; fi
if qvn_sync_pinned_checkout "$repo" "$kept" 'not-a-revision' >/dev/null 2>&1; then exit 1; fi
. "$(dirname "$1")/build-jobs.sh"
jobs=$(qvn_build_jobs)
[[ "$jobs" =~ ^[1-9][0-9]*$ && "$jobs" -le "$(nproc)" ]]
. "$(dirname "$1")/linux-presets.sh"
qvn_preset_plan gcc
[[ "$preset_dir" == build && "$preset_build_type" == Release && "$preset_package" == 1 && "$preset_coverage" == 0 ]]
qvn_preset_plan gcc-asan
[[ "$preset_dir" == build-gcc-asan && -z "$preset_build_type" && "$preset_package" == 0 && "$preset_coverage" == 0 ]]
qvn_preset_plan gcc-tsan
[[ "$preset_dir" == build-gcc-tsan && "$preset_timeout" -gt 90 && "$preset_divisor" -gt 1 && "$preset_package" == 0 ]]
qvn_preset_plan gcc-coverage
[[ "$preset_dir" == build-gcc-coverage && "$preset_coverage" == 1 && "$preset_package" == 0 && "$preset_stage" == coverage ]]
qvn_preset_plan gcc-docs
[[ "$preset_cmake" == gcc && "$preset_stage" == docs && "$preset_package" == 0 && "${preset_cmake_options[*]}" == -DQVN_REQUIRE_DOCS=ON ]]
[[ "${preset_targets[*]}" == docs && "${preset_ctest_filter[*]}" == '-L ^package$ --no-tests=error' ]]
qvn_preset_plan gcc-check
[[ "$preset_cmake" == gcc && "$preset_stage" == release && "$preset_dir" == build-gcc-check && "$preset_build_type" == Release && "$preset_package" == 0 ]]
( qvn_preset_environment gcc-check )
qvn_preset_plan gcc
[[ "$preset_cmake" == gcc && "$preset_stage" == release && "${preset_cmake_options[*]}" == -DQVN_TEST_SHARDS=4 && "${#preset_targets[@]}" == 0 && "${#preset_ctest_filter[@]}" == 0 ]]
if qvn_preset_plan msan >/dev/null 2>&1; then exit 1; fi
if qvn_preset_plan '' >/dev/null 2>&1; then exit 1; fi
[[ "$(qvn_preset_test_jobs 8 4)" == 2 && "$(qvn_preset_test_jobs 1 4)" == 1 && "$(qvn_preset_test_jobs 6 1)" == 6 ]]
( qvn_preset_environment gcc-tsan; [[ "$TSAN_OPTIONS" == *halt_on_error=1* && "$TSAN_OPTIONS" == *suppressions=/src/tests/tsan.supp* ]] )
# The file the container reads is in the tree, and each line of it names a function: a race or a lock order.
suppressions="$(dirname "$1")/../../tests/tsan.supp"
[[ -f "$suppressions" && "$(grep -c -v -E '^(#|$)' "$suppressions")" == "$(grep -c -E '^(race|deadlock):[A-Za-z_:]+$' "$suppressions")" ]]
( qvn_preset_environment gcc-asan; [[ "$ASAN_OPTIONS" == *halt_on_error=1* && "$UBSAN_OPTIONS" == *halt_on_error=1* ]] )
if qvn_preset_environment msan >/dev/null 2>&1; then exit 1; fi
[[ "$(qvn_prepare_preset_work "$fixture/work" "$revision")" == "$fixture/work/$revision" ]]
[[ "$(qvn_prepare_preset_work "$fixture/work" "$revision")" == "$fixture/work/$revision" ]]
if qvn_prepare_preset_work "$fixture/work" '../escape' >/dev/null 2>&1; then exit 1; fi
[[ "${#qvn_coverage_layers[@]}" == 8 ]]
for layer in "${qvn_coverage_layers[@]}"; do [[ -d "$(dirname "$1")/../../src/$layer" ]]; done
pins="$(dirname "$1")/gcovr-requirements.txt"
[[ "$(grep -c -E '^[a-z][a-z0-9_-]*==[0-9][0-9.]* \\$' "$pins")" == 8 ]]
[[ "$(grep -c -E '^    --hash=sha256:[0-9a-f]{64}( \\)?$' "$pins")" -ge 8 ]]
dockerfile="$(dirname "$1")/linux-jammy.Dockerfile"
release_line=$(grep -n -E '^FROM .* AS release$' "$dockerfile" | cut -d: -f1)
coverage_line=$(grep -n -E '^FROM release AS coverage$' "$dockerfile" | cut -d: -f1)
[[ -n "$release_line" && -n "$coverage_line" && "$release_line" -lt "$coverage_line" ]]
[[ "$(grep -c 'gcovr' "$dockerfile")" -ge 1 && -z "$(sed -n "1,$((coverage_line - 1))p" "$dockerfile" | grep -i 'gcovr' | grep -v '^#')" ]]
for stage in release coverage docs; do grep -q -E "^FROM .* AS $stage\$" "$dockerfile"; done
for preset in gcc gcc-asan gcc-tsan gcc-coverage gcc-docs; do
    qvn_preset_plan "$preset"
    grep -q -E "^FROM .* AS $preset_stage\$" "$dockerfile"
done
[[ "$(grep -c -E '^ARG DOXYGEN_SHA256=[0-9a-f]{64}$' "$dockerfile")" == 1 ]]
docs_line=$(grep -n -E '^FROM release AS docs$' "$dockerfile" | cut -d: -f1)
[[ -z "$(sed -n "1,$((docs_line - 1))p" "$dockerfile" | grep -i 'doxygen' | grep -v '^#')" ]]
# Builds of one preset keep a place between revisions, which a second run does not take while the first goes on.
incremental=$(qvn_prepare_incremental_work "$fixture/work" gcc-asan)
[[ "$incremental" == "$fixture/work/incremental/gcc-asan" && -d "$incremental" ]]
[[ "$(qvn_prepare_incremental_work "$fixture/work" gcc-asan)" == "$incremental" ]]
for bad in '../escape' 'Gcc' '' 'gcc/asan' '-gcc'; do
    if qvn_prepare_incremental_work "$fixture/work" "$bad" >/dev/null 2>&1; then exit 1; fi
done
if qvn_prepare_incremental_work "$fixture/absent" gcc-asan >/dev/null 2>&1; then exit 1; fi
qvn_lock_folder "$incremental"
if qvn_lock_folder "$incremental" >/dev/null 2>&1; then exit 1; fi
qvn_unlock_folder "$incremental"
qvn_lock_folder "$incremental"
qvn_unlock_folder "$incremental"
# A lock whose owner has gone is taken over.
mkdir "$incremental/.lock"
sleep 0 & gone=$!
wait "$gone"
printf '%s\n' "$gone" > "$incremental/.lock/owner"
qvn_lock_folder "$incremental"
[[ "$(cat "$incremental/.lock/owner")" == "$$" ]]
qvn_unlock_folder "$incremental"
if qvn_lock_folder "$fixture/absent" >/dev/null 2>&1; then exit 1; fi
# Runs that go together share the build jobs.
[[ "$(QVN_PARALLEL_RUNS=100000 qvn_build_jobs)" == 1 ]]
[[ "$(QVN_PARALLEL_RUNS=1 qvn_build_jobs)" =~ ^[1-9][0-9]*$ ]]
for bad in 0 abc -1 ''; do
    if QVN_PARALLEL_RUNS=$bad qvn_build_jobs >/dev/null 2>&1; then exit 1; fi
done
# The layer that builds the compiler reads nothing that changes with the runs: one file is copied before it, and it is not the
# script of the runs.
. "$(dirname "$1")/image-jobs.sh"
[[ "$(qvn_machine_jobs)" =~ ^[1-9][0-9]*$ ]]
compiler_end=$(grep -n -E '^FROM scratch AS tsduck-source$' "$dockerfile" | cut -d: -f1)
[[ -n "$compiler_end" && "$(sed -n "1,${compiler_end}p" "$dockerfile" | grep -c -E '^COPY ')" == 1 ]]
[[ "$(sed -n "1,${compiler_end}p" "$dockerfile" | grep -E '^COPY ')" == 'COPY image-jobs.sh /opt/qvn-ci/image-jobs.sh' ]]
if grep -q 'build-jobs\.sh' "$dockerfile"; then exit 1; fi
# A build states a pre-release suffix only as -rcNN, or none.
. "$(dirname "$1")/version-suffix.sh"
[[ -z "$(QVN_VERSION_SUFFIX= qvn_version_suffix)" ]]
for good in -rc01 -rc99; do
    [[ "$(QVN_VERSION_SUFFIX=$good qvn_version_suffix)" == "$good" ]]
done
for bad in -rc1 -rc001 rc01 -beta -RC01 '-rc01 ' +rc01; do
    if QVN_VERSION_SUFFIX=$bad qvn_version_suffix >/dev/null 2>&1; then exit 1; fi
done
# A kept tree loses its cached suffix when none is given.
[[ "$(QVN_VERSION_SUFFIX= qvn_version_suffix_argument)" == -UQVN_VERSION_SUFFIX ]]
[[ "$(QVN_VERSION_SUFFIX=-rc04 qvn_version_suffix_argument)" == -DQVN_VERSION_SUFFIX=-rc04 ]]
if QVN_VERSION_SUFFIX=-beta qvn_version_suffix_argument >/dev/null 2>&1; then exit 1; fi
grep -q -F '"$version_argument"' "$(dirname "$1")/build-linux-jammy.sh"
if grep -q -E ':\+-DQVN_VERSION_SUFFIX' "$(dirname "$1")/build-linux-jammy.sh"; then exit 1; fi
# The sanitizer options are set before the build, which lists the tests by running them.
build_script="$(dirname "$1")/build-linux-jammy.sh"
environment_line=$(grep -n -F 'qvn_preset_environment "$preset"' "$build_script" | head -1 | cut -d: -f1)
build_line=$(grep -n -F 'cmake --build "$build" --parallel' "$build_script" | head -1 | cut -d: -f1)
[[ -n "$environment_line" && -n "$build_line" && "$environment_line" -lt "$build_line" ]]
echo 'Jammy builder contracts passed'
