# libhdhomerun

- Copyright © 2006–2026 Silicondust USA Inc.
- Licence: LGPL-2.1-or-later (upstream LICENSE).
- Corresponding source: https://download.silicondust.com/hdhomerun/libhdhomerun_20261204.tgz
- SHA-256: 75882951e4be9f558ad43706f2818cf1e87ba4fb46b01b468f5401d6a3e1bc11
- Build: upstream source with one change, dynamically linked; the shared library can be replaced by a compatible build.
- Change: cmake/PatchHdHomeRun.cmake makes hdhomerun_discover_destroy release its two loopback sockets.
- Distribution: include the upstream licence and corresponding source, with that script, or a compliant written offer.
