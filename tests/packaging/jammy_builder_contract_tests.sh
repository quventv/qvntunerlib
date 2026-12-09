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
echo 'Jammy builder contracts: 10 cases passed'
