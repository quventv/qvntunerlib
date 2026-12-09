#!/usr/bin/env bash
# Builds and packages qvntuner on macOS from the pinned TSDuck producer.
#
# bash cmake/ci/build-macos.sh <source revision> <empty work folder>
#
# VCPKG_ROOT names a vcpkg checkout at the manifest baseline. MACOSX_DEPLOYMENT_TARGET is the oldest
# system the payload claims; everything it carries is built here or by vcpkg for that system.
# QVN_SIGNING_IDENTITY names a Developer ID Application identity of the keychain and
# QVN_NOTARY_PROFILE a stored notarytool profile. Without them the payload is signed ad hoc.
set -euo pipefail

revision=${1:?Expected full source revision}
work=${2:?Expected an empty work folder}
: "${VCPKG_ROOT:?A vcpkg checkout is required}"
root=$(cd "$(dirname "$0")/../.." && pwd)
producer=$(tr -d '[:space:]' < "$root/cmake/ci/tsduck-revision")
[[ "$producer" =~ ^[0-9a-f]{40}$ ]]
# The USB tuner driver macOS lacks, built from its own repository at this revision.
driver=833b8bb7984172a43b7ca4be83dd8a309da89b45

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
jobs=$(sysctl -n hw.ncpu)

git clone --quiet --filter=blob:none --no-checkout https://github.com/quventv/tsduck.git "$work/tsduck"
git -C "$work/tsduck" checkout --quiet --detach "$producer"
[[ "$(git -C "$work/tsduck" rev-parse HEAD)" == "$producer" ]]
git -C "$work/tsduck" rev-parse HEAD > "$work/tsduck-revision"

git clone --quiet --filter=blob:none --no-checkout https://github.com/quventv/qvnusbdvblib.git "$work/qvnusbdvb"
git -C "$work/qvnusbdvb" checkout --quiet --detach "$driver"
bash "$work/qvnusbdvb/cmake/build-macos.sh" "$driver" "$work/driver-work"

mkdir -p "$work/openssl-source"
curl -fsSL -o "$work/openssl-source/openssl.tar.gz" \
    "https://github.com/openssl/openssl/releases/download/openssl-$openssl/openssl-$openssl.tar.gz"
echo "$openssl_sha256  $work/openssl-source/openssl.tar.gz" | shasum -a 256 -c -
tar -xzf "$work/openssl-source/openssl.tar.gz" -C "$work/openssl-source"
# The prefix is this work folder, a path someone else may create on a user's Mac: OpenSSL is built to
# configure and load nothing from it.
(cd "$work/openssl-source/openssl-$openssl" && ./Configure "darwin64-$arch-cc" shared no-tests no-docs no-dso no-autoload-config \
    --prefix="$work/openssl" --libdir=lib --openssldir=/private/etc/ssl && make -j"$jobs" && make install_sw) > "$work/openssl.log" 2>&1
cp "$work/openssl-source/openssl-$openssl/LICENSE.txt" "$work/openssl/LICENSE.txt"

# The options of the Linux producer without NOCURL and NOOPENSSL, which do not compile on macOS: curl
# is the system's, and OpenSSL travels in the payload.
# SYSPREFIX is named because TSDuck would otherwise install below the Homebrew of the builder.
flags=(NODEKTEC=1 NODTAPI=1 NOHIDES=1 NOVATEK=1 NOPCSC=1 NOZLIB=1 NOSRT=1 NORIST=1
       NOJAVA=1 NOPYTHON=1 NOEDITLINE=1 NOHWACCEL=1 NODOXYGEN=1 NOGITHUB=1 SYSPREFIX=/usr/local
       ALTDEVROOT="$work/openssl" CC="/usr/bin/cc -arch $arch" CXX="/usr/bin/c++ -arch $arch")
for library in libtscore libtsduck; do
    make -j"$jobs" -C "$work/tsduck/src/$library" "${flags[@]}"
    make NOTEST=true -C "$work/tsduck/src/$library" install-tools install-devel SYSROOT="$work/prefix" "${flags[@]}"
done
export TSDUCK="$work/prefix/usr/local"
# CMake would fall back to an installed TSDuck rather than fail on an empty prefix.
[[ -f "$TSDUCK/lib/libtsduck.dylib" && -f "$TSDUCK/lib/libtscore.dylib" ]]
mkdir -p "$TSDUCK/share/doc/tsduck"
cp "$work/tsduck/LICENSE.txt" "$work/tsduck/OTHERS.txt" "$TSDUCK/share/doc/tsduck/"

# AppleClang builds the host and the TSDuck bridge together against the system's C++ library; a GCC runtime
# would claim the builder's own system. The HTTP library would otherwise link whatever compression libraries
# the builder happens to have installed.
CC=/usr/bin/clang CXX=/usr/bin/clang++ cmake --preset clang -S "$root" -B "$work/host" \
    -DCMAKE_CXX_COMPILER=/usr/bin/clang++ -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" -DVCPKG_TARGET_TRIPLET="$triplet" \
    -DCMAKE_OSX_ARCHITECTURES="$arch" -DQVN_SOURCE_COMMIT="$revision" -DHTTPLIB_USE_ZSTD_IF_AVAILABLE=OFF -DHTTPLIB_USE_BROTLI_IF_AVAILABLE=OFF
cmake --build "$work/host" --parallel "$jobs" 2>&1 | tee "$work/host.log"
# The load command of a linked file states the target asked for, not what its static parts need.
if grep -q "was built for newer 'macOS' version" "$work/host.log"; then
    echo "A dependency was built for a newer system than the payload claims" >&2
    exit 1
fi
# TSDuck reads its configuration files from /opt/homebrew or /usr/local by architecture when none stands beside the tests.
TSPLUGINS_PATH="$TSDUCK/share/tsduck" ctest --test-dir "$work/host" --output-on-failure --timeout 90 -j 4

pwsh -NoProfile -File "$root/cmake/ci/package-macos.ps1" -Rid "$rid" -Build "$work/host" \
    -BridgeBuild "$work/host" -Output "$work/payload" -SourceCommit "$revision" \
    -TsduckRevisionFile "$work/tsduck-revision" -OpenSslPrefix "$work/openssl" \
    -MinimumMacOS "$MACOSX_DEPLOYMENT_TARGET" \
    -SigningIdentity "${QVN_SIGNING_IDENTITY:-}" -NotaryProfile "${QVN_NOTARY_PROFILE:-}" \
    -HostedDriver "$work/driver-work/driver"
# A compiler that ignores the requested architecture would label foreign code with the name of this payload.
bash "$root/cmake/ci/require-macos-architecture.sh" "$arch" "$work/payload"
