#!/usr/bin/env bash
# build-macos.sh gives CMake the suffix of the run, or clears the one a kept tree holds, as the Linux and Windows builders do.
#
# bash tests/host/macos_suffix_contract_tests.sh <build-macos.sh>
#
# The script runs on any system with bash: commands that name the machine or build something are replaced by fakes, and the
# first call of cmake is captured and ends the run.
set -euo pipefail

script=$(cd "$(dirname "${1:?Expected build-macos.sh}")" && pwd)/$(basename "$1")
source_root=$(cd "$(dirname "$script")/../.." && pwd)
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
fail() { echo "macos suffix contract: $*" >&2; exit 1; }

# Writes a fake command that runs the body given.
fake() { printf '#!/usr/bin/env bash\n%s\n' "$2" > "$scratch/bin/$1"; chmod +x "$scratch/bin/$1"; }
mkdir "$scratch/bin"
fake uname 'echo arm64'
fake sysctl 'echo 2'
fake git 'case "$*" in *"rev-parse HEAD") printf "%s\n" "$QVN_FAKE_REVISION" ;; esac'
fake cmake 'printf "%s\n" "$@" > "$QVN_CAPTURE"; exit 99'

# Makes a copy of the builder whose root is its own folder tree, with the first line that passes the suffix left out when asked.
make_tree() {
    local name=$1 mutate=$2
    local tree="$scratch/$name"
    mkdir -p "$tree/cmake/ci"
    cp "$source_root/cmake/ci/version-suffix.sh" "$source_root/cmake/ci/tsduck-revision" "$tree/cmake/ci/"
    if [[ "$mutate" == leave-out ]]; then
        sed 's/ "\$suffix_argument"//' "$script" > "$tree/cmake/ci/build-macos.sh"
        grep -q 'suffix_argument"' "$tree/cmake/ci/build-macos.sh" && fail 'the mutated builder still passes the suffix'
    else
        cp "$script" "$tree/cmake/ci/build-macos.sh"
    fi
    printf '%s\n' "$tree"
}

# Runs a builder with the suffix given, to its first call of cmake, and prints the arguments it passed.
configure_arguments() {
    local tree=$1 suffix=$2
    local work cache
    work=$(mktemp -d "$scratch/work-XXXXXX")
    cache=$(mktemp -d "$scratch/cache-XXXXXX")
    local target=14.0 arch=arm64
    local driver openssl producer
    driver=$(sed -n 's/^driver=\([0-9a-f]*\)$/\1/p' "$tree/cmake/ci/build-macos.sh")
    openssl=$(sed -n 's/^openssl=\(.*\)$/\1/p' "$tree/cmake/ci/build-macos.sh")
    producer=$(tr -d '[:space:]' < "$tree/cmake/ci/tsduck-revision")
    # The inputs a kept cache already holds, so that the run goes straight to the configuration.
    mkdir -p "$cache"
    touch "$cache/driver-$driver-$arch-$target.complete" "$cache/openssl-$openssl-$arch-$target-neutral.complete" \
        "$cache/tsduck-prefix-$producer-$arch-$target-openssl-$openssl-neutral.complete"
    export QVN_FAKE_REVISION=rev QVN_CAPTURE="$scratch/captured"
    rm -f "$QVN_CAPTURE"
    local status=0
    env PATH="$scratch/bin:$PATH" VCPKG_ROOT=/nonexistent MACOSX_DEPLOYMENT_TARGET=$target QVN_BUILD_CACHE="$cache" QVN_VERSION_SUFFIX="$suffix" \
        bash "$tree/cmake/ci/build-macos.sh" rev "$work" > "$scratch/run.log" 2>&1 || status=$?
    [[ "$status" == 99 ]] || { cat "$scratch/run.log" >&2; fail "the builder stopped with status $status before it configured"; }
    cat "$QVN_CAPTURE"
}

tree=$(make_tree real keep)
given=$(configure_arguments "$tree" -rc04)
grep -qx -- '-DQVN_VERSION_SUFFIX=-rc04' <<< "$given" || fail 'a run with a suffix does not pass it'
grep -q -- '-UQVN_VERSION_SUFFIX' <<< "$given" && fail 'a run with a suffix also clears it'
cleared=$(configure_arguments "$tree" '')
grep -qx -- '-UQVN_VERSION_SUFFIX' <<< "$cleared" || fail 'a run without a suffix does not clear the one a kept tree holds'
grep -q -- '-DQVN_VERSION_SUFFIX' <<< "$cleared" && fail 'a run without a suffix passes one'

# The check can fail: a builder that leaves the argument out passes neither.
mutated=$(make_tree mutated leave-out)
left_out=$(configure_arguments "$mutated" -rc04)
grep -q -- 'QVN_VERSION_SUFFIX' <<< "$left_out" && fail 'the mutated builder still shows the suffix to CMake'
echo 'macos suffix contract: 3 cases'