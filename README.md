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

- [Get started](#get-started)
- [HTTP examples](#http-examples)
- [C++ library](#c-library)
- [Platforms and hardware](#platforms-and-hardware)
- [Documentation](#documentation)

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

## Get started

### 1. Build

No binaries are published, so build a package from a clone:

```sh
git clone https://github.com/quventv/qvntunerlib
cd qvntunerlib
```

| System | Command | Package |
|---|---|---|
| Linux (Docker) | `bash cmake/ci/build-linux-docker.sh linux/amd64 /tmp/qvn "$(git rev-parse HEAD)"` | `/tmp/qvn/payloads/<revision>` |
| macOS | `bash cmake/ci/build-macos.sh "$(git rev-parse HEAD)" ~/qvn-work` | `~/qvn-work/payload` |
| Windows (Visual Studio prompt, MSYS2) | `./cmake/ci/build-windows.ps1 -SourceCommit (git rev-parse HEAD) -WorkRoot C:\qvn-work -Output C:\qvn-package` | `C:\qvn-package` |

The first Linux run compiles GCC and takes hours. See [building](docs/building.md) for the requirements and for local builds.

### 2. Run

Set a token of 16 characters or more to allow changes, then start the daemon from the package folder:

```sh
export QVNTUNER_TOKEN=change-me-0123456789   # PowerShell: $env:QVNTUNER_TOKEN = "change-me-0123456789"
./qvntuner --data ./tuner-data
```

The first run scans the European bands, reads the guide and starts serving:

```text
[info] The line-up holds 3 channels.
[info] The guide holds 6 events.
[info] server.native: The native interface listens on port 5005.
[info] server.hdhomerun: The HDHomeRun frontend listens on port 5004.
```

Later runs serve the stored channels at once. They scan again when a client asks, or when the daemon is started with `--rescan`.

The channels in the examples come from a test recording with three made-up services (`--emulate`).

On Linux the user needs access to `/dev/dvb`, usually through the `video` group. On macOS start the USB driver first, with its [firmware](https://github.com/quventv/qvnusbdvblib#get-started), and the daemon in a second terminal:

```sh
./qvnusbdvb serve --socket /tmp/qvn.sock --firmware <folder>
./qvntuner --backend usbhost --device /tmp/qvn.sock --data ./tuner-data   # second terminal
```

```text
serving Silicon Labs Si2168 on /tmp/qvn.sock
```

### 3. Watch

Add the device at `http://127.0.0.1:5004` to a client that accepts HDHomeRun tuners, or open a channel such as `http://127.0.0.1:5004/auto/v1` in a media player.

## HTTP examples

The channels, as an HDHomeRun device lists them:

```sh
curl http://127.0.0.1:5004/lineup.json
```

```json
[
  {"GuideNumber":"1","GuideName":"News HD","VideoCodec":"H264","AudioCodec":"MPEG","HD":1,
   "URL":"http://127.0.0.1:5004/auto/v1"},
  {"GuideNumber":"2","GuideName":"Nature","VideoCodec":"H264","AudioCodec":"MPEG",
   "URL":"http://127.0.0.1:5004/auto/v2"},
  {"GuideNumber":"3","GuideName":"Jazz Radio","AudioCodec":"MPEG",
   "URL":"http://127.0.0.1:5004/auto/v3"}
]
```

One channel with its streams:

```sh
curl http://127.0.0.1:5005/api/v1/channels/1
```

```json
{"number":1,"name":"News HD","originalNetwork":1,"transportStream":1,"service":101,"kind":"television",
 "provider":"Demo","scrambled":false,"highDefinition":true,"logo":null,"serviceType":25,
 "components":[{"pid":257,"kind":"video","codec":"h264"},
  {"pid":258,"kind":"audio","codec":"mpeg","language":"eng","purpose":"unspecified"},
  {"pid":259,"kind":"teletext","language":"eng","purpose":"initial","page":100}]}
```

The guide in XMLTV:

```sh
curl http://127.0.0.1:5005/api/v1/guide.xml
```

```xml
<tv generator-info-name="qvntuner">
  <channel id="1">
    <display-name>News HD</display-name>
  </channel>
  ...
  <programme start="20261216130000 +0000" stop="20261216140000 +0000" channel="1">
    <title>Evening News</title>
    <desc>Demo programme.</desc>
    <category>News/Current affairs</category>
  </programme>
  ...
</tv>
```

A new scan, which needs the token:

```sh
curl -X POST -H "Authorization: Bearer $QVNTUNER_TOKEN" http://127.0.0.1:5005/api/v1/scan
```

```json
{"running":true,"asked":0,"total":1,"services":0,"outcome":"completed",
 "resumedFrom":null,"issues":[],"band":[{"frequency":474000000,"channels":null}],
 "preview":[],"generation":2,"origin":"configured","plan":null}
```

Without it the answer is `401` with `{"code":"token.invalid"}`. The [HTTP API](docs/native-api.md) page lists every route.

## Daemon options

| Option | Default |
|---|---|
| `--backend tsduck\|hdhomerun\|satip\|usbhost` | `tsduck` |
| `--device <name>` | First tuner that receives the plan |
| `--plan europe\|uk\|france\|usa` | `europe` |
| `--carrier <spec>`, repeatable | The plan |
| `--data <folder>` | Nothing is kept |
| `--rescan` | Off; scans at startup even with a stored line-up |
| `--listen <ipv4>` | `127.0.0.1` |
| `--port`, `--api-port` | 5004, 5005 |
| `--discovery`, `--satip` | Off |
| `--emulate <file.ts>` | Off; plays a recording in place of a tuner |

[Running the daemon](docs/host-configuration.md) covers the options, the configuration file and how to install the service.

## C++ library

A session is opened from a catalog of backends. Errors come back as `std::expected`, and no exception crosses the interface. This program prints the line-up stored in `tuner-data`; `Session::start_scan` fills it.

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
    for (const auto& channel : session->channels()) {
        std::cout << channel.number << ' ' << channel.name << '\n';
    }
    return 0;
}
```

```cmake
cmake_minimum_required(VERSION 3.31)
project(channels CXX)
set(CMAKE_CXX_STANDARD 23)
find_package(qvntuner CONFIG REQUIRED)
add_executable(channels main.cpp)
target_link_libraries(channels PRIVATE qvntuner::qvntuner)
```

Install the SDK from a build with `cmake --install <build> --prefix <folder>`, then:

```sh
cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH="<folder>;<dependencies>"
cmake --build build
./build/channels
```

```text
1 News HD
2 Nature
3 Jazz Radio
```

On Windows and macOS the [TSDuck bridge](docs/sdk.md#install-and-link) goes beside the program.

The C interface is [`qvntuner.h`](include/qvntuner/qvntuner.h), implemented by the shared library `qvntuner`. Each program in [examples](examples) shows one feature. The [library guide](docs/sdk.md) has the details.

## Platforms and hardware

| Platform | Local tuners | Compiler |
|---|---|---|
| Windows x64 | BDA drivers | GCC 16.2 (MSYS2 UCRT64), MSVC for the TSDuck and SAT>IP bridges |
| Linux x64 and arm64 | Linux DVB drivers | GCC 16.2, glibc 2.35 or later |
| macOS 14 or later | USB tuners through qvnusbdvb | AppleClang |
| Windows arm64 | Unsupported | |

Tested with a Hauppauge WinTV-soloHD (USB `2040:8268`):

| System | Verified on air |
|---|---|
| Windows x64 | DVB-T: scan, streams, guide, teletext, unplug and replug. DVB-T2: one carrier scanned and opened |
| Linux x64 (WSL) | DVB-T: scan, stream, guide, teletext, unplug and replug |
| macOS, Apple silicon | DVB-T: scan, stream, guide, teletext. Unplug and replug with the driver alone |

DVB-C, DVB-S, ATSC, DVB-T2 pipe selection, two tuners at once, Linux arm64, Intel Macs, teletext subtitle cues, the Windows service and the systemd accounts have not been tried on hardware. HDHomeRun and SAT>IP devices have only been tested against simulators.

On Windows this stick reports the lock only; on macOS also strength and noise ratio. A carrier can lock and still deliver corrupted packets, with no service table. A scan reports it as `tuner.no_service_table`, as seen in a macOS trial.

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

Apache License 2.0 ([LICENSE](LICENSE), [NOTICE](NOTICE)). Third-party components are listed in [THIRD_PARTY.md](THIRD_PARTY.md). Quven Technologies S.R.L., info@quven.tv.
