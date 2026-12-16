<p align="center"><img src="docs/assets/header.svg" alt="Television test card of qvntuner" width="100%"></p>

# qvntuner

[![Version](https://img.shields.io/badge/dynamic/regex?url=https%3A%2F%2Fraw.githubusercontent.com%2Fquventv%2Fqvntunerlib%2Fmaster%2FCMakeLists.txt&search=qvntuner%20VERSION%20(%5B0-9.%5D%2B)&replace=%241&label=version)](CHANGELOG.md)
[![Licence](https://img.shields.io/github/license/quventv/qvntunerlib?label=licence)](LICENSE)
![C++23](https://img.shields.io/badge/C%2B%2B-23-00599C?logo=cplusplus&logoColor=white)
![GCC 16](https://img.shields.io/badge/GCC-16-A42E2B?logo=gnu&logoColor=white)
![CMake 3.31+](https://img.shields.io/badge/CMake-3.31%2B-064F8C?logo=cmake&logoColor=white)
![Windows, Linux and macOS](https://img.shields.io/badge/platform-Windows%20%7C%20Linux%20%7C%20macOS-555555)
![HDHomeRun compatible](https://img.shields.io/badge/HDHomeRun-compatible-e8540e)
![XMLTV guide](https://img.shields.io/badge/guide-XMLTV-555555)
![Last commit](https://img.shields.io/github/last-commit/quventv/qvntunerlib)

qvntuner receives digital television from the tuners of a computer and from tuners on the network. It is a C++ library with a C interface, and a daemon built on it that answers as an HDHomeRun device, publishes the guide it reads from the broadcast as XMLTV and serves an HTTP interface for scans, signal readings, teletext and recording leases. [Quven](https://quven.tv) uses it for live television; any program that reads HDHomeRun devices can use the daemon.

The repository is `qvntunerlib`, the library is `qvntuner` and so is the daemon binary. The source and the public headers are C++23.

## What has been tried on a device

The test suites run on synthetic streams and scripted peers, so a green build says nothing about a tuner. This table separates what a trial on hardware showed from what only the suites exercise.

| Subject | State |
|---|---|
| DVB-T and DVB-T2 on Windows x64 through TSDuck, with a Hauppauge WinTV-soloHD | Verified on 2026-12-10 with versions 0.5.4, 0.8.0 and 0.9.9, and on 2026-12-11 with 0.9.9-rc03: band scans, streams and their sharing, recording leases, the guide and teletext pages ([trials](docs/hardware-trials.md), [field trial](docs/f0-field-trial.md)); 0.9.9-rc04 on 2026-12-11: a band scan of 320 services, a stream, the guide and teletext pages; 1.1.0 and 1.1.3 on 2026-12-12: single carriers, the signal probe, the guide and a stream, and with 1.1.3 the stream of events; 1.1.4 on 2026-12-15: a full scan, stream, teletext, removal and replug |
| DVB-C on a cable | Not tried |
| Subtitles carried by teletext | Not tried; pages are served, cues are covered by the suites only |
| Terrestrial reception on macOS through qvnusbdvb, with a Hauppauge WinTV-soloHD | Verified on 2026-12-11 with 0.9.9-rc03 and qvnusbdvb 0.2.2, the stick plugged in directly: scans of single carriers, a stream of 310 s, the guide and teletext pages ([trials](docs/hardware-trials.md)); behind two USB 2 hubs the reception failed. With 0.9.9-rc04 on the same day, a scan of five carriers found 87 services, all with their programme maps, and a stream of 311 s had no continuity error. qvnusbdvb 0.3.2, the driver in the 1.1.3 packages, was tried alone on 2026-12-12: lock, a stream of five minutes, unplugging and plugging the stick back; with 1.1.4 on 2026-12-16: clean streams and 22 channel switches; with 1.1.5 the same day some locked carriers gave no service table in some scans ([trials](docs/hardware-trials.md#version-115-macos-2026-12-16-carriers-without-tables)) |
| Tuners on Linux | WinTV-soloHD under WSL with 1.1.3, `linux-x64` only: scan, probe, guide, stream, teletext and events; the Linux passport reader runs against scripted frontends |
| HDHomeRun devices | Suites only, against a scripted protocol peer |
| SAT>IP servers | Suites only, against a loopback RTSP, RTP and RTCP peer |
| Windows `LocalService` account and the systemd dynamic account | Not tried on hardware |
| Scans of chosen carriers, the components of a stream and the selection of them, the logo of a channel, the signal probe, the guide window with the running status, and the state and connection of a device | Verified with 1.1.0 on Windows with a Hauppauge WinTV-soloHD ([trials](docs/hardware-trials.md#version-110-windows)): 11 services found on one carrier and a carrier without signal reported as `tuner.no_signal`, a stream cut to video and audio with no continuity error, a logo set, read and removed, a probe that held the tuner and gave it back, windows of 22 and 35 events, and both twins of the stick listed |
| Plans with their titles and countries, search and opening by the identity of a service, the CRIDs of the guide, and the removal of a device | Suites only. The multiplexes of the trials carried no CRID. A removal was tried on 2026-12-15: Windows reads it within a second; Linux in WSL kept the tuner and the stream with 1.1.4 and closes the stream within a second with 1.1.5 ([trials](docs/hardware-trials.md#version-115-before-its-tag-linux-2026-12-15)) |
| Recorded transport stream (`--emulate`) | Replays a file; this is what the suites and the examples use without a tuner |

The trials claim nothing about other hardware. On Windows the BDA driver of the stick gives no calibrated signal strength or noise ratio, so a reading from it carries the lock alone; on macOS the hosted driver reports both, but no quality.

## Platforms

| Platform | Build and packages |
|---|---|
| Windows x64 | Builds, tests and packages with GCC 16.2 in MSYS2 UCRT64, with the TSDuck and SAT>IP bridges built by MSVC |
| Windows Arm64 | Not built; the `mingw-clang` preset targets clang in MSYS2 CLANGARM64, with no guarantee and no package |
| Linux x64 | Builds, tests and packages in the pinned Ubuntu 22.04 builder with GCC 16.2 |
| Linux arm64 | The same builder, started on an ARM host, builds, tests and packages for `linux-arm64`; built and tested in a container on an Apple silicon Mac, never tried with a tuner |
| macOS | Builds, tests and [packages](docs/macos-tsduck.md#the-payload) with AppleClang for Apple silicon, and for Intel under Rosetta on the same Mac; signed and notarized when an identity is given |

GCC 16.2 is the guaranteed compiler of the Windows x64 and Linux payloads. The macOS payload uses AppleClang, which the platform requires. Any other compiler is at the risk of the person who uses it.

## Quick start

### The daemon

```sh
qvntuner --data ./tuner-data
```

Started from a console, it scans the European VHF and UHF bands before it serves, and keeps the line-up in the data folder. A console start that finds a stored line-up serves it at once and scans in the background. As a service it serves first and scans afterwards; as a child of Quven it scans only when asked.

```sh
# one carrier only
qvntuner --carrier 546000000

# no tuner: receive from a recorded transport stream
qvntuner --emulate capture.ts

# start a scan from outside; the token comes from QVNTUNER_TOKEN
curl -X POST -H "Authorization: Bearer $QVNTUNER_TOKEN" http://127.0.0.1:5005/api/v1/scan
```

The main options follow; service installation, the configuration file and the rest are in [docs/host-configuration.md](docs/host-configuration.md).

| Option | Meaning | Default |
|---|---|---|
| `--backend <name>` | Source of reception: `tsduck` (local USB and PCIe tuners), `hdhomerun`, `satip` or `usbhost` | `tsduck` |
| `--device <name>` | Tuner to open; named as the host lists it. Without it, the `tsduck` backend takes the first tuner that receives the plan | the first tuner that receives the plan |
| `--carrier <spec>` | Carrier to receive, repeatable | European band plan |
| `--emulate <file.ts>` | Receive from a recorded stream | |
| `--plan <name>` | Band plan to scan: `europe`, `uk`, `france` or `usa` | `europe` |
| `--plan-file <file>` | Plan table that takes the place of the built-in one | |
| `--data <folder>` | Line-up, guide, logs and state | |
| `--listen <ipv4>` | Address of the HTTP servers | `127.0.0.1` |
| `--port`, `--api-port` | HDHomeRun port and HTTP interface port | 5004, 5005 |
| `--discovery` | Answer HDHomeRun discovery on every interface, whatever `--listen` says | off |
| `--satip` | Also serve SAT>IP | off |
| `--name <text>` | Friendly name the HDHomeRun frontend reports: one to 64 printable ASCII characters, no `"` and no `\` | `Quven tuner` |
| `--device-id <hex>` | HDHomeRun device identifier: eight hexadecimal digits, neither zero nor `FFFFFFFF`, the discovery wildcard | `10AB12CD` |
| `--guide-seconds <n>` | Seconds each carrier is listened to for its guide, from 0 to 600; 0 skips the reading before the device is served | 20 |
| `--version`, `--build-info`, `--check-runtime` | Alone on the command line: print the version; print `{"version","sourceCommit"}`; check that the runtime the build needs is present and print `runtime ready`, or exit 2 with the reason | |
| `--config <file>` | `key=value` file; the command line takes precedence | |
| `--verbose` | Trace and debug logging | off |

A carrier is a frequency in hertz (DVB-T, 8 MHz) or one of `t:<hz>:<bandwidth>`, `t2:<hz>:<bandwidth>[:<plp>]`, `c:<hz>:<symbols/s>`, `s:<hz>:<h|v|l|r>:<symbols/s>[:2]` and `a:<hz>`. The HDHomeRun frontend is specified in [docs/hdhomerun-frontend.md](docs/hdhomerun-frontend.md) and the HTTP interface in [docs/native-api.md](docs/native-api.md), with the HDHomeRun routes on port 5004 (`discover.json`, `lineup.json`, `lineup_status.json`, `/auto/v<channel>`) and the interface under `/api/v1/` on port 5005, XMLTV at `/api/v1/guide.xml` included.

Viewers of channels on the same multiplex share one tuner, and a recording lease has priority over a viewer. A stream that has delivered nothing for thirty seconds ends, so a silent carrier does not hold the tuner.

### The C++ interface

A session is opened from a catalog of backends and answers with `std::expected`; nothing is thrown across the interface.

```cpp
#include <iostream>

#include "qvntuner/catalog.hpp"
#include "qvntuner/qvntuner.hpp"

int main()
{
    qvntuner::Options options;
    options.data_folder = "tuner-data";
    const auto session = qvntuner::BackendCatalog().open(options);
    if (!session) {
        std::cerr << qvntuner::code_of(session.error()) << '\n';
        return 1;
    }
    for (const auto& channel : session->channels()) { std::cout << channel.number << ' ' << channel.name << '\n'; }
    return 0;
}
```

The program prints the line-up kept in the data folder; `Session::start_scan` fills it. A project that finds the installed package builds it with this `CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 3.31)
project(channels CXX)
set(CMAKE_CXX_STANDARD 23)
find_package(qvntuner CONFIG REQUIRED)
add_executable(channels main.cpp)
target_link_libraries(channels PRIVATE qvntuner::qvntuner)
```

Add `qvntuner::server` to serve a session over HTTP, with `COMPONENTS server` in `find_package`; a C program links `qvntuner::c_api` instead. The package finds `spdlog`, `nlohmann_json`, `httplib` and `unofficial-live555` with `find_package`, so the prefix that holds them must be on the search path, for example the `installed` folder of vcpkg given as `CMAKE_PREFIX_PATH`; on Linux the build links TSDuck, which `TSDUCK` in the environment names when it is not in a default place.

On Windows and macOS the default backend loads the TSDuck bridge from the folder of the program, and `BackendCatalog::open` answers `backend.unavailable` when it is not there. Copy the files that `qvntuner_BRIDGE_FILES` lists beside the program, and on Windows those of `qvntuner_RUNTIME_FILES` as well; the package sets both variables. Without a tuner, set `options.backend` to `"recording"` and `options.source` to a transport stream file, which needs no bridge; the package test opens its session that way.

[docs/sdk.md](docs/sdk.md) states what the headers promise, from the rules for threads and lifetimes to the guide as values. Each program of [examples](examples) is built with the library as `qvntuner-<name>`:

| Example | What it does |
|---|---|
| `channels` | Lists the line-up with the type, provider and streams of each service |
| `plans` | Lists the plans with their title, countries, systems and the longest a scan takes |
| `scan` | Scans a plan and lists the channels found |
| `chosen_carriers` | Scans the carriers named on the command line and lists the channels found |
| `find_channel` | Finds a channel by the identity of its service and opens it for a few seconds |
| `guide_window` | Lists the events of a channel in a window of up to fourteen days, with their CRIDs and running status |
| `logo` | Keeps an image as the logo of a service that has none, reads it back and removes it |
| `signal` | Prints what each tuner measures, once a second |
| `guide` | Writes the guide as XMLTV |
| `now_and_next` | Prints the event on the air and the next one of each channel |
| `guide_refresh` | Refreshes the guide on idle tuners and shows its progress |
| `stream_to_file` | Records a channel to a file for a number of seconds |

Each takes `--backend`, `--source` and `--data`.

### The C interface

`include/qvntuner/qvntuner.h` declares opaque handles and structures that begin with their size, every function returns a status, and the shared library `qvntuner` implements it. A program calls `qvn_abi_version` first and compares its major number with `QVN_ABI_MAJOR`. [examples/c/list_channels.c](examples/c/list_channels.c) opens a session, scans when asked and prints each channel with its components, and [examples/c/list_plans.c](examples/c/list_plans.c) lists the plans with the countries and systems of each; [docs/c-api.md](docs/c-api.md) states the contract and [docs/api-stability.md](docs/api-stability.md) the rules of change.

## Limits

The library leaves these out on purpose:

| Function | Why it is left out |
|---|---|
| Conditional access and descrambling | A scrambled service is listed and marked as scrambled. It is never decoded, because decoding needs a module and a subscription that the library does not drive. |
| Satellite dishes and DiSEqC | The library sends no DiSEqC commands and positions no dish, so a satellite carrier is received only where the tuner or the SAT>IP server does that itself. |
| Subtitles carried as DVB bitmaps | The subtitle streams of a service are listed with their pages, but only teletext subtitles are read into text, so the bitmaps are neither decoded nor served. |
| Pictures of programmes | The broadcast tables hold none and the library fetches nothing from the network, so a guide event has text and times only. |
| TLS | The HTTP servers speak plain HTTP because they are meant for the local machine or a trusted network, and a proxy in front of them gives the encryption. |
| Editing the channels | The line-up is what a scan found, with the numbers the library gave it. A program that renames, reorders or hides a channel does it on a list of its own. |
| Changing the settings of a running session | The options are read when a session opens, so a change needs a new session or a restart of the daemon. |
| Recording to a file | The library holds recording leases and delivers the transport packets, but it writes no file; the caller records, as `stream_to_file` does. |

## Documentation

| Page | Content |
|---|---|
| [docs/sdk.md](docs/sdk.md) | C++ interface: requirements, threads, lifetimes, errors |
| [docs/c-api.md](docs/c-api.md) | C interface: handles, statuses, building and linking |
| [docs/api-stability.md](docs/api-stability.md) | What may change in a minor version and what may not |
| [docs/native-api.md](docs/native-api.md) | The HTTP interface, version 1 |
| [docs/guide.md](docs/guide.md) | The tables the guide and the services are read from |
| [docs/host-configuration.md](docs/host-configuration.md) | Options, configuration file, services |
| [docs/satip.md](docs/satip.md) | The SAT>IP server and client |
| [docs/hardware-trials.md](docs/hardware-trials.md) | Trials on a real device and how to repeat them |
| [docs/macos-tsduck.md](docs/macos-tsduck.md) | TSDuck and the macOS payload |
| [docs/linux-build-prerequisites.md](docs/linux-build-prerequisites.md) | Linux toolchain and packages |

## Network access

The HTTP servers listen on the local machine only. `--listen 0.0.0.0` opens them to the network. `--discovery` answers on every interface whatever `--listen` says, including while the HTTP ports stay on loopback.

> [!WARNING]
> The stream port has no authentication. Open it only on a network you trust.

Diagnostics leave the machine only when `QVNTUNER_SENTRY_DSN` is set, and crash dumps are never uploaded.

## Building

TSDuck and LIVE555 are built first with MSVC behind C interfaces on Windows, from a Visual Studio developer prompt with `VCPKG_ROOT` set:

```powershell
cmake --preset msvc
cmake --build --preset msvc --target qvn_tsduck_bridge qvn_satip_bridge
```

Then configure GCC in MSYS2 UCRT64 (the `gcc` preset), or clang in MSYS2 CLANGARM64 for Arm64 (the `mingw-clang` preset), with `QVN_TSDUCK_BRIDGE_DIR` and `QVN_SATIP_BRIDGE_DIR` pointing at those outputs. `QVN_SENTRY=ON` with `QVN_SENTRY_PREFIX` adds diagnostics. On macOS, TSDuck is built first with AppleClang behind the same C interface; see [docs/macos-tsduck.md](docs/macos-tsduck.md). On Linux see [docs/linux-build-prerequisites.md](docs/linux-build-prerequisites.md); the kernel headers of the build must be 5.15 or later.

The options `QVN_C_ABI` (the shared library of the C interface) and `QVN_EXAMPLES` (the C++ examples) are on by default. Windows and Linux packages are built against the [signal quality fork of TSDuck](https://github.com/quventv/tsduck) at a pinned revision, and LIVE555 is pinned in `third-party/live555` and checked by digest.

The scripts in `cmake/ci` build, test and assemble a package with a SHA-256 manifest from a clean checkout of one revision, and publish nothing:

| Script | Where it runs |
|---|---|
| `build-windows.ps1 -Environment <UCRT64\|CLANGARM64>` | A Visual Studio developer environment with MSYS2; `CLANG64` takes the clang path on an x64 machine |
| `build-linux-docker.sh <platform> <work> <revision>` | The pinned Ubuntu 22.04 builder, for `linux/amd64` or `linux/arm64` |
| `build-macos.sh` | A Mac |

The workflow `Native on hosted runners` (Actions, Run workflow) builds and tests one revision on the GitHub hosted runners for linux-x64, linux-arm64, win-x64, win-arm64, osx-x64 and osx-arm64, and the `builder` choice runs the pinned Linux builder image. It publishes nothing; the macOS jobs also run the kernel suite of the driver, whose device cases take seconds and can fail on a loaded runner.

The sanitizers run through the `gcc-asan`, `gcc-tsan`, `asan` and `tsan` presets, and the fuzz harnesses through `msvc-fuzz`. One SAT>IP case joins a multicast group: it carries the CTest label `multicast`, which the Windows and macOS builders leave out with `-LE '^multicast$'` so that no test opens the firewall of a developer machine, and the Linux builder runs it in its container.

## Source layout

```text
src/domain        carriers, services and tuner types, contracts
src/application   scanning, multiplex sharing, guide
src/adapters      tsduck, bda, hdhomerun, satip, usbhost, packetinput
src/delivery      HDHomeRun, HTTP interface, SAT>IP description and discovery
src/session       the session behind the C++ interface
src/server        the server behind it
src/cabi          the C interface
src/host          options, configuration, service and logging
include/qvntuner  the public headers
tests             unit, contract, architecture, packaging and fuzz tests
```

A test refuses an include that crosses the layers against their direction.

## Licence

Apache License 2.0, see `LICENSE` and `NOTICE`. Third-party software in a build is listed in [THIRD_PARTY.md](THIRD_PARTY.md), and changes in [CHANGELOG.md](CHANGELOG.md).

Quven Technologies S.R.L., info@quven.tv
