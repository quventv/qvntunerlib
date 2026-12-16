<p><img src="docs/assets/header.svg" alt="Television test card of qvntuner" width="100%"></p>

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

A C++ library, a C interface and a daemon for digital television tuners, on the computer or on the network. The daemon `qvntuner` answers as an HDHomeRun device and serves a guide in XMLTV plus an HTTP API.

## Features

| Area | Support |
|---|---|
| Tuners | Local USB and PCIe through TSDuck, HDHomeRun, SAT>IP, and USB sticks on macOS through [qvnusbdvb](https://github.com/quventv/qvnusbdvblib) |
| Scan | Band plans (`europe`, `uk`, `france`, `usa`), your own plan file or chosen carriers |
| Streams | Viewers of one multiplex share a tuner. Each viewer can pick video, audio language, subtitles or teletext |
| Recording | Leases that outrank viewers. Your program writes the file |
| Guide | Broadcast EPG as XMLTV and JSON, with series and episode ids |
| Teletext | Pages and subtitle cues |
| Signal | Lock and, where the driver reports them, strength and noise ratio. A probe mode helps to aim an antenna |
| Events | Server-sent events over HTTP, callbacks in C++ and C |

## Platforms

| Platform | Local tuners | Compiler |
|---|---|---|
| Windows x64 | BDA drivers | GCC 16.2 (MSYS2 UCRT64), MSVC for the TSDuck and SAT>IP bridges |
| Linux x64 and arm64 | Linux DVB drivers | GCC 16.2, glibc 2.35 or later |
| macOS 14 or later | USB tuners through qvnusbdvb | AppleClang |
| Windows arm64 | No package. The `mingw-clang` preset is unsupported | |

## Tested hardware

Hauppauge WinTV-soloHD (USB `2040:8268`):

| System | Verified on air |
|---|---|
| Windows x64 | DVB-T: scan, streams, guide, teletext, unplug and replug. DVB-T2: one carrier scanned and opened |
| Linux x64 (WSL) | DVB-T: scan, stream, guide, teletext, unplug and replug |
| macOS, Apple silicon | DVB-T: scan, stream, guide, teletext. Unplug and replug with the driver alone |

Not tried on hardware: DVB-C, DVB-S, ATSC, DVB-T2 pipe selection, two tuners at once, Linux arm64, Intel Macs, HDHomeRun and SAT>IP devices (simulated only), teletext subtitle cues, the Windows service and systemd accounts.

On Windows this stick reports the lock only; on macOS also strength and noise ratio. A carrier can lock and still deliver corrupted packets, with no service table. A scan reports it as `tuner.no_service_table`, as seen in a macOS trial.

## Quick start

```sh
export QVNTUNER_TOKEN=<16 or more characters>
qvntuner --data ./tuner-data
```

The first run scans the European bands, then serves:

| Address | Content |
|---|---|
| `http://127.0.0.1:5004/lineup.json` | Channels, as an HDHomeRun device lists them |
| `http://127.0.0.1:5004/auto/v<number>` | A channel as `video/mp2t` |
| `http://127.0.0.1:5005/api/v1/lineup` | Channels with their details |
| `http://127.0.0.1:5005/api/v1/guide.xml` | XMLTV guide |

Changes to the device need the token:

```sh
curl -X POST -H "Authorization: Bearer $QVNTUNER_TOKEN" http://127.0.0.1:5005/api/v1/scan
```

| Option | Default |
|---|---|
| `--backend tsduck\|hdhomerun\|satip\|usbhost` | `tsduck` |
| `--device <name>` | First tuner that receives the plan |
| `--plan europe\|uk\|france\|usa` | `europe` |
| `--carrier <spec>`, repeatable | The plan |
| `--data <folder>` | Nothing is kept |
| `--listen <ipv4>` | `127.0.0.1` |
| `--port`, `--api-port` | 5004, 5005 |
| `--discovery`, `--satip` | Off |
| `--emulate <file.ts>` | |

All options, the configuration file and service installation: [running the daemon](docs/host-configuration.md).

## Library

A session is opened from a catalog of backends. Errors come back as `std::expected`, and no exception crosses the interface.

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

This prints the line-up stored in `tuner-data`. `Session::start_scan` fills it.

```cmake
cmake_minimum_required(VERSION 3.31)
project(channels CXX)
set(CMAKE_CXX_STANDARD 23)
find_package(qvntuner CONFIG REQUIRED)
add_executable(channels main.cpp)
target_link_libraries(channels PRIVATE qvntuner::qvntuner)
```

The C interface is [`qvntuner.h`](include/qvntuner/qvntuner.h), implemented by the shared library `qvntuner`. Each program in [examples](examples) shows one feature. Details: [library guide](docs/sdk.md).

## Limits

- No conditional access. Scrambled services are listed and never decoded.
- No DiSEqC.
- DVB bitmap subtitles are listed but not decoded.
- Plain HTTP without TLS, for the local machine or a trusted network.
- No recording to file and no channel editing.

## Network and privacy

The servers listen on `127.0.0.1`. `--listen 0.0.0.0` opens them to the network, and `--discovery` answers on every interface.

> [!WARNING]
> Streams have no authentication. Expose them only on a network you trust.

Diagnostics leave the machine only when `QVNTUNER_SENTRY_DSN` is set.

## Documentation

| Page | Content |
|---|---|
| [HTTP API](docs/native-api.md) | Routes, HDHomeRun and SAT>IP frontends |
| [Running the daemon](docs/host-configuration.md) | Options, configuration, services, data folder |
| [Library guide](docs/sdk.md) | C++ and C interfaces |
| [API stability](docs/api-stability.md) | Versioning and error codes |
| [Building](docs/building.md) | Toolchains, packages, tests |
| [Changelog](CHANGELOG.md) | Releases |

## Licence

Apache License 2.0 ([LICENSE](LICENSE), [NOTICE](NOTICE)). Third-party components: [THIRD_PARTY.md](THIRD_PARTY.md). Quven Technologies S.R.L., info@quven.tv.
