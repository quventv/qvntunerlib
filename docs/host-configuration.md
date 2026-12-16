# Running the daemon

```sh
qvntuner [options]
qvntuner --config qvntuner.conf
```

## Options

| Option | Meaning | Default |
|---|---|---|
| `--backend <name>` | `tsduck` (local tuners), `hdhomerun`, `satip` or `usbhost` (the macOS driver socket) | `tsduck` |
| `--device <name>` | Tuner as listed. Twins of one model add `:<n>`. `satip` takes a server, `usbhost` a socket | First tuner that receives the plan |
| `--plan <name>` | `europe` (VHF 5-12, UHF 21-48), `uk` or `france` (UHF 21-48), `usa` (ATSC 2-36) | `europe` |
| `--plan-file <file>` | Your own plan table | |
| `--carrier <spec>` | Scan these [carriers](#carriers) only, repeatable | |
| `--emulate <file.ts>` | Read a recording instead of a tuner | |
| `--data <folder>` | Keep the line-up, guide, logos and logs | |
| `--listen <ipv4>` | HTTP address | `127.0.0.1` |
| `--port`, `--api-port` | HDHomeRun port, API port | 5004, 5005 |
| `--discovery` | Answer HDHomeRun discovery on every interface | off |
| `--name <text>` | Name shown to HDHomeRun clients: 1 to 64 printable ASCII characters, no quote or backslash | `Quven tuner` |
| `--device-id <hex>` | Eight hex digits | `10AB12CD` |
| `--guide-seconds <n>` | Guide reading per carrier at start, 0 to 600 | 20 |
| `--lock-wait-ms <n>` | Time to wait for a lock, or for a lost signal to return, 1 to 60000 | 8000 |
| `--device-quirks <file>` | Delivery systems some devices list but cannot tune | |
| `--satip`, `--satip-port`, `--satip-description-port` | SAT>IP server | off, 8554, 8555 |
| `--verbose` | Trace and debug logs | off |
| `--version`, `--build-info`, `--check-runtime` | Print and exit | |

`--no-discovery`, `--no-satip` and `--no-verbose` turn a setting off again.

## Configuration file

`--config <file>` reads `key=value` lines, the keys being option names without `--`. `#` starts a comment, and `carrier` may repeat. The command line wins. Up to 64 KiB.

```ini
carrier=546000000
listen=127.0.0.1
port=5004
discovery=false
```

Secrets stay in the environment: `QVNTUNER_TOKEN` (16 characters or more) and `QVNTUNER_SENTRY_DSN`.

## Carriers

| Spec | System |
|---|---|
| `<hz>` | DVB-T, 8 MHz |
| `t:<hz>:<bandwidth>` | DVB-T |
| `t2:<hz>:<bandwidth>[:<plp>]` | DVB-T2 |
| `c:<hz>:<symbols/s>` | DVB-C |
| `s:<hz>:<h\|v\|l\|r>:<symbols/s>[:2]` | DVB-S, `:2` for DVB-S2 |
| `a:<hz>` | ATSC |

`t:` takes 5 to 8 MHz; 1.712 and 10 MHz exist in DVB-T2 only. `--plan` cannot be combined with `--carrier` or `--emulate`.

A plan file replaces the built-in table. One plan per line: `name kind first/width*channels ...` with the centre of the first channel, the width in hertz and the count; `kind` is `terrestrial`, `atsc` or `cable`. Cable plans add `symbols=a,b`, the likeliest first:

```
cable-eu cable 114000000/8000000*94 symbols=6900000,6875000
```

A quirk file has one device per line: `<vendor>:<product> without <system> ...`.

## Startup

| Started as | With a stored line-up | Without |
|---|---|---|
| Console | Serves at once, scans in the background | Scans, then serves |
| Service | Serves, then scans | Serves, then scans |
| `--child` | Serves it, never scans on its own | Serves an empty line-up |

A console start that finds no channel exits with status 1. A scan that finds nothing keeps the previous line-up. After the first run the guide comes from `guide.json`, the viewers and `POST /guide/refresh`; an empty stored guide starts one refresh after the first scan.

## Child process

`qvntuner --child <parent-pid> [options]` is meant to be run by another program. It needs `QVNTUNER_TOKEN`, listens on two free loopback ports and prints one line on standard output once ready:

```json
{"ready":true,"api":1,"devicePort":50001,"apiPort":50002}
```

It stops when the parent ends, or on `SIGINT`, `SIGTERM` or `CTRL_BREAK`.

## Service

```sh
qvntuner --install-service --config <absolute file> [--data <absolute folder>] [--user]
qvntuner --remove-service [--user]
```

Installing registers the service without starting it.

| System | Behaviour |
|---|---|
| Windows | Runs as `NT AUTHORITY\LocalService`, which must read the configuration and write the data folder. Installing needs elevation |
| Linux | systemd unit with `DynamicUser` and group `video`, data in `/var/lib/qvntuner` (`--user` for other folders). Installing needs root. Secrets in `<config>.env`, mode `0600` |
| macOS | Not supported |

## Exit status

| Status | Meaning |
|---|---|
| 0 | Stopped on request |
| 1 | Reception or HTTP could not start |
| 2 | Invalid configuration, unknown backend, missing token for `--child`, or no tuner receives the plan |
| 3 | The parent of `--child` is gone or not the real parent |

## Data folder

| File | Content |
|---|---|
| `lineup.json` | Channels and their streams |
| `guide.json` | Upcoming events, saved every minute |
| `qvntuner.log` | Rotated at 5 MiB, three archives |

A file that cannot be read is kept aside with the suffix `.rejected`.

## Logs and telemetry

Logs go to standard error. A repeated line is written at most five times a minute. With `QVNTUNER_SENTRY_DSN` set, warnings and errors are sent to Sentry as fixed messages with their source location, without paths, names or tokens. No crash dumps are uploaded.

## Troubleshooting

| Symptom | Check |
|---|---|
| `tuner.busy` | Another program holds the tuner, often the vendor application or its tray service |
| Windows: every tune fails after a forced kill | Restart the device. Let the daemon stop normally |
| Two USB 2 hubs: the lock drops | Plug the tuner in directly |
| macOS: no lock | Build [qvnusbdvb](https://github.com/quventv/qvnusbdvblib) with `-DQVN_DRIVER_DEBUG=ON`, run it with `--log debug` |
