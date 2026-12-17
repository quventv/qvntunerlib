# Building

You need CMake 3.31 or later, Ninja, vcpkg (`VCPKG_ROOT`) and GCC 16.2, or AppleClang on macOS.

## Linux

Packages for `linux/amd64` and `linux/arm64` come from the Ubuntu 22.04 builder (glibc 2.35), which needs Docker and a clean checkout of the revision:

```sh
bash cmake/ci/build-linux-docker.sh <platform> <work folder> <revision>
```

| Variable | Effect |
|---|---|
| `QVN_PRESET` | `gcc` (default), `gcc-check`, `gcc-asan`, `gcc-tsan`, `gcc-coverage`, `gcc-docs` |
| `QVN_BUILD_CACHE` | Keeps vcpkg and its downloads between runs |
| `QVN_TSDUCK_SOURCE` | Uses a local clone of the TSDuck fork |
| `QVN_INCREMENTAL` | `1` keeps the source and build folders between test runs |
| `QVN_PARALLEL_RUNS` | Number of runs sharing the machine's build jobs |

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

The rest is built with the `gcc` preset in MSYS2 UCRT64, with `QVN_TSDUCK_BRIDGE_DIR` and `QVN_SATIP_BRIDGE_DIR` set to the MSVC output. One script fetches the dependencies, does both builds, runs the tests and packages the result; it needs MSYS2 in `C:\msys64` (`-Msys2Root` elsewhere):

```powershell
./cmake/ci/build-windows.ps1 -SourceCommit (git rev-parse HEAD) -WorkRoot C:\qvn-work -Output C:\qvn-package
```

`-Environment CLANGARM64` builds for arm64, which is unsupported.

## macOS

```sh
bash cmake/ci/build-macos.sh <revision> <empty folder>
```

It needs a clean checkout of the revision, `VCPKG_ROOT`, CMake, Ninja, pkgconf, autoconf, automake, libtool and PowerShell; ccache is optional. It builds OpenSSL, TSDuck, the qvnusbdvb driver and qvntuner for the machine's architecture, runs the tests and packages them.

| Variable | Effect |
|---|---|
| `MACOSX_DEPLOYMENT_TARGET` | Oldest macOS, 14.0 by default |
| `QVN_SIGNING_IDENTITY` | Developer ID signature with hardened runtime; ad hoc without it |
| `QVN_NOTARY_PROFILE` | Notarization with a stored `notarytool` profile |
| `QVN_BUILD_CACHE` | Keeps the dependencies between runs and, with ccache installed, a compiler cache of the host |

For an Intel package, run it on an Intel Mac or under Rosetta.

## Options

| CMake option | Effect |
|---|---|
| `QVN_C_ABI`, `QVN_EXAMPLES` | C library and examples, on by default |
| `QVN_SENTRY`, `QVN_SENTRY_PREFIX` | Telemetry, on by default except under MinGW without a prefix. `-DQVN_SENTRY=OFF` builds without the Sentry package |
| `QVN_REQUIRE_DOCS` | Fails without Doxygen |
| `QVN_HARDENING` | Release hardening flags |
| `QVN_BENCHMARKS` | Builds the benchmarks of `tests/bench`, off by default |
| `QVN_SOURCE_COMMIT` | The full checkout SHA that packaged builds report, `dev` by default |
| `QVN_VERSION_SUFFIX` | `-rcNN` |

## Tests

`ctest` runs the suites. The systemd test of the daemon exists only on Linux, with PowerShell and `tsp` installed. The sanitizer presets are `gcc-asan`, `gcc-tsan`, `asan` and `tsan`, and `msvc-fuzz` is the fuzzing one. The `multicast` test is excluded on Windows and macOS (`-LE '^multicast$'`). The workflow `Native on hosted runners` builds and tests a revision on GitHub runners for Linux, Windows and macOS, x64 and arm64.
