#!/usr/bin/env bash

qvn_assert_clean_checkout() {
    local repo=$1 revision=$2 actual status
    [[ "$revision" =~ ^[0-9a-f]{40}$ ]] || return 1
    actual=$(git -c safe.directory="$repo" -C "$repo" rev-parse HEAD) || return 1
    status=$(git -c safe.directory="$repo" -C "$repo" status --porcelain) || return 1
    [[ "$actual" == "$revision" && -z "$status" ]] || {
        echo "Checkout is not the clean requested revision" >&2
        return 1
    }
}

qvn_rid_for_machine() {
    case "${1:-}" in
        x86_64) printf 'linux-x64\n' ;;
        aarch64) printf 'linux-arm64\n' ;;
        *) echo "Unsupported builder machine '${1:-}'" >&2; return 1 ;;
    esac
}

qvn_prepare_revision_work() {
    local root=$1 revision=$2
    [[ -d "$root" && "$revision" =~ ^[0-9a-f]{40}$ ]] || return 1
    local work="$root/$revision"
    mkdir -- "$work" || {
        echo "Revision work directory already exists or cannot be created" >&2
        return 1
    }
    printf '%s\n' "$work"
}
