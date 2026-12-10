#!/usr/bin/env bash
set -euo pipefail
. /etc/os-release
[[ "$VERSION_CODENAME" == trixie ]]
here=$(cd "$(dirname "$0")" && pwd)
. "$here/tool-pins.sh"
apt-get update
apt-get install -y --no-install-recommends ca-certificates curl git ninja-build zip unzip pkg-config patchelf build-essential \
  autoconf autoconf-archive automake libtool make bison flex python3 libicu-dev libssl-dev
qvn_pin_tools "$(uname -m)"
work=$(mktemp -d)
fetch() {
  local url=$1 sha=$2
  local name=${url##*/}
  curl --fail --show-error --silent --location --retry 2 "$url" -o "$work/$name"
  printf '%s  %s\n' "$sha" "$work/$name" | sha256sum --check --status
}
# The fork at the pinned revision, the decoder the product ships, not the upstream package.
bash "$here/build-tsduck-fork.sh" "$RUNNER_TEMP/tsduck" "$here/tsduck-revision"
fetch "$cmake_url" "$cmake_sha"
mkdir -p /opt/cmake
tar -xzf "$work/${cmake_url##*/}" -C /opt/cmake --strip-components=1
fetch "$pwsh_url" "$pwsh_sha"
mkdir -p /opt/pwsh
tar -xzf "$work/${pwsh_url##*/}" -C /opt/pwsh
chmod +x /opt/pwsh/pwsh
printf '%s\n' /opt/cmake/bin /opt/pwsh >> "$GITHUB_PATH"
baseline=$(python3 -c 'import json; print(json.load(open("vcpkg.json"))["builtin-baseline"])')
git clone --filter=blob:none --no-checkout https://github.com/microsoft/vcpkg.git "$RUNNER_TEMP/vcpkg"
git -C "$RUNNER_TEMP/vcpkg" checkout --detach "$baseline"
test "$(git -C "$RUNNER_TEMP/vcpkg" rev-parse HEAD)" = "$baseline"
"$RUNNER_TEMP/vcpkg/bootstrap-vcpkg.sh" -disableMetrics
printf 'VCPKG_ROOT=%s\n' "$RUNNER_TEMP/vcpkg" >> "$GITHUB_ENV"
