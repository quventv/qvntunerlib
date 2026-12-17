#!/usr/bin/env bash
# Builds and packages qvntuner on macOS from the pinned TSDuck producer.
#
# bash cmake/ci/build-macos.sh <source revision> <empty work folder>
#
# VCPKG_ROOT names a vcpkg checkout at the manifest baseline. MACOSX_DEPLOYMENT_TARGET is the oldest
# system the payload claims; everything it carries is built here or by vcpkg for that system.
# QVN_SIGNING_IDENTITY names a Developer ID Application identity of the keychain and
# QVN_NOTARY_PROFILE a stored notarytool profile. Without them the payload is signed ad hoc.
# QVN_BUILD_CACHE may name a folder kept between runs for OpenSSL, TSDuck and the driver, each built once per version, and for the
# compiler cache of the host, so that a run which starts from an empty work folder compiles only what changed.
# One folder serves one architecture: a run removes the keys of its kinds that another architecture left.
set -euo pipefail

revision=${1:?Expected full source revision}
work=${2:?Expected an empty work folder}
: "${VCPKG_ROOT:?A vcpkg checkout is required}"
root=$(cd "$(dirname "$0")/../.." && pwd)
. "$root/cmake/ci/version-suffix.sh"
suffix_argument=$(qvn_version_suffix_argument)
producer=$(tr -d '[:space:]' < "$root/cmake/ci/tsduck-revision")
[[ "$producer" =~ ^[0-9a-f]{40}$ ]]
# The USB tuner driver macOS lacks, built from its own repository at this revision, which holds the version below: the package
# runs the program and refuses one that says another.
driver=ffc20e9ead3f6202e9d33c80bc4701df672ea405
driver_version=0.3.5

arch=$(uname -m)
case "$arch" in
    arm64) rid=osx-arm64; triplet=arm64-osx ;;
    x86_64) rid=osx-x64; triplet=x64-osx ;;
    *) echo "Unsupported machine" >&2; exit 2 ;;
esac
export MACOSX_DEPLOYMENT_TARGET=${MACOSX_DEPLOYMENT_TARGET:-14.0}
# TSDuck loads OpenSSL, and a package manager's copy claims the builder's own system.
openssl=4.1.1
openssl_sha256=cb6a1080edd2f71fd0cf785d57df479fe67998aa166151f407cb50e50db8fc62
export VCPKG_OVERLAY_TRIPLETS="$root/cmake/triplets"

[[ "$(git -C "$root" rev-parse HEAD)" == "$revision" ]]
[[ -z "$(git -C "$root" status --porcelain)" ]]
mkdir -p "$work"
[[ -z "$(ls -A "$work")" ]]
work=$(cd "$work" && pwd)
# One job per core, and at most two per three gigabytes of memory, which the heaviest sources of this tree need.
cores=$(sysctl -n hw.ncpu)
memory_gigabytes=$(( $(sysctl -n hw.memsize) / 1073741824 ))
jobs=$(( memory_gigabytes * 2 / 3 ))
(( jobs > cores )) && jobs=$cores
(( jobs < 1 )) && jobs=1
cache=${QVN_BUILD_CACHE:-}
if [[ -n "$cache" ]]; then mkdir -p "$cache" && cache=$(cd "$cache" && pwd); fi

# Prints the folder an input lives in: the work folder, or the kept cache, where older keys of its kind go.
qvn_input_folder() {
    local kind=$1 key=$2
    if [[ -z "$cache" ]]; then printf '%s\n' "$work/$kind"; return; fi
    find "$cache" -mindepth 1 -maxdepth 1 -name "$kind-*" ! -name "$kind-$key" ! -name "$kind-$key.complete" -exec rm -rf {} +
    printf '%s\n' "$cache/$kind-$key"
}

# The presets generate with Ninja, which CMake would otherwise refuse with a message that names no remedy.
command -v ninja > /dev/null || { echo "Ninja is required by the presets: brew install ninja" >&2; exit 2; }

