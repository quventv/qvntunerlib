#!/usr/bin/env bash

# Prints the pre-release suffix of the version a build states: QVN_VERSION_SUFFIX, empty or -rcNN.
qvn_version_suffix() {
    local suffix=${QVN_VERSION_SUFFIX:-}
    [[ "$suffix" =~ ^(-rc[0-9][0-9])?$ ]] || {
        echo "QVN_VERSION_SUFFIX must be empty or -rcNN" >&2
        return 64
    }
    printf '%s' "$suffix"
}

# Prints the configure argument of the suffix for a kept build tree.
# Without a suffix, -U lets the source default apply.
qvn_version_suffix_argument() {
    local suffix
    suffix=$(qvn_version_suffix) || return
    if [[ -n "$suffix" ]]; then
        printf '%s' "-DQVN_VERSION_SUFFIX=$suffix"
    else
        printf '%s' '-UQVN_VERSION_SUFFIX'
    fi
}