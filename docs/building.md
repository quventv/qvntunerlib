# Building

You need CMake 3.31 or later, Ninja, vcpkg (`VCPKG_ROOT`) and GCC 16.2, or AppleClang on macOS.

## Linux

Release packages for `linux/amd64` and `linux/arm64` come from the Ubuntu 22.04 builder (glibc 2.35):

```sh
bash cmake/ci/build-linux-docker.sh <platform> <work folder> <revision>
```

| Variable | Effect |
|---|---|
| `QVN_PRESET` | `gcc` (default), `gcc-check`, `gcc-asan`, `gcc-tsan`, `gcc-coverage`, `gcc-docs` |
| `QVN_BUILD_CACHE` | Keeps vcpkg and its downloads between runs |
| `QVN_TSDUCK_SOURCE` | Uses a local clone of the TSDuck fork |
| `QVN_INCREMENTAL`, `QVN_PARALLEL_RUNS` | Incremental test builds |

For a local build, install the TSDuck 3.45 development packages and kernel headers 5.15 or later, then:

```sh
cmake --preset gcc -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"
cmake --build build/gcc
ctest --test-dir build/gcc --output-on-failure
```

## Windows

The TSDuck and SAT>IP bridges are built with MSVC, from a Visual Studio developer prompt:

```powershell
cmake --preset msvc
cmake --build --preset msvc --target qvn_tsduck_bridge qvn_satip_bridge
```

The rest is built with the `gcc` preset in MSYS2 UCRT64, with `QVN_TSDUCK_BRIDGE_DIR` and `QVN_SATIP_BRIDGE_DIR` set to the MSVC output. `cmake/ci/build-windows.ps1` does both and packages the result (`-Environment CLANGARM64` for arm64, unsupported).

## macOS

```sh
bash cmake/ci/build-macos.sh <revision> <empty folder>
```

It builds OpenSSL, TSDuck, the qvnusbdvb driver and qvntuner for the machine's architecture, runs the tests and packages them.

| Variable | Effect |
|---|---|
| `MACOSX_DEPLOYMENT_TARGET` | Oldest macOS, 14.0 by default |
| `QVN_SIGNING_IDENTITY` | Developer ID signature with hardened runtime; ad hoc without it |
| `QVN_NOTARY_PROFILE` | Notarization with a stored `notarytool` profile |
| `QVN_BUILD_CACHE` | Keeps the dependencies between runs |

Intel packages are built under Rosetta.

## Options

| CMake option | Effect |
|---|---|
| `QVN_C_ABI`, `QVN_EXAMPLES` | C library and examples, on by default |
| `QVN_SENTRY`, `QVN_SENTRY_PREFIX` | Telemetry |
| `QVN_REQUIRE_DOCS` | Fails without Doxygen |
| `QVN_HARDENING` | Release hardening flags |
| `QVN_VERSION_SUFFIX` | `-rcNN` |

## Tests

`ctest` runs the suites. Sanitizers: `gcc-asan`, `gcc-tsan`, `asan`, `tsan`; fuzzing: `msvc-fuzz`. The `multicast` test is excluded on Windows and macOS (`-LE '^multicast$'`). The workflow `Native on hosted runners` builds and tests a revision on GitHub runners for Linux, Windows and macOS, x64 and arm64.