# A marker beside each input, written last, so an interrupted build is started again rather than read.
driver_root=$(qvn_input_folder driver "$driver-$arch-$MACOSX_DEPLOYMENT_TARGET")
if [[ ! -f "$driver_root.complete" ]]; then
    rm -rf "$driver_root" "$work/qvnusbdvb"
    git clone --quiet --filter=blob:none --no-checkout https://github.com/quventv/qvnusbdvblib.git "$work/qvnusbdvb"
    git -C "$work/qvnusbdvb" checkout --quiet --detach "$driver"
    bash "$work/qvnusbdvb/cmake/build-macos.sh" "$driver" "$driver_root"
    # Only the finished program and its notices are read again.
    find "$driver_root" -mindepth 1 -maxdepth 1 ! -name driver -exec rm -rf {} +
    touch "$driver_root.complete"
fi

# OpenSSL is configured for /usr/local and installed below its own folder, so that no path of the builder is compiled in.
openssl_root=$(qvn_input_folder openssl "$openssl-$arch-$MACOSX_DEPLOYMENT_TARGET-neutral")
openssl_prefix="$openssl_root/usr/local"
if [[ ! -f "$openssl_root.complete" ]]; then
    rm -rf "$openssl_root" "$work/openssl-source"
    mkdir -p "$work/openssl-source"
    curl -fsSL -o "$work/openssl-source/openssl.tar.gz" \
        "https://github.com/openssl/openssl/releases/download/openssl-$openssl/openssl-$openssl.tar.gz"
    echo "$openssl_sha256  $work/openssl-source/openssl.tar.gz" | shasum -a 256 -c -
    tar -xzf "$work/openssl-source/openssl.tar.gz" -C "$work/openssl-source"
    # OpenSSL is built to configure and load nothing from a folder of the builder, which someone else may create on a user's Mac.
    (cd "$work/openssl-source/openssl-$openssl" && ./Configure "darwin64-$arch-cc" shared no-tests no-docs no-dso no-autoload-config \
        -Wl,-headerpad_max_install_names --prefix=/usr/local --libdir=lib --openssldir=/private/etc/ssl && make -j"$jobs" && make DESTDIR="$openssl_root" install_sw) > "$work/openssl.log" 2>&1
    # The install names say /usr/local; the programs of this build, TSDuck's and the tests, load the libraries from where they stand.
    chmod u+w "$openssl_prefix"/lib/lib*.4.dylib
    for library in libcrypto.4 libssl.4; do install_name_tool -id "$openssl_prefix/lib/$library.dylib" "$openssl_prefix/lib/$library.dylib"; done
    install_name_tool -change /usr/local/lib/libcrypto.4.dylib "$openssl_prefix/lib/libcrypto.4.dylib" "$openssl_prefix/lib/libssl.4.dylib"
    cp "$work/openssl-source/openssl-$openssl/LICENSE.txt" "$openssl_prefix/LICENSE.txt"
    touch "$openssl_root.complete"
fi

tsduck_root=$(qvn_input_folder tsduck-prefix "$producer-$arch-$MACOSX_DEPLOYMENT_TARGET-openssl-$openssl-neutral")
if [[ ! -f "$tsduck_root.complete" ]]; then
    rm -rf "$tsduck_root" "$work/tsduck"
    git clone --quiet --filter=blob:none --no-checkout https://github.com/quventv/tsduck.git "$work/tsduck"
    git -C "$work/tsduck" checkout --quiet --detach "$producer"
    [[ "$(git -C "$work/tsduck" rev-parse HEAD)" == "$producer" ]]
    # The options of the Linux producer without NOCURL and NOOPENSSL, which do not compile on macOS: curl
    # is the system's, and OpenSSL travels in the payload.
    # SYSPREFIX is named because TSDuck would otherwise install below the Homebrew of the builder.
    flags=(NODEKTEC=1 NODTAPI=1 NOHIDES=1 NOVATEK=1 NOPCSC=1 NOZLIB=1 NOSRT=1 NORIST=1
           NOJAVA=1 NOPYTHON=1 NOEDITLINE=1 NOHWACCEL=1 NODOXYGEN=1 NOGITHUB=1 SYSPREFIX=/usr/local
           ALTDEVROOT="$openssl_prefix" CC="/usr/bin/cc -arch $arch" CXX="/usr/bin/c++ -arch $arch")
    for library in libtscore libtsduck; do
        make -j"$jobs" -C "$work/tsduck/src/$library" "${flags[@]}"
        make NOTEST=true -C "$work/tsduck/src/$library" install-tools install-devel SYSROOT="$tsduck_root" "${flags[@]}"
    done
    # CMake would fall back to an installed TSDuck rather than fail on an empty prefix.
    [[ -f "$tsduck_root/usr/local/lib/libtsduck.dylib" && -f "$tsduck_root/usr/local/lib/libtscore.dylib" ]]
    mkdir -p "$tsduck_root/usr/local/share/doc/tsduck"
    cp "$work/tsduck/LICENSE.txt" "$work/tsduck/OTHERS.txt" "$tsduck_root/usr/local/share/doc/tsduck/"
    touch "$tsduck_root.complete"
