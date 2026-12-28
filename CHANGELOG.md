# Changelog

Versions follow Semantic Versioning. The HTTP API keeps its own version.

## [Unreleased]

## [1.3.3] - 2026-12-28

### Fixed
- The guide no longer keeps a schedule that the broadcaster has withdrawn. Some broadcasters move their programmes by announcing them again under new event identifiers, and say nothing about the old ones. Those stayed in the guide until their end time, and one hour of a channel could list the same programme several times, a few minutes apart. An event that has not been announced for two minutes is now removed when a newer one on the same service covers at least half of its time.

## [1.3.2] - 2026-12-20

### Fixed
- The time tables are no longer read from packets the demodulator flagged as errors. The time and date table has no checksum, so weak reception could report a local clock that was off by decades.

## [1.3.1] - 2026-12-17

### Changed
- macOS packages carry qvnusbdvb 0.3.5.

### Fixed
- On Windows the log keeps the code of a failed TSDuck stream when the receiver adds its own text, and takes its level from it. Every such failure was logged as `bridge.foreign_diagnostic` at error level, a momentary loss of signal included.
- A tuner that is unplugged is reported as `tuner.gone` for TSDuck's `No tuner device` on Windows and for a missing device node on Linux. Both were `tuner.failed` and logged as errors.
- The host no longer logs an error when the tuner is held or absent as the session opens, when no tuner receives the plan or when a scan finds no channel. A held tuner is logged as information, the rest as warnings.
- SAT>IP, TSDuck, the HTTP servers and discovery now put the cause of a failure in the log. A thread that cannot start is a warning.
- On Windows the log warns of the frames SAT>IP dropped. The SAT>IP bridge interface is 1.2.
- A fault while a session opens reaches the log function given to the C interface.
- Sentry groups reception failures by their code instead of putting them all under one.
- Recording and events requests sent without the token are warnings.
- The SSDP announcement warns when it cannot open its search port and when it stops on a fault.
- `qvntuner.h` now agrees with the C++ headers on the guide refresh status and the clock comparison, and lists `QVN_STATUS_TUNER_GONE` among the results of `qvn_session_open_channel`.

## [1.3.0] - 2026-12-17

### Added
- `--rescan`, which scans at startup even with a stored line-up.
- Log lines for every scan (start, carriers that fail, outcome) and for recording leases (taken, refused, released, expired).
- Log lines for connected and disconnected tuners (when the device list is read), device listing failures, reception starts, the teletext PID search, scans that fail after packets arrived and each XMLTV guide that is built. With `QVNTUNER_SENTRY_DSN` set, info lines go to Sentry logs along with warnings.

### Changed
- A daemon with a stored line-up no longer scans when it starts, since the scan kept its tuner busy for minutes. `POST /scan` or `--rescan` renews the line-up.
- The TSDuck bridge interface is 2.8. 1.2.0 added a status to it without raising the number.
- When the daemon passes over the first tuner for one that receives the plan, it logs the choice as information instead of a warning.
- macOS packages carry qvnusbdvb 0.3.4.

### Fixed
- A viewer or a recording cut off for reading too slowly is logged as a warning, at the latest when its connection closes. Until now the stream ended without a line.
- The USB bridge no longer warns about bytes discarded before a stream connection is open, which every channel change produced.
- An event broadcast without a title is written to XMLTV under the name of its channel, or its number if it has no name, since XMLTV requires a `title`.
- The XMLTV description of an event keeps its short text when there is an extended one. Text split across the two is joined again, and a space lost between two words comes back if the rest of the guide contains those words. An event whose description is only punctuation gets no `desc`.
- `--guide-seconds 0` now also stops the guide refresh that an empty guide started on its own, which held the tuner.
- Teletext text and mosaics sent in black are drawn in black. They kept the previous colour, so black on a new background could not be read.
- On Linux a carrier without a signal is reported as `tuner.no_signal`. It was `tuner.failed`, logged as an error for every empty frequency of a scan.

## [1.2.0] - 2026-12-16

### Added
- `tuner.no_service_table` among the issues of `GET /scan`, for a carrier whose packets arrived without a service table. `Error::no_service_table` and status 41 are defined (C interface 1.2). The C++ and C scan status list no skipped carriers, and on Windows the log warning has no packet counts.
- Workflow `Native on hosted runners`, started manually, which builds and tests on six platforms.

## [1.1.5] - 2026-12-15

### Added
- A count of packets flagged as errors, as `flaggedPackets` in `GET /tuners` and `flagged_packets` in the C++ and C interfaces.

### Changed
- macOS packages carry qvnusbdvb 0.3.3.
- A removed tuner is reported as `tuner.gone` when a channel is opened.

