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