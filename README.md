# qvntuner

[![Version](https://img.shields.io/github/v/tag/quventv/qvntunerlib?label=version)](https://github.com/quventv/qvntunerlib/tags)
[![Licence: Apache-2.0](https://img.shields.io/badge/licence-Apache--2.0-blue)](LICENSE)

qvntuner serves the TV tuners of a computer over the network. It answers as an HDHomeRun device, publishes the programme guide it reads from the broadcast as XMLTV and has an HTTP interface for scanning, signal readings and recording leases. [Quven](https://quven.tv) runs it for live television, and other software that reads HDHomeRun devices can use it too.

The program is written in C++26. The repository is `qvntunerlib` and the binary is `qvntuner`.

## Usage

```sh
qvntuner --data ./tuner-data
```

On first start it scans the European VHF and UHF bands and keeps the line-up in the data directory.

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
| `--device <name>` | Device to open | |
| `--carrier <spec>` | Carrier to receive, repeatable (see below) | European band plan |
| `--emulate <file.ts>` | Receive from a recorded stream | |
| `--data <folder>` | Line-up, logs and state | |
| `--listen <ipv4>` | Address of the HTTP servers | `127.0.0.1` |
| `--port`, `--api-port` | HDHomeRun port and HTTP interface port | 5004, 5005 |
| `--discovery` | Answer HDHomeRun discovery on the network | off |
| `--satip` | Also serve SAT>IP (`--satip-port`, `--satip-description-port`) | off; 8554, 8555 |
| `--lock-wait-ms <n>` | Time allowed for a tuner to lock | 8000 |
| `--config <file>` | `key=value` file; the command line takes precedence | |
| `--verbose` | Trace and debug logging | off |

Service installation and the remaining options are described in [docs/host-configuration.md](docs/host-configuration.md).

A carrier is a frequency in hertz (DVB-T, 8 MHz) or one of `t:<hz>:<bandwidth>`, `t2:<hz>:<bandwidth>[:<plp>]`, `c:<hz>:<symbols/s>`, `s:<hz>:<h|v|l|r>:<symbols/s>[:2]` and `a:<hz>`.

## Endpoints

| URL | Content |
|---|---|
| `http://127.0.0.1:5004/discover.json` | HDHomeRun device description |
| `http://127.0.0.1:5004/lineup.json` | Channel line-up |
| `http://127.0.0.1:5004/auto/v<channel>` | Transport stream of a channel |
| `http://127.0.0.1:5005/api/v1/guide.xml` | XMLTV guide |
| `http://127.0.0.1:5005/api/v1/` | Health, devices, scan, signal and recording leases |

The HTTP interface is specified in [docs/native-api.md](docs/native-api.md).

Viewers of channels on the same multiplex share one tuner, and a recording lease has priority over a viewer.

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
| Linux x64 | Process tests pass; no release package yet |
| macOS, Linux arm64 | Builds and tests only; reception not verified |

The Windows `LocalService` account and the systemd dynamic account have not been tried on physical hardware.

## Building

The reference compiler is GCC 16. On Windows, TSDuck and LIVE555 are built first with MSVC behind C interfaces, from a Visual Studio developer prompt with `VCPKG_ROOT` set:

```powershell
cmake --preset msvc
cmake --build --preset msvc --target qvn_tsduck_bridge qvn_satip_bridge
```

Then configure GCC in MSYS2 UCRT64 with `QVN_TSDUCK_BRIDGE_DIR` and `QVN_SATIP_BRIDGE_DIR` pointing at those outputs. `QVN_SENTRY=ON` with `QVN_SENTRY_PREFIX` adds diagnostics.

For Linux see [docs/linux-build-prerequisites.md](docs/linux-build-prerequisites.md).

Windows packages use the [signal quality fork of TSDuck](https://github.com/quventv/tsduck), built by `cmake/ci/windows-dependencies.ps1`. LIVE555 is pinned in `third-party/live555` and checked by digest. The scripts in `cmake/ci` assemble a package with a SHA-256 manifest. The workflows are started by hand and publish nothing.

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
