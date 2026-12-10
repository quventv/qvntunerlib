<p align="center"><img src="docs/assets/header.svg" alt="Television test card of qvntuner" width="100%"></p>

# qvntuner

[![Version](https://img.shields.io/badge/dynamic/regex?url=https%3A%2F%2Fraw.githubusercontent.com%2Fquventv%2Fqvntunerlib%2Fmaster%2FCMakeLists.txt&search=qvntuner%20VERSION%20(%5B0-9.%5D%2B)&replace=%241&label=version)](CHANGELOG.md)
[![Licence](https://img.shields.io/github/license/quventv/qvntunerlib?label=licence)](LICENSE)
![C++26](https://img.shields.io/badge/C%2B%2B-26-00599C?logo=cplusplus&logoColor=white)
![GCC 16](https://img.shields.io/badge/GCC-16-A42E2B?logo=gnu&logoColor=white)
![CMake 3.31+](https://img.shields.io/badge/CMake-3.31%2B-064F8C?logo=cmake&logoColor=white)
![Windows, Linux and macOS](https://img.shields.io/badge/platform-Windows%20%7C%20Linux%20%7C%20macOS-555555)
![HDHomeRun compatible](https://img.shields.io/badge/HDHomeRun-compatible-e8540e)
![XMLTV guide](https://img.shields.io/badge/guide-XMLTV-555555)
![Last commit](https://img.shields.io/github/last-commit/quventv/qvntunerlib)

qvntuner serves the TV tuners of a computer over the network. It answers as an HDHomeRun device, publishes the programme guide it reads from the broadcast as XMLTV and has an HTTP interface for scanning, signal readings and recording leases. [Quven](https://quven.tv) runs it for live television, and other software that reads HDHomeRun devices can use it too.

The program is written in C++26. The repository is `qvntunerlib` and the binary is `qvntuner`.

## Usage

```sh
qvntuner --data ./tuner-data
```

Started from a console, it scans the European VHF and UHF bands every time before serving, and keeps the line-up in the data
directory. As a service it serves first and scans afterwards; as a child of Quven it scans only when asked.

```sh
# one carrier only
qvntuner --carrier 546000000

# no tuner: receive from a recorded transport stream
qvntuner --emulate capture.ts

# start a scan from outside; the token comes from QVNTUNER_TOKEN
curl -X POST -H "Authorization: Bearer $QVNTUNER_TOKEN" http://127.0.0.1:5005/api/v1/scan
```

### Options

| Option | Meaning | Default |
|---|---|---|
| `--backend <name>` | Source of reception: `tsduck` (local USB and PCIe tuners), `hdhomerun`, `satip` or `usbhost` | `tsduck` |
| `--device <name>` | Device to open | `:0` |
| `--carrier <spec>` | Carrier to receive, repeatable (see below) | European band plan |
| `--emulate <file.ts>` | Receive from a recorded stream | |
| `--plan <name>` | Band plan to scan: `europe`, `uk`, `france` or `usa` | `europe` |
| `--plan-file <file>` | Plan table that takes the place of the built-in one | |
| `--device-quirks <file>` | Table of devices and the delivery systems they cannot tune, kept out of their passport | |
| `--data <folder>` | Line-up, logs and state | |
| `--listen <ipv4>` | Address of the HTTP servers | `127.0.0.1` |
| `--port`, `--api-port` | HDHomeRun port and HTTP interface port | 5004, 5005 |
| `--discovery` | Answer HDHomeRun discovery on the network | off |
| `--satip` | Also serve SAT>IP (`--satip-port`, `--satip-description-port`) | off; 8554, 8555 |
| `--guide-seconds <n>` | Time spent reading the guide on a carrier | 20 |
| `--name <text>` | Name announced to clients | `Quven tuner` |
| `--lock-wait-ms <n>` | Time allowed for a tuner to lock, and for a reception to recover its signal | 8000 |
| `--config <file>` | `key=value` file; the command line takes precedence | |
| `--verbose` | Trace and debug logging | off |

Service installation and the remaining options are described in [docs/host-configuration.md](docs/host-configuration.md).

A carrier is a frequency in hertz (DVB-T, 8 MHz) or one of `t:<hz>:<bandwidth>`, `t2:<hz>:<bandwidth>[:<plp>]`, `c:<hz>:<symbols/s>`, `s:<hz>:<h|v|l|r>:<symbols/s>[:2]` and `a:<hz>`.

## Endpoints

| URL | Content |
|---|---|
| `http://127.0.0.1:5004/discover.json` | HDHomeRun device description |
| `http://127.0.0.1:5004/lineup.json` | Channel line-up |
| `http://127.0.0.1:5004/lineup_status.json` | Progress of a running scan |
| `http://127.0.0.1:5004/auto/v<channel>` | Transport stream of a channel |
| `http://127.0.0.1:5005/api/v1/guide.xml` | XMLTV guide |
| `http://127.0.0.1:5005/api/v1/` | Health, line-up, devices, scan, signal and recording leases |

The HTTP interface is specified in [docs/native-api.md](docs/native-api.md).

Viewers of channels on the same multiplex share one tuner, and a recording lease has priority over a viewer. A stream that has delivered nothing for thirty seconds ends, so a carrier that went silent does not hold the tuner. Trials on a real device are recorded in [docs/hardware-trials.md](docs/hardware-trials.md).

## Network access

The process listens on the local machine only. `--listen 0.0.0.0` opens it to the network.

> [!WARNING]
> The stream port has no authentication. Open it only on a network you trust.

Diagnostics leave the machine only when `QVNTUNER_SENTRY_DSN` is set, and crash dumps are never uploaded.

## Running as a service

qvntuner runs from a console, as a child process of Quven, or as a service under the Windows Service Control Manager or systemd. See [docs/host-configuration.md](docs/host-configuration.md).

## Platforms

| Platform | State |
|---|---|
| Windows x64 | Reception and guide verified on DVB-T with a Hauppauge WinTV-soloHD ([field trial](docs/f0-field-trial.md)) |
| Windows Arm64 | Not a guaranteed payload. The code builds with clang in MSYS2 CLANGARM64 and MSVC for ARM64, but no job builds or tests it and reception is not verified |
| Linux x64 | Builds, tests and packages in the pinned Ubuntu 22.04 builder; reception not verified |
| macOS | Builds, tests and [packages](docs/macos-tsduck.md#the-payload) for Apple silicon, and for Intel under Rosetta on the same Mac, signed and notarized when an identity is given; reception verified through [qvnusbdvb](https://github.com/quventv/qvnusbdvblib) on a WinTV-soloHD with Apple silicon |
| Linux arm64 | Builds, tests and packages in the pinned Ubuntu 22.04 builder, natively on an ARM host or under emulation; reception not verified |

The Windows `LocalService` account and the systemd dynamic account have not been tried on physical hardware.

## Building

The payloads of Windows x64 and Linux are guaranteed only when built with GCC 16.2; the macOS payload is built with AppleClang. Any other compiler, clang for Windows on Arm among them, is at the risk of the person who uses it. On Windows, TSDuck and LIVE555 are built first with MSVC behind C interfaces, from a Visual Studio developer prompt with `VCPKG_ROOT` set:

```powershell
cmake --preset msvc
cmake --build --preset msvc --target qvn_tsduck_bridge qvn_satip_bridge
```

Then configure GCC in MSYS2 UCRT64 (the `gcc` preset), or clang in MSYS2 CLANGARM64 for Arm64 (the `mingw-clang` preset, which reads the libraries of MSYS2 rather than vcpkg), with `QVN_TSDUCK_BRIDGE_DIR` and `QVN_SATIP_BRIDGE_DIR` pointing at those outputs. `QVN_SENTRY=ON` with `QVN_SENTRY_PREFIX` adds diagnostics.

On macOS, TSDuck is built first with AppleClang behind the same C interface; see [docs/macos-tsduck.md](docs/macos-tsduck.md).

For Linux see [docs/linux-build-prerequisites.md](docs/linux-build-prerequisites.md); the kernel headers of the build must be 5.15 or later.

Windows and Linux packages are built against the [signal quality fork of TSDuck](https://github.com/quventv/tsduck) at a pinned revision. LIVE555 is pinned in `third-party/live555` and checked by digest. The scripts in `cmake/ci` build, test and assemble a package with a SHA-256 manifest from a clean checkout of one revision: `build-windows.ps1 -Environment <UCRT64|CLANGARM64>` in a Visual Studio developer environment for the same machine with MSYS2, keeping its work between runs (`CLANG64` takes the clang path on an x64 machine); `build-linux-docker.sh <platform> <work> <revision>` in the pinned Ubuntu 22.04 builder for `linux/amd64` or `linux/arm64`, with vcpkg and its caches kept in `QVN_BUILD_CACHE` when it is set; `build-macos.sh` on a Mac. The workflows call the same scripts and publish nothing: `native-ci.yml` builds, tests and packages the guaranteed Windows and Linux identifiers on every push to `master` and every pull request, and `native-manual.yml` adds the Linux arm64 distribution compiler, macOS, the sanitizers, the fuzz harnesses and CodeQL every Monday, on every version tag and on request.

## Source layout

```text
src/domain        carriers, services and tuner types
src/application   scanning, multiplex sharing, guide
src/adapters      tsduck, bda, hdhomerun, satip, usbhost, packetinput
src/delivery      HDHomeRun, HTTP interface and SAT>IP servers
src/host          options, configuration, service and logging
tests             unit, contract, packaging and fuzz tests
```

## Licence

Apache License 2.0, see `LICENSE` and `NOTICE`. Third-party software in a build is listed in [THIRD_PARTY.md](THIRD_PARTY.md), and changes in [CHANGELOG.md](CHANGELOG.md).

Quven Technologies S.R.L., info@quven.tv
