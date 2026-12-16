# Hardware trials

The test suites run on synthetic streams and scripted bridges, so they pass on a machine with no tuner. This page records what was tried on a real one, and the steps to repeat it. A row is a fact about one device on one day; it claims nothing about other hardware.

## Devices tried

| Device | System | Driver path | Version | Date |
|---|---|---|---|---|
| Hauppauge WinTV-soloHD (USB `2040:8268`) | Windows 11 x64 | TSDuck on DirectShow BDA | 0.5.4 with the fixes of 0.5.5 | 2026-12-10 |
| Hauppauge WinTV-soloHD (USB `2040:8268`) | Windows 11 x64 | TSDuck on DirectShow BDA | 0.8.0 | 2026-12-10 |
| Hauppauge WinTV-soloHD (USB `2040:8268`) | Windows 11 x64 | TSDuck on DirectShow BDA | 0.9.9 | 2026-12-10 |
| Hauppauge WinTV-soloHD (USB `2040:8268`) | Windows 11 x64 | TSDuck on DirectShow BDA | 0.9.9-rc03 | 2026-12-11 |
| Hauppauge WinTV-soloHD (USB `2040:8268`) | macOS | qvnusbdvb 0.2.2, the Linux driver of the stick hosted over libusb | 0.9.9-rc03 | 2026-12-11 |
| Hauppauge WinTV-soloHD (USB `2040:8268`) | macOS | qvnusbdvb 0.2.2, the Linux driver of the stick hosted over libusb | 0.9.9-rc04 | 2026-12-11 |
| Hauppauge WinTV-soloHD (USB `2040:8268`) | Windows 11 x64 | TSDuck on DirectShow BDA | 0.9.9-rc04 | 2026-12-11 |
| Hauppauge WinTV-soloHD (USB `2040:8268`) | Windows 11 x64 | TSDuck on DirectShow BDA | 1.1.0 | 2026-12-12 |
| Hauppauge WinTV-soloHD (USB `2040:8268`) | Windows 11 x64 | TSDuck on DirectShow BDA | 1.1.3 | 2026-12-12 |
| Hauppauge WinTV-soloHD (USB `2040:8268`) | Ubuntu in WSL | TSDuck on the Linux DVB interface | 1.1.3 | 2026-12-12 |
| Hauppauge WinTV-soloHD (USB `2040:8268`) | Windows 11 x64 | TSDuck on DirectShow BDA | 1.1.4 | 2026-12-15 |
| Hauppauge WinTV-soloHD (USB `2040:8268`) | Ubuntu in WSL | TSDuck on the Linux DVB interface | 1.1.5 before its tag | 2026-12-15 |
| Hauppauge WinTV-soloHD (USB `2040:8268`) | macOS, Apple silicon | qvnusbdvb 0.3.2 | 1.1.4 | 2026-12-16 |
| Hauppauge WinTV-soloHD (USB `2040:8268`) | macOS, Apple silicon | qvnusbdvb 0.3.3 | 1.1.5 | 2026-12-16 |

The trials of 0.9.9-rc03 on 2026-12-11 ran its code under the version number 1.0.0, which was withdrawn before its release.

The stick shows two tuner filters, one for DVB-C and one for DVB-T and DVB-T2. The trials used the terrestrial one, first on the small antenna supplied with the stick and then on a wall socket of a roof antenna; each row says which.

## Results

| Trial | Result |
|---|---|
| Inventory | Both filters listed with their systems and USB identifiers, in about 60 ms |
| Band scan, 36 groups of the European plan, supplied antenna | 298 services on 13 carriers, one of them DVB-T2, in 8 min 23 s; 10 min 53 s while a silent carrier still closed the device |
| Band scan, same plan, roof antenna | 314 services, one carrier discovered from a network table, in 8 min 27 s |
| One viewer, 20 s | 73,010 whole packets, no continuity error |
| One viewer, 30 s, with three inventory calls meanwhile | 116,609 whole packets, no continuity error, lock kept |
| Two viewers of one multiplex | Both streams whole, no continuity error |
| Third viewer on another multiplex | Refused with 503 and `X-HDHomeRun-Error: 805` |
| Scan asked while a viewer watches | Refused with 409 |
| Change of multiplex right after a viewer leaves | Stream whole, no continuity error |
| Recording lease | Taken, streamed and released; a viewer on another multiplex refused meanwhile |
| DVB-T2 channel, 15 s | Opened and locked |
| Guide after the scan | 3,221 programmes on 298 channels, 2,794 with a description |
| Another program holding the tuner, on 0.5.4 | Every carrier refused as `tuner.busy` for the whole band; stopping at the first refusal is proved by the suite, not yet on the device |

