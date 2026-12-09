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
echo 'Jammy builder contracts: 15 cases passed'
