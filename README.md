# qvntuner

qvntuner turns a TV tuner connected to a computer into a network tuner. It scans the broadcast bands, serves the channels in the way an HDHomeRun device does and publishes the programme guide it reads from the air as XMLTV. [Quven](https://quven.tv) uses it for live television from a USB tuner, and other software that reads HDHomeRun devices can use it as well.

It is written in C++26. This repository is called `qvntunerlib`, and the program it builds is `qvntuner`.

## Quick start

```sh
qvntuner --data ./tuner-data
```

On first start the process scans the European VHF and UHF bands and keeps the line-up in the data directory. A single carrier can be given with `--carrier 546000000`, and `--emulate <file.ts>` receives from a recorded transport stream when no tuner is at hand.

| Address | Serves |
|---|---|
| `127.0.0.1:5004` | Channels, as an HDHomeRun device |
| `http://127.0.0.1:5005/api/v1/guide.xml` | The XMLTV guide |
| `http://127.0.0.1:5005/api/v1/` | Scanning and device information, described in [the native interface](docs/native-api.md) |

## Network access

The process listens on the local machine only. `--listen 0.0.0.0` opens it to the network, and discovery is enabled separately. The stream port has no authentication, so it belongs on a network you trust. Starting a scan requires a token supplied through the environment.

## Running it as a service

qvntuner runs from a console, as a child process of Quven, or as a service under the Windows Service Control Manager and under systemd. The [host configuration](docs/host-configuration.md) page covers the configuration file, the service commands and the data directory.

Diagnostics are sent outside the machine only when a Sentry DSN is configured. Crash dumps are never uploaded.

## Platforms

| Platform | State |
|---|---|
| Windows x64 | Reception and guide proved with a Hauppauge WinTV-soloHD on DVB-T, see the [field trial](docs/f0-field-trial.md) |
| Linux x64 | Process tests pass; no release package has been published yet |
| macOS and Linux arm64 | Build and test only; reception is not proved |

Access under the Windows `LocalService` account and under the systemd dynamic account has not been tried on physical hardware.

## Building

GCC 16 is the reference compiler. On Windows, TSDuck and LIVE555 are built with MSVC behind C interfaces, from a Visual Studio developer prompt with `VCPKG_ROOT` set:

```powershell
cmake --preset msvc
cmake --build --preset msvc --target qvn_tsduck_bridge qvn_satip_bridge
```

Then configure GCC in MSYS2 UCRT64 with `QVN_TSDUCK_BRIDGE_DIR` and `QVN_SATIP_BRIDGE_DIR` pointing at those outputs. `QVN_SENTRY=ON` with `QVN_SENTRY_PREFIX` adds diagnostics. For Linux, see the [prerequisites](docs/linux-build-prerequisites.md).

Windows release packages use the [signal quality fork of TSDuck](https://github.com/quventv/tsduck), built by `cmake/ci/windows-dependencies.ps1`. The LIVE555 sources are pinned in `third-party/live555` and checked by their digest. The scripts in `cmake/ci` assemble a package with a SHA-256 manifest. The workflows are started by hand and publish nothing.

## Licence

Apache License 2.0, see `LICENSE` and `NOTICE`. The [third-party notices](THIRD_PARTY.md) list the other software contained in a build. Changes are recorded in the [changelog](CHANGELOG.md).

Developed by Quven Technologies S.R.L. Write to info@quven.tv.