On Windows the BDA driver gives no calibrated strength or signal-to-noise ratio for this stick, so a reading carries the lock alone. On macOS the hosted driver reports the strength and the signal-to-noise ratio, and no quality.

### Version 0.8.0

| Trial | Result |
|---|---|
| Band scan | 37 carriers and 314 to 320 services in about 600 s |
| Guide after the scan | 1,364 to 1,909 programmes, long descriptions of up to 927 characters, with age ratings and genres |
| `GET /api/v1/channels/<number>`, `GET /api/v1/guide/now`, `GET /api/v1/guide/clock` | Answered with the services, the events on the air and the clock comparison |
| Refresh of the guide with the token | `POST` answered 202, a second start 409, `DELETE` 204 and the outcome `interrupted`; without the token 401 |
| Restart | 1,317 of the 1,364 events came back from `guide.json`; the other 47 had ended |
| Teletext of channel 1 | 162 to 163 pages in 20 s, page 100 served with its rows and attributes |
| Passports of the two filters | Driver "Hauppauge Computer Works" 5.2025.1120.43324 and tuner group 1 for both |
| Log | No error during the trials |

Not tried on this version: DVB-C on a cable, the subtitles of the teletext, and a tuner on macOS or on Linux.

### Version 0.9.9, Windows

| Trial | Result |
|---|---|
| Band scan, European plan | 269 services on 12 carriers, with the names and channel numbers of the reference scan; the 46 missing were all at 498 MHz, which had no signal |
| One channel, 52.7 minutes | No continuity error |
| Guide, teletext page 100, a busy tuner and a tuning stopped while under way | Checked |

### Version 0.9.9-rc03, Windows

| Trial | Result |
|---|---|
| Opening with TSDuck `tsp` | Opened |
| Start without `--device` | The DVB-T filter was chosen, with the warning that the first tuner does not receive what the plan asks for |
| Scan of five carriers: 522, 546, 562, 586 and 594 MHz | 91 services, 24, 11, 11, 32 and 13 per carrier, as in the reference scan |
| `/health` | No `logFailures` |
| `--device` naming the DVB-C filter with a terrestrial plan | The warning with the systems of both sides, then "no carrier was tried", status 1 |
| Rai 1, 300 s | 209.7 MB, 5.9 Mbit/s, no continuity error |
| Guide | 11 channels with the event on the air and 10 with the next one |
| Teletext page 100 | 12,921 bytes, HTTP 200 |

### Version 0.9.9-rc03, macOS

| Trial | Result |
|---|---|
| Probe, serve and host | Started; one Si2168 tuner listed with DVB-T, DVB-T2 and DVB-C; passport read |
| Stick behind two USB 2 hubs | Reception unusable: the lock fell every second and the stream closed after 42.8 s; the cause was the hubs |
| Stick plugged in directly, 546 MHz, 60 s, driver alone | Lock kept, 148.9 MB, no packet discarded, signal-to-noise ratio 24 to 27 dB |
| Rai 1 through the host, 310 s | 232 MB, about 4,000 packets a second, 948 continuity errors (0.077 percent) |
| Scans of single carriers through the host | 546 MHz 11 services, 586 MHz 32, 658 MHz 44; 626 MHz never locked on this input; 682 MHz ended as `tuner.no_signal`, while the driver alone locked it |
| Guide | 80 events in 20.6 s on 546 MHz; 541 events in 20.6 s with a new data folder |
| Programme maps | 9 scans of 10 at 546 MHz ended with every service and no programme map: the scan closed at the first decoding that held the service tables. 0.9.9-rc04 waits for the maps: with that correction a debug host under AddressSanitizer mapped the 11 channels in 5 scans of 5, and the packages of 0.9.9-rc04 mapped every service in 4 scans of 4 |
| Teletext, 546 MHz, after a scan with every programme map | 10 channels of 11 with a teletext component, Rai 3 without; on Rai 1 the index after 1.8 s, 120 pages after about 20 s and 171 after about 60 s; page 100 answered HTTP 200 with 25 rows of 40 cells |
| Accented letters of teletext | Correct on pages 101, 102, 103 and 120, such as "Legalità" |

