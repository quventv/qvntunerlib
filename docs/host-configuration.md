# Running the daemon

```sh
qvntuner [options]
qvntuner --config qvntuner.conf
```

## Options

| Option | Meaning | Default |
|---|---|---|
| `--backend <name>` | `tsduck` (local tuners), `hdhomerun`, `satip` or `usbhost` (the macOS driver socket) | `tsduck` |
| `--device <name>` | `tsduck`: a tuner by its listed name, or `:<n>` for the n-th from 0. `hdhomerun`: device id or address. `satip`: server. `usbhost`: socket path. Required for the last three | First tuner that receives the plan |
| `--plan <name>` | `europe` (VHF 5-12, UHF 21-48), `uk` or `france` (UHF 21-48), `usa` (ATSC 2-36) | `europe` |
| `--plan-file <file>` | Your own plan table | |
| `--carrier <spec>` | Scan these [carriers](#carriers) only, repeatable | |
| `--emulate <file.ts>` | Read a recording instead of a tuner | |
| `--data <folder>` | Keep the line-up, guide, logos and logs | |
| `--rescan` | Scan at startup even with a stored line-up, for example after changing the plan or the carriers | off |
| `--listen <ipv4>` | HTTP address | `127.0.0.1` |
| `--port`, `--api-port` | HDHomeRun port, API port | 5004, 5005 |
| `--discovery` | Answer HDHomeRun discovery on every interface | off |
| `--name <text>` | Name shown to HDHomeRun clients: 1 to 64 printable ASCII characters, no quote or backslash | `Quven tuner` |
| `--device-id <hex>` | Eight hex digits, not all `0` or all `F` | `10AB12CD` |
| `--guide-seconds <n>` | Guide reading per carrier, at start and in a [refresh](native-api.md#routes), 0 to 600. 0 skips the reads at start | 20 |
| `--lock-wait-ms <n>` | Time to wait for a lock, or for a lost signal to return, 1 to 60000 | 8000 |
| `--device-quirks <file>` | Delivery systems some devices list but cannot tune | |
| `--satip`, `--satip-port`, `--satip-description-port` | SAT>IP server | off, 8554, 8555 |
| `--verbose` | Trace and debug logs | off |
| `--version`, `--build-info`, `--check-runtime` | Print and exit | |

`--no-discovery`, `--no-satip`, `--no-verbose` and `--no-rescan` turn a setting off again.

## Configuration file

`--config <file>` reads `key=value` lines, the keys being option names without `--`. `#` starts a comment, and `carrier` may repeat. The command line wins. Up to 64 KiB.

```ini
carrier=546000000
listen=127.0.0.1
port=5004
discovery=false
```

Secrets stay in the environment, in `QVNTUNER_TOKEN` (16 characters or more) and `QVNTUNER_SENTRY_DSN`.

## Carriers

| Spec | System |
|---|---|
| `<hz>` | DVB-T, 8 MHz |
| `t:<hz>[:<bandwidth>]` | DVB-T |
| `t2:<hz>[:<bandwidth>[:<plp>]]` | DVB-T2 |
| `c:<hz>:<symbols/s>` | DVB-C |
| `s:<hz>:<h\|v\|l\|r>:<symbols/s>[:2]` | DVB-S, `:2` for DVB-S2 |
| `a:<hz>` | ATSC |

The bandwidth is in hertz, 8000000 by default, 5 to 8 MHz; 1712000 and 10000000 exist in DVB-T2 only. `--plan` cannot be combined with `--carrier` or `--emulate`, and `--emulate` also excludes `--carrier` and `--backend`.

A plan file replaces the built-in table, so name a plan with `--plan` unless the file defines `europe`. Each line holds one plan, written `name kind first/width*channels ...`, with the centre of the first channel, the width in hertz and the count. `name` is lowercase letters, digits and hyphens; `kind` is `terrestrial`, `atsc` or `cable`. Cable plans add `symbols=a,b`, the likeliest first. `title=Words_with_underscores` and `countries=IT,SM` describe a plan in `GET /scan/plans`:

```
cable-eu cable 114000000/8000000*94 symbols=6900000,6875000 title=Cable countries=IT
```

Each line of a quirk file describes one device as `<vendor>:<product> without <system> ...`, with four hex digits each and systems such as `DVB-T2` or `DVB-C`:

```
2040:8268 without DVB-C
```

## Startup

| Started as | With a stored line-up | Without |
|---|---|---|
| Console | Serves it, scans only when asked | Scans, then serves |
| Service | Serves it, scans only when asked | Serves, then scans |
| `--child` | Serves it, never scans on its own | Serves an empty line-up |

A console start that finds no channel exits with status 1. A scan that finds nothing keeps the previous line-up. After the first run the guide comes from `guide.json`, the viewers and `POST /guide/refresh`; an empty stored guide starts one refresh, unless `--guide-seconds` is 0. A stored line-up is renewed by `POST /scan`, which needs the token, or by starting with `--rescan`.

## macOS

Start the [qvnusbdvb](https://github.com/quventv/qvnusbdvblib) driver, then point the daemon at its socket:

```sh
qvnusbdvb serve --socket /tmp/qvn.sock --firmware <folder>
qvntuner --backend usbhost --device /tmp/qvn.sock --data ./tuner-data
```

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

Installing registers the service to start at boot and does not start it now. A `--data` given here must equal `data=` in the configuration file.

| System | Behaviour |
|---|---|
| Windows | Runs as `NT AUTHORITY\LocalService`, which must read the configuration and write the data folder. Installing needs elevation |
| Linux | systemd unit with `DynamicUser` and group `video`, data in `/var/lib/qvntuner` (`--user` for other folders). Installing needs root. Secrets in `<config>.env`, mode `0600` |
| macOS | Not supported |

## Exit status

| Status | Meaning |
|---|---|
| 0 | Stopped on request |
| 1 | The HTTP servers could not start, or a console start found no channel |
| 2 | Invalid configuration, unknown backend or one that could not be opened, missing token for `--child`, or no listed tuner receives the plan |
| 3 | The parent of `--child` is gone or not the real parent |

## Data folder

| File | Content |
|---|---|
| `lineup.json` | Channels and their streams |
| `guide.json` | Upcoming events, saved every minute |
| `logos/` | One image for each channel that has a logo |
| `qvntuner.log` | Rotated at 5 MiB, three archives |

A file that cannot be read is kept aside with the suffix `.rejected`.

## Logs and telemetry

Logs go to standard error. A repeated line is written at most five times a minute. A tuner that is unplugged or plugged in is logged when the list of devices is next read, by a client or by an open `/events` stream; the daemon does not read it by itself, which would compete with a viewer for the device. With `QVNTUNER_SENTRY_DSN` set, info lines, warnings and errors are sent to Sentry as fixed messages with their source location, without paths, names or tokens. No crash dumps are uploaded.

## Troubleshooting

| Symptom | Check |
|---|---|
| `tuner.busy` | Another program holds the tuner, often the vendor application or its tray service |
| Windows: every tune fails after a forced kill | Restart the device. Let the daemon stop normally |
| Two USB 2 hubs: the lock drops | Plug the tuner in directly |
| macOS: no lock | Build [qvnusbdvb](https://github.com/quventv/qvnusbdvblib) with `-DQVN_DRIVER_DEBUG=ON`, run it with `--log debug` |