### Fixed
- Unplugging a tuner under Linux now ends blocked reads and closes the device handles.
- Every refusal at `/auto/v<number>` carries its code.
- Teletext of a channel whose line-up lists no components is read from the stream.
- A viewer no longer waits for ever when a tuner fails to start.
- Service types `0x07`, `0x1D`, `0x1E`, `0x20`, AC-4 and DTS audio are classified.
- `--listen` refuses octets with a leading zero.

## [1.1.4] - 2026-12-15

### Fixed
- Linux tuners report their USB vendor and product ids.

### Changed
- The log includes the text TSDuck gave for a refused carrier or an ended stream.

## [1.1.3] - 2026-12-12

### Fixed
- Scans and streams on Linux failed with `tuner.failed` when no `--device` was given.

### Changed
- macOS packages carry qvnusbdvb 0.3.2.
- Refusals by a busy tuner are logged at info level.

## [1.1.2] - 2026-12-12

### Fixed
- `GET /events` delivers events.
- Logos revalidate their cache, can be replaced or removed concurrently, and are stored outside the line-up lock.
- Out of range guide windows are refused as `guide.invalid_window`.
- Oversized request bodies answer `request.too_large`.
- Opening a channel by identity during a rescan returns the right service.
- Scans log one warning, not one per carrier.

### Changed
- Teletext sub-codes past `0x3F7F` answer `teletext.page_unknown`.
- USB serial numbers are used only when they are plain ASCII.
- Examples refuse unknown or repeated options and accept `--help`.

## [1.1.1] - 2026-12-12

### Added
- `tools/measure-scan-window.ps1` and the debug lines it reads.

### Fixed
- Invalid component selections are refused.
- Stopping the signal probe from its own callback no longer crashes.

### Changed
- macOS packages carry qvnusbdvb 0.3.1.

## [1.1.0] - 2026-12-12

### Added
- `GET /scan/plans` and scans of up to 64 chosen carriers.
- Guide windows of up to 14 days, running status, series and episode CRIDs.
- Channel lookup by DVB identity, channel logos.
- Teletext in the C++ and C interfaces.
- Device state and connection, `GET /tuners`, signal probe.
- Event stream (`GET /events`) and subscriptions.
- Component selection (`?components=`).
- Devices, passports, leases, health and the server in the C interface.
- Examples for the new features.

### Changed
- Teletext of an unknown channel answers `channel.unknown`.
- Request bodies are limited and need a length.
- macOS packages carry qvnusbdvb 0.3.0, which tells two units of one model apart.

### Fixed
- A service description table of another stream no longer names the services.
- Linux arm64 link against GCC 16.

## [1.0.1] - 2026-12-11

### Fixed
- The `tuner.no_service_table` warning also for recordings.

### Changed
- macOS packages carry qvnusbdvb 0.2.4.

## [1.0.0] - 2026-12-11

First stable release. A carrier without a service table is skipped with a warning.

## [0.9.9] and release candidates - 2026-12-10 and 11

- Scans wait for every programme map.
- Hidden services get no channel number.
- The default tuner is one that receives the plan.
- Packages no longer contain build paths.
- `QVN_VERSION_SUFFIX` states a release candidate.

## [0.9.0] to [0.9.8] - 2026-12-10

- Public C++ and C interfaces, examples, `cmake --install`, Doxygen documentation.
- Guide, signal, devices and passport as values, served by any `Server` over a session.
- SAT>IP answers SSDP searches.
- Fixes in logging, teletext sessions, guide refresh, SAT>IP throughput, hidden services and process exit.
- GCC 16.2 is the compiler of the Windows and Linux packages.

## [0.8.0] - 2026-12-10

- Device passport on Windows, `--device-quirks`, DVB-C on macOS, teletext routes.

## [0.7.0] and [0.7.1] - 2026-12-10

- Service details, extended guide, `/guide/now`, guide refresh, clock check and `guide.json`. 0.7.1 mounts the routes and writes the file that 0.7.0 left out.

## [0.6.0] - 2026-12-10

- Scan status, `--plan` and `--plan-file`, device passport on Linux, HDHomeRun stream timeout.

## [0.5.0] to [0.5.5] - 2026-12-07 to 10

- Packages for Windows, Linux x64 and arm64, macOS arm64 and Intel; qvnusbdvb in the macOS package.
- Fixes in logging, busy tuner handling, losses of signal, SAT>IP and leases.

## [0.4.0] - 2026-12-07

- Scan generations and named refusals.

## [0.3.0] - 2026-12-07

- SAT>IP client and server on Windows.

## [0.2.0] - 2026-12-07

- SAT>IP server on Linux, `--version`.

## [0.1.0] - 2026-12-07

- First version, with the tuner host, HDHomeRun compatibility and the HTTP API.
