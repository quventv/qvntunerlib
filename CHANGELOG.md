# Changelog

All notable changes to qvntuner are documented in this file. Versions follow Semantic Versioning. The native HTTP interface retains its independent API version.

## [0.5.1] - Unreleased

### Fixed
- Omit characters forbidden by XML 1.0 from programme and channel text while preserving valid Unicode.

## [0.5.0] - 2026-12-07

### Added
- Release packaging with embedded revision, binary architecture, runtime licence closure and atomic publication checks.
- Windows runtime smoke probes and versioned payload manifests.
- Generation-scoped live scan signal observations, with TSDuck ABI 2.4 and SAT>IP ABI 1.1 reporting the bridge revision.
- Signal quality from the patched TSDuck fork on Windows, recorded in the package provenance.
- A distinct cancelled outcome for tuning and channel openings (`tuner.cancelled` in the native interface).
- Pinned Jammy builder for linux-x64 with a glibc 2.35 floor. The linux-x64 payload awaits execution of that builder and ships as 0.5.1. No macOS payload is claimed in this release.

### Fixed
- SAT>IP transport validation before tuner reservation, full delivery-specific SES1 reports, counters of unknown scale reported as zero, and session cleanup on preemption.
- Bounded reclaim after control disconnects and credential-safe bridge error notices.
- Staged bridge libraries bound to the verified build outputs, revision-private builder directories and bounded runtime probes.
- Guide dates bounded to the XMLTV calendar; an invalid event no longer empties the guide.
- Scan stops reported as cancellations, explicit restoration of the receive timeout after network table reads, and native notice failures contained without ending the process.

## [0.4.0] - 2026-12-07

### Added
- Durable scan generations, named start refusals, and the cumulative logger failure count.
- Structured device inventory refusals and stream lifecycle diagnostics.

### Changed
- Explicit TSDuck platform and vendor extension ownership instead of singleton accessors.
- Carrier parsing registry and shared ABI status mapping.
- Credential-safe native diagnostics and bounded callback lifetimes.

## [0.3.0] - 2026-12-07

### Added
- Windows SAT>IP client and server through a versioned MSVC C ABI.
- Shared carrier and signal representations, and executable-relative bridge loading.
- Pinned LIVE555 source archive for reproducible builds.

## [0.2.0] - 2026-12-07

### Added
- Optional SAT>IP frontend on Linux for DVB-T, DVB-T2 and DVB-C, with unicast RTP and RTCP.
- Shared multiplex reception and PID selection for RTSP viewers, with recording priority.
- SAT>IP device description and SSDP announcements.
- Product version from `qvntuner --version` and native health; HTTP API version remains 1.

## [0.1.0] - 2026-12-07

### Added
- Local tuner host, HDHomeRun compatibility and the versioned native HTTP interface.
- Configuration and supervised child mode, service management, persistent line-up, recording leases and optional transport-only diagnostics.
- Native backend implementations and recorded-stream test coverage.