### Version 0.9.9-rc04, macOS

The arm64 package built from `ae95a0a`, whose host and driver are those of 0.9.9-rc04 as published from `c4d263e` (the two revisions differ only in tests and in the changelog), with qvnusbdvb 0.2.2, the small antenna supplied with the stick, and the stick plugged in directly.

| Trial | Result |
|---|---|
| Scan of five carriers | 87 services in 44 s, every one with its programme map, and 33 teletext components: 546 MHz 11 services, 586 MHz 32 and 658 MHz 44, each carrier in 1 to 2 s; 626 and 682 MHz did not lock with this antenna |
| Rai 1, 311 s | 221 MB, no continuity error, no transport error indicator; locked in 30 readings of 30, strength -59 to -62 dBm, signal-to-noise ratio 31.5 to 33.75 dB |
| Teletext | 151 pages after about 20 s; page 100 with 25 rows of 40 cells; accented letters correct on page 101 |
| `GET /api/v1/devices` | Vendor `2040` and product `8268`, and no serial number |

### Version 0.9.9-rc04, Windows

The package published from `c4d263e`, the small antenna supplied with the stick, the stick plugged in directly, and the host listening on `127.0.0.1`. During the trial another process of the machine, a qvntuner host started by a development media server, held the same tuner open; the lock that came and went at 498 MHz may come from it as well as from the antenna.

| Trial | Result |
|---|---|
| Scan with `--plan europe` | 37 carriers tried, 320 services on 14 carriers in 8 min 18 s |
| Against the reference scan on the roof antenna | 13 carriers with the same counts; 666 MHz with 5 more services; 269 services comparable, with no difference of name or of channel number |
| 498 MHz | Weak and intermittent on this antenna: 46 services without a name, as the carrier gave no service table within the wait. From 1.0.0 such a carrier is skipped with a warning |
| `GET /api/v1/devices` | No serial number and no path |
| Guide | 25 channels with the event on the air and 26 with the next one; accented letters correct; clock 3 s apart |
| Teletext of Rai 1 | Page 100 and 17 pages; 20 accented Italian letters correct on pages 252 and 253 |
| Rai 1, 300 s | 235.1 MB, 6.6 Mbit/s, no continuity error on 11 PIDs; locked in 5 readings of 5 |

### Version 1.1.0, Windows

The package built from the integration branch with the UCRT64 compiler, the small antenna supplied with the stick, the host started as the child of a script on `127.0.0.1`, and a scan of the 546 MHz carrier and one that carries no signal.

| Trial | Result |
|---|---|
| `GET /api/v1/devices` | Both twins listed with `state` `ready` and `connection` `usb`; vendor and product `2040` and `8268`; no serial and no path |
| Scan of chosen carriers | `origin` `carriers`; 11 services on 546 MHz, none on 554 MHz, `tuner.no_signal` reported for it; the carrier 602 MHz named by the network table was added |
| `GET /api/v1/channels/1` | Each component with its codec and language: one video, four audio, teletext, subtitles |
| Stream with `?components=video,audio` | 9.3 MB in 8 s; the subtitle and teletext PIDs left out; the table of programmes rewritten; no continuity error |
| Refused components | 400 for a repeated kind, a repeated language and an unknown word |
| Logo | PUT answered 200 with a version; GET with the same entity tag; DELETE 204 |
| Probe | `POST /signal/probe` 202; the tuner `probing`; the measure `probe: true`, quality 100 per cent; stopped, the tuner `free` |
| Guide window | 22 and 35 events for the channel; `runningStatus` `running` for the event on the air; no CRID on this multiplex; 400 `guide.invalid_window` for a window reversed or over 14 days |
| Teletext | Page 100 served after 8 s of waiting |
| `GET /api/v1/tuners` | `device` null on the first run, as the directory of devices had not been listed; corrected by listing it at the first question |

Not proven on this run: the stream of `GET /api/v1/events` during a scan (the capture of the trial carried no token), the removal of the stick, a viewer with two components of one kind, and DVB-C. After a host was ended by force during a tune the driver kept the process in a terminating state and the stick refused every later tune with `tuner.busy` until the device was restarted: let the host end with its parent, and do not end it by force in the middle of a tune.

