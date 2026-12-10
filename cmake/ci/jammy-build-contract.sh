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

qvn_sync_pinned_checkout() {
    local url=$1 path=$2 revision=$3
    [[ "$revision" =~ ^[0-9a-f]{40}$ ]] || return 1
    [[ -d "$path/.git" ]] || git clone --quiet --filter=blob:none --no-checkout "$url" "$path" || return 1
    git -c safe.directory="$path" -C "$path" cat-file -e "$revision^{commit}" 2>/dev/null \
        || git -c safe.directory="$path" -C "$path" fetch --quiet --filter=blob:none origin "$revision" || return 1
    git -c safe.directory="$path" -C "$path" checkout --quiet --force --detach "$revision" || return 1
    # Ignored files are a tool's own caches, such as the vcpkg program and its downloads.
    git -c safe.directory="$path" -C "$path" clean -ffdq || return 1
    qvn_assert_clean_checkout "$path" "$revision"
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

# The work folder of a run that packages nothing, which may be made again for the same revision: a sanitizer or coverage
# run leaves no payload that a second run could mix with its own.
qvn_prepare_preset_work() {
    local root=$1 revision=$2
    [[ -d "$root" && "$revision" =~ ^[0-9a-f]{40}$ ]] || return 1
    local work="$root/$revision"
    mkdir -p -- "$work" || {
        echo "Revision work directory cannot be created" >&2
        return 1
    }
    printf '%s\n' "$work"
}
