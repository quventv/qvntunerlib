#!/usr/bin/env bash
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
qvn_sync_pinned_checkout "$repo" "$kept" "$newer" 2>/dev/null
[[ "$(git -C "$kept" rev-parse HEAD)" == "$newer" && -f "$kept/cache/tool" && ! -e "$kept/stray.txt" ]]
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
[[ "${preset_targets[*]}" == docs && "${preset_ctest_filter[*]}" == '-L package --no-tests=error' ]]
qvn_preset_plan gcc
[[ "$preset_cmake" == gcc && "$preset_stage" == release && "${#preset_cmake_options[@]}" == 0 && "${#preset_targets[@]}" == 0 && "${#preset_ctest_filter[@]}" == 0 ]]
if qvn_preset_plan msan >/dev/null 2>&1; then exit 1; fi
if qvn_preset_plan '' >/dev/null 2>&1; then exit 1; fi
[[ "$(qvn_preset_test_jobs 8 4)" == 2 && "$(qvn_preset_test_jobs 1 4)" == 1 && "$(qvn_preset_test_jobs 6 1)" == 6 ]]
( qvn_preset_environment gcc-tsan; [[ "$TSAN_OPTIONS" == *halt_on_error=1* ]] )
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
echo 'Jammy builder contracts: 34 cases passed'