fi
export TSDUCK="$tsduck_root/usr/local"
printf '%s\n' "$producer" > "$work/tsduck-revision"

# The compiler cache is kept beside the other inputs and keyed by what changes its objects. Without the cache folder or ccache the host
# is compiled in full, which is said here rather than found in the timing.
launcher_arguments=()
if [[ -z "$cache" ]]; then
    echo "QVN_BUILD_CACHE names no folder: the host is compiled without a compiler cache" >&2
elif ! command -v ccache > /dev/null; then
    echo "ccache is not installed (brew install ccache): the host is compiled without a compiler cache" >&2
else
    export CCACHE_DIR
    CCACHE_DIR=$(qvn_input_folder ccache "$arch-$MACOSX_DEPLOYMENT_TARGET")
    # The compiler named by /usr/bin is a shim of the selected Xcode: its version line, not its date, says which compiler made an object.
    export CCACHE_COMPILERCHECK='%compiler% --version' CCACHE_MAXSIZE=5G
    ccache --zero-stats > /dev/null
    launcher_arguments=(-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache)
fi

# The ports are installed in a folder shared by every run of this architecture, as the cache is, and named after no person: OpenSSL
# compiles its install folder into the binary. One run per architecture at a time on a Mac uses it.
vcpkg_installed=/private/var/tmp/qvn-vcpkg-$arch
# AppleClang builds the host and the TSDuck bridge together against the system's C++ library; a GCC runtime
# would claim the builder's own system. The HTTP library would otherwise link whatever compression libraries
# the builder happens to have installed.
CC=/usr/bin/clang CXX=/usr/bin/clang++ cmake --preset clang -S "$root" -B "$work/host" -DVCPKG_INSTALLED_DIR="$vcpkg_installed" \
    -DCMAKE_CXX_COMPILER=/usr/bin/clang++ -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" -DVCPKG_TARGET_TRIPLET="$triplet" \
    -DCMAKE_OSX_ARCHITECTURES="$arch" -DQVN_SOURCE_COMMIT="$revision" "$suffix_argument" -DHTTPLIB_USE_ZSTD_IF_AVAILABLE=OFF -DHTTPLIB_USE_BROTLI_IF_AVAILABLE=OFF \
    ${launcher_arguments[@]+"${launcher_arguments[@]}"}
cmake --build "$work/host" --parallel "$jobs" 2>&1 | tee "$work/host.log"
[[ -z "${CCACHE_DIR:-}" ]] || ccache --show-stats
# The load command of a linked file states the target asked for, not what its static parts need.
if grep -q "was built for newer 'macOS' version" "$work/host.log"; then
    echo "A dependency was built for a newer system than the payload claims" >&2
    exit 1
fi
# TSDuck reads its configuration files from /opt/homebrew or /usr/local by architecture when none stands beside the tests.
# Multicast cases join a network group: never run on a Mac.
TSPLUGINS_PATH="$TSDUCK/share/tsduck" ctest --test-dir "$work/host" --output-on-failure --timeout 90 -j "$jobs" -LE '^multicast$'

pwsh -NoProfile -File "$root/cmake/ci/package-macos.ps1" -Rid "$rid" -Build "$work/host" \
    -BridgeBuild "$work/host" -Output "$work/payload" -SourceCommit "$revision" \
    -TsduckRevisionFile "$work/tsduck-revision" -OpenSslPrefix "$openssl_prefix" \
    -MinimumMacOS "$MACOSX_DEPLOYMENT_TARGET" -VcpkgInstalled "$vcpkg_installed" \
    -SigningIdentity "${QVN_SIGNING_IDENTITY:-}" -NotaryProfile "${QVN_NOTARY_PROFILE:-}" \
    -HostedDriver "$driver_root/driver" -HostedDriverVersion "$driver_version" -HostedDriverRevision "$driver"
# A compiler that ignores the requested architecture would label foreign code with the name of this payload.
bash "$root/cmake/ci/require-macos-architecture.sh" "$arch" "$work/payload"
