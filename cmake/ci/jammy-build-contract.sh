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

# Prints the folder an incremental run keeps for a preset between revisions: its source tree, its build folder and its tools.
# $1: the work root. $2: the preset.
qvn_prepare_incremental_work() {
    local root=$1 preset=$2
    [[ -d "$root" && "$preset" =~ ^[a-z][a-z0-9-]*$ ]] || return 1
    local work="$root/incremental/$preset"
    mkdir -p -- "$work" || {
        echo "Incremental work directory cannot be created" >&2
        return 1
    }
    printf '%s\n' "$work"
}

# Takes the lock of a folder, which keeps two runs of one preset from building in the same tree.
# A lock whose owner has gone is taken over. $1: the folder.
qvn_lock_folder() {
    local folder=$1 owner
    [[ -d "$folder" ]] || return 1
    if ! mkdir -- "$folder/.lock" 2>/dev/null; then
        owner=$(cat -- "$folder/.lock/owner" 2>/dev/null || true)
        if [[ "$owner" =~ ^[0-9]+$ ]] && kill -0 "$owner" 2>/dev/null; then
            echo "Another run holds $folder" >&2
            return 1
        fi
        rm -rf -- "$folder/.lock"
        mkdir -- "$folder/.lock" || return 1
    fi
    printf '%s\n' "$$" > "$folder/.lock/owner"
}

# Gives the lock of a folder back. $1: the folder.
qvn_unlock_folder() {
    rm -rf -- "${1:?Folder}/.lock"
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
