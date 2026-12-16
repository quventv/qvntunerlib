# TSDuck as a library on macOS

TSDuck can be linked into a C++23 program with AppleClang and reads PAT, NIT, SDT and EIT from a
transport stream. It cannot drive a physical tuner on macOS, so the tuner itself has to come from
elsewhere. The code behind these results is in [`proofs/macos-tsduck`](../proofs/macos-tsduck).

Measured on 7 December 2026 on an Apple silicon Mac with macOS 27.2.1.

| Component | Version |
|---|---|
| TSDuck | 3.45-4798, the release this proof ran with (Homebrew bottle `3.45-4798_1`; the GitHub release has no macOS asset); packages build the fork at `cmake/ci/tsduck-revision` |
| CMake | 4.5.1 |
| Ninja | 1.13.2 |
| Compiler | Apple clang 21.0.0, Xcode 27.2, SDK 27.2 |

```sh
cmake -S proofs/macos-tsduck -B build -G Ninja
cmake --build build
ctest --test-dir build
```

The cases generate their streams with `tsp` at run time, including damaged ones: a wrong CRC, a
packet without sync byte, a cut tail, an empty file and a file that is not a transport stream.

## Linking

- TSDuck installs no CMake package.
- `pkg-config --libs tsduck` fails: `tsduck.pc` requires `libpcsclite`, while on macOS PCSC is a
  system framework.
- Do not use `tscore.pc` either. It adds `-std=c++20` after the flag CMake writes, and a project
  set to C++23 is compiled as C++20 without a warning (`__cplusplus` printed `202002`).
- [`FindTSDuck.cmake`](../proofs/macos-tsduck/cmake/FindTSDuck.cmake) finds `include/tscore`,
  `include/tsduck` and the two libraries. `libtsduck.dylib` loads `@rpath/libtscore.dylib`.

`std::expected` with its monadic operations, `std::views::zip`, `std::ranges::to` and
`std::jthread` with a stop token all build and run in a program that loads TSDuck, with deployment
targets 27 and 14 and no experimental flag.

## Building qvntuner

GCC cannot link the Homebrew TSDuck, which is built against Apple's C++ library. As on Windows,
TSDuck therefore sits behind a C interface: AppleClang builds `libqvn_tsduck_bridge.dylib`, which the
host loads from its own folder. The package carries the AppleClang host; the GCC build below is for
development, since the GCC runtime of Homebrew claims the system of the Mac that installed it.

```sh
export VCPKG_ROOT=<vcpkg checkout that holds the manifest baseline> TSDUCK="$(brew --prefix tsduck)"
export CC=/usr/bin/clang

CXX=/usr/bin/clang++ cmake --preset clang -DCMAKE_CXX_COMPILER=/usr/bin/clang++
cmake --build build/clang

export CXX="$(brew --prefix gcc)/bin/g++-16"
cmake --preset gcc -DCMAKE_CXX_COMPILER="$CXX" \
  -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" \
  -DQVN_TSDUCK_BRIDGE_DIR="$PWD/build/clang/src/adapters/tsduck"
cmake --build build/gcc
```

`CC` stays AppleClang in both steps: it compiles only the C dependencies, and `curl` includes Apple
headers that GCC does not parse. The TSDuck cases that include TSDuck headers run in the AppleClang
build.

Measured on 8 December 2026 with GCC 16.2.0 and Apple clang 21.0.0: both builds had no compiler
warnings, and the AppleClang suite ran 434 cases and the GCC suite 358. macOS can keep a blocked send
alive well past the 10 second write timeout, so the server releases the tuner of a channel when one
write outlasts that deadline. The linker reports that dependencies built for macOS 27.2 are linked
into a 27.0 target.

AddressSanitizer and ThreadSanitizer reported nothing in the AppleClang builds, nor did
AddressSanitizer in the GCC one. UndefinedBehaviorSanitizer reports 27 misaligned 16-bit loads in the
AppleClang build, all at `tscore/tsMemory.h:170` of the installed TSDuck. GCC ships no ThreadSanitizer
for Apple silicon.

## Older versions of macOS

The Homebrew libraries require macOS 27.0, so a product for an earlier system has to build TSDuck.
This produced `libtscore` and `libtsduck` with a minimum of 14.0 in about two minutes, and every
case passed against them:

```sh
export MACOSX_DEPLOYMENT_TARGET=14.0
flags="NOPCSC=1 NOSRT=1 NORIST=1 NOVATEK=1 NODEKTEC=1 NOHIDES=1 NOJAVA=1 NOPYTHON=1 NODOXYGEN=1 NOGITHUB=1"
make -C src/libtscore $flags
make -C src/libtsduck $flags
```

- `NOCURL=1` does not compile on macOS in this release (`reactor/unix/tsReactiveWebRequest.cpp:56`),
  and neither does `NOOPENSSL=1` (`tls/unix/tsTLSContextGuts.cpp:50`).
- `libtscore` therefore still loads OpenSSL. Homebrew's OpenSSL also requires 27.0, so the producer
  builds OpenSSL for the same target and hands TSDuck its folder (`ALTDEVROOT`).