### Version 1.1.3, Windows

The package built from the revision tagged `v1.1.3`, the host started as the child of a script on `127.0.0.1`.

| Trial | Result |
|---|---|
| Signal probe | Locked, quality 100 per cent; stopped, the tuner `free` |
| Guide refresh and window | 682 events; 31 in the window of one channel, with the running status; no CRID on this multiplex |
| Refused requests | 400 for a reversed window, a window of 15 days and three bad choices of components |
| Teletext page 100 | Served |
| Stream of one channel | 9.5 MB, no continuity error |
| Stream of `GET /api/v1/events` | Read with the token, 455 lines |
| Log | One warning: the first tuner does not receive what the plan asks for, and the other filter does |

## Linux, 1.1.3

The first trials on a tuner under Linux ran on Ubuntu inside WSL, with the stick attached through `usbipd`. A host without `--device` received nothing on any earlier version, and 1.1.3 corrects it.

| Step | Result |
|---|---|
| Before the correction, with `--device /dev/dvb/adapter0` | 11 services on 546 MHz, the second carrier of the network failed; probe locked at -60 dBm, carrier to noise 31.5 dB; 661 guide events; 44,024 packets in 10 s, none out of sync, with 37 continuity errors over the whole viewing, through `usbip` |
| Version 1.1.3 without `--device` | 11 services on 546 MHz, the second carrier failed again; 672 guide events; 40,762 packets, none out of sync; teletext page 100 and the stream of events read; no warning |

The WSL kernel carries no driver for this stick. Build `em28xx`, `si2168`, `si2157` and their media dependencies from the source of the running WSL kernel and load them all from that build, since module versions do not mix with the ones of the distribution. The demodulator firmware must sit in a folder the kernel sees, such as one under `/mnt/wsl` named in `/sys/module/firmware_class/parameters/path`; `/lib/firmware` of the distribution is not read. Check the lock with `dvbv5-zap` before starting the host.

## Version 1.1.4, 2026-12-15

| Trial | Result |
|---|---|
| Windows, scan on air | 37 frequencies in 554 s, 299 services; stream, teletext pages 100 and 777 of Rai 1 and Rai 2 |
| Teletext from a line-up saved before programme maps were kept | `teletext.absent` on Rai 1 and Rai 2 although both carry teletext. Corrected in master: the map is read from the stream (Rai 1 page 100 on PID 601, Rai 2 on PID 602, `teletext/100` answers 200). The decoder is right: page 100 carries the English national option bits, pages 101, 777 and 778 the Italian ones, and the field reports the header bits only |
| Removal under Windows | `removed` within a second, stream ended after 8 s, playing again 7 s after the replug |
| Removal under Linux (WSL, `usbipd detach`) | The tuner stayed `locked`, the stream closed after 32 s, the reader stayed blocked in `read` on `dvr0`, about 85 frontend descriptors were open and the process did not stop |

Causes of the Linux result, corrected in 1.1.5 and retried below: every listing left one frontend open per tuner, and the kernel does not finish removing a DVB device while one is open (`ListedTuners`); the receive timeout of TSDuck was a timer to the process, which a blocked `read` need not receive (a probe of twelve idle threads interrupted the read in none of ten trials with a process timer and in all ten with a timer to the reading thread), and the fork now aims it at the reading thread. `tuner.gone` replaces `tuner.failed` when a channel is opened on a removed tuner.

## Version 1.1.5 before its tag, Linux, 2026-12-15

Ubuntu in WSL, WinTV-soloHD, a `linux-x64` payload built from master, Rai 1 on air, host started without `--device`, `usbipd detach` while the channel plays.

| Trial | Result |
|---|---|
| Stream and teletext | 8.4 Mb/s, teletext page 100 on PID 601 |
| Detach | `tuner.gone` on `dvr0` and the stream closed within one second of the detach (32 s before); `devices` read `removed` one second later; the descriptors of `dvr0`, `demux0` and `frontend0` fell from one each to zero and no thread stayed in the driver (about 85 descriptors and a blocked reader before) |
| Opening a channel with the stick away, first payload | 503 `tuner.failed`, `unknown tuner ":0"`, and `devices` read `error` after the replug: TSDuck's text was not in the failure table, and a failure noted while the device was away outlived its return. Corrected: 503 `tuner.gone`, and a returning device is listed `ready` |
| Opening a channel with the stick away, corrected payload | 503 `tuner.gone` twice, `devices` `removed` until the replug |
| Replug | The kernel enumerated the stick again; the device read `ready` at 44 s, the channel reopened with 200 and the first bytes after 1.3 s, locked to the end |
| Stop | SIGTERM ended the process in 0.2 s with code 0; a host with `--child` follows its parent and outlives the closing of its standard input |

