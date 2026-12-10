#!/usr/bin/env bash
# Versions and checksums of the tools the Linux builders download. Sourced by the builder image and by
# linux-dependencies.sh; a version moves here and nowhere else.

qvn_cmake_version=4.5.1
qvn_pwsh_version=7.7.0
qvn_ninja_version=1.12.1

# Sets the file names and checksums of the tools for one machine.
# $1: x86_64 or aarch64.
qvn_pin_tools() {
    case "$1" in
        x86_64)
            cmake_arch=x86_64 cmake_sha=83b71181fb62b4fe8f26067a9321448572e7a43bd04ff6c7f54a24c33698f16d
            pwsh_arch=x64 pwsh_sha=c89d9c682d2c403dfe726f3df948e359675235a5bd6fab535776de69729ca0cb
            ninja_zip=ninja-linux.zip ninja_sha=6f98805688d19672bd699fbbfa2c2cf0fc054ac3df1f0e6a47664d963d530255 ;;
        aarch64)
            cmake_arch=aarch64 cmake_sha=3bec208f11ed96c173032eeaf97937c54dd246acefee22acd7794a6b4e70d536
            pwsh_arch=arm64 pwsh_sha=e59c89776eaa59790d44b3edd14277435225ab08b6e7603763101b89de83d935
            ninja_zip=ninja-linux-aarch64.zip ninja_sha=5c25c6570b0155e95fce5918cb95f1ad9870df5768653afe128db822301a05a1 ;;
        *) echo "Unsupported builder machine '$1'" >&2; return 64 ;;
    esac
    cmake_url="https://github.com/Kitware/CMake/releases/download/v${qvn_cmake_version}/cmake-${qvn_cmake_version}-linux-${cmake_arch}.tar.gz"
    pwsh_url="https://github.com/PowerShell/PowerShell/releases/download/v${qvn_pwsh_version}/powershell-${qvn_pwsh_version}-linux-${pwsh_arch}.tar.gz"
    ninja_url="https://github.com/ninja-build/ninja/releases/download/v${qvn_ninja_version}/${ninja_zip}"
}