## The payload

`bash cmake/ci/build-macos.sh <revision> <empty folder>` builds the driver, OpenSSL, the pinned TSDuck
producer and qvntuner with AppleClang, runs the suites and packages them. `MACOSX_DEPLOYMENT_TARGET` is the
oldest system the payload claims (14.0 by default). Everything carried is built for it: OpenSSL and libusb
from their release archives, checked by SHA-256, and the vcpkg dependencies through `cmake/triplets`.
That OpenSSL loads no configuration file and no module, and looks for certificates in the system's
`/private/etc/ssl` instead of the folder it was built in.
Packaging refuses a file that requires more, and a linker report of a newer object stops the producer.
The architecture comes once from `uname -m`, and every compiler of the producer starts with it, since the Xcode
compiler has no x86_64 slice and would build arm64 under Rosetta; the producer stops on any Mach-O file of the
payload built for another one.
With `QVN_BUILD_CACHE` naming a folder kept between runs, OpenSSL, the TSDuck prefix and the driver are built there once
for their version, architecture and oldest supported system, each marked complete only when finished; another key of
the same kind is removed, and the host is built afresh in the work folder.

| Part of the payload | Source |
|---|---|
| `qvntuner`, `libqvn_tsduck_bridge.dylib`, `libhdhomerun.dylib` | the AppleClang build |
| `libtscore.dylib`, `libtsduck.dylib` and their configuration files | the pinned producer; packaging refuses any other copy |
| `qvnusbdvb`, its licence, the notices of webcamd and of the libusb linked into it and its corresponding source (GPL-2.0-only, a separate program) | [qvnusbdvb](https://github.com/quventv/qvnusbdvblib) at the revision `build-macos.sh` names |
| `libssl`, `libcrypto` | OpenSSL built by the producer, which TSDuck cannot be built without here |
| curl, zlib, libedit, libc++ | the system |

Every reference that is not to the system reads `@loader_path/<file>`, no run path remains, and
`manifest.json` states how each file is signed, and under `tools.hostedDriver` the version and the revision of the driver. Packaging runs the packaged `qvnusbdvb --version` and refuses a payload whose driver says another version than the one `build-macos.sh` states beside the revision it pins.

| Environment of `build-macos.sh` | Signature | `manifest.json` |
|---|---|---|
| neither variable | ad hoc, enough to load on the builder | `"signature": "ad-hoc"` |
| `QVN_SIGNING_IDENTITY` | Developer ID with a secure timestamp and the hardened runtime | `"signature": "developer-id"` |
| and `QVN_NOTARY_PROFILE` | the same, then submitted to Apple's notary service, which must accept it | also `"notarization"`, the submission identifier |

The identity is a *Developer ID Application* certificate of the keychain and the profile one stored with
`xcrun notarytool store-credentials`. A loose executable carries no stapled ticket, so a Mac that has
never seen the payload asks Apple for it on first run.

## Reading the tables

- PAT, NIT and SDT are taken as complete tables (`TableHandlerInterface`).
- EIT is taken section by section: a schedule leaves section numbers unused, so the table never
  completes. `BinaryTable::packSections` turns one section into a table that decodes.
- `TSFile` drops an incomplete last packet without saying so
  (`libtsduck/dtv/transport/tsTSPacketStream.cpp:197`) and looks for the sync byte in the first
  packet only (`:103`). A reader has to count both anomalies itself.
- A repeat count of zero in `TSFile::openRead` repeats the file for ever.

## `ts::Tuner` on macOS

Paths are relative to `src/libtsduck/dtv/broadcast` at tag `v3.45-4798`.

| Source | Behaviour |
|---|---|
| `mac/tsTunerDevice.h:24` | `using TunerDevice = TunerBase;`: there is no macOS device class |
| `mac/tsTunerDevice.cpp:17` | Listing tuners fails with "Digital tuners are not implemented on macOS" |
| `tsTunerBase.cpp:34-63` | `open`, `tune`, `start`, `receive` and `getCurrentTuning` fail with "Digital tuners are not implemented" |
| `tsTunerBase.cpp:70-114` | The other methods return `false` or an empty value and report nothing |
| `tsTuner.cpp:60` | A device name ending in `.xml` opens `TunerEmulator` |
| `tsTunerEmulator.cpp:309-380` | The emulator reads each channel from a file or from the output of a command |

`tslsdvb` and `tsp -I dvb` report the same two errors. The emulator works on macOS and is a way to
develop the code above a tuner without one. It replays its file for ever, so bound every run: an
unbounded `-O file` wrote 59 GB in thirty seconds.

## Not proved

- No tuner hardware was used with this build: on macOS a tuner is read through `qvnusbdvb`, tried on the stick (`hardware-trials.md`).
- The macOS 14 build ran on macOS 27 only, never on a macOS 14 system.
- Static linking against `libtsduck.a`, Intel Macs, a distribution signature and an install on a
  second Mac were not tried.