One `GET /devices` answered 503 `tuner.failed` once, at the instant of the detach: the listing is refused whole when a tuner cannot be opened while it is being removed, since a partial list would show the present devices as removed. The next read, a second later, answered 200 `removed`. macOS: the suite of the tag `v1.1.5` passed on arm64 and on x64 under Rosetta (2400 cases, one skipped for lack of the address 127.0.0.2).

## Version 1.1.4, macOS, 2026-12-16

Apple silicon, qvnusbdvb 0.3.2 started with `--firmware`; without the demodulator firmware a scan finds nothing.

| Trial | Result |
|---|---|
| Rai 1, host read and server dumps of 60 s | 286,512 to 367,329 packets, no transport error indicator, no continuity error, no invalid sync; also under six busy loops |
| 22 channel switches between two multiplexes | All locked, 3.3 to 5.2 s to the picture; 8 s under a very loaded machine |
| Lock reported right after a retune, 20 switches | No lock of the previous carrier; first lock after 439 to 631 ms |
| One earlier server dump | 22,782 packets, 49 percent flagged; not seen again, cause not established |

## Version 1.1.5, macOS, 2026-12-16: carriers without tables

Apple silicon, qvnusbdvb 0.3.3, repeated scans of one antenna. A locked carrier whose packets gave no service table within the window was reported as `tuner.no_signal`; 1.2.0 reports it as `tuner.no_service_table` and has not been tried on a tuner.

| Carrier | Services across the scans |
|---|---|
| 674 MHz | 19 in four scans; none in two, with 8.8 MB read |
| 658 MHz | none in three of three |
| 666 MHz | none or 5 |
| 682 MHz | never locked |

Why the tables do not arrive is not established: marginal reception or the reading of the tables.

## Measuring the scan window

The gathering window of a carrier scan through the HDHomeRun or SAT>IP tuner is four seconds, and ends earlier when every service found has its programme map. `tools/measure-scan-window.ps1` runs one scan on a scratch data folder and reads the debug line each carrier writes: what ended the gathering (`mapped`, `window` or `bytes`), its duration, the services decoded and those with their programme map, and the time of the first services and of the last change. The report gives the median, 90th and 99th percentile and the maximum of each time, the carriers whose services last changed in the last quarter of the window, and the carriers that ended by the window with a service lacking its programme map, which are the ones a longer window could complete.

```
./tools/measure-scan-window.ps1 -Executable <qvntuner> -Device "<device name>" -Plan <plan> -Token <token>
```

`-Log` alone reads a log a run already wrote. Run it on the antenna and the place whose carriers are in question, with every other program that uses the tuner closed.

## Repeating a trial

Close every program that uses the tuner, the vendor's application and its tray service included. Then start the host on a scratch data folder, so the stored line-up of an installation is left alone:

```
qvntuner --device "<device name>" --data <scratch folder> --port 5104 --api-port 5105 --no-discovery --verbose
```

`GET /api/v1/devices` on the API port lists the device names, and `GET /api/v1/scan` follows the scan. A stream is `GET /auto/v<number>` on the HDHomeRun port; TSDuck's `tsp -I file <capture> -P continuity -O drop` counts the continuity errors of a capture. Unplugging the device during a scan, a stream and a recording stays a manual step, and so does suspending the machine.

A lock that does not come on the stick hosted over libusb (macOS) is traced with the driver apart from the host: build qvnusbdvb with `-DQVN_DRIVER_DEBUG=ON`, run `qvnusbdvb serve --socket <path> --log debug` (its `tuning <hz> Hz` and `tuner state:` lines, with the debug lines of the drivers, show when the tune was asked and when the state changed), and start the host with `--backend usbhost --device <path> --verbose` on the same socket.

No capture of a broadcast belongs in the repository. Keep captures in a folder outside it and remove them when the trial ends.
