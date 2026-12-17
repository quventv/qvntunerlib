# API stability

The public surfaces are the C++ headers in `include/qvntuner`, the C interface (`qvntuner.h` and the shared library) and the [HTTP API](native-api.md). Everything else may change in any release.

## Rules

| Surface | Version | Unchanged within a major version |
|---|---|---|
| C++ | Library version | Declared names, signatures and meaning. Enumerations and structures grow only at the end |
| C | `QVN_ABI_MAJOR.QVN_ABI_MINOR` (`qvn_abi_version`: major in the high 16 bits) | Functions, constants, released structure layouts, status numbers and codes |
| HTTP | `/api/v1` | Routes, fields and error codes |

The C interface keeps its own minor number, raised only when it changes: library 1.3.1 has C interface 1.2. A minor release may add functions, constants, fields at the end of a structure, and new values in `QVN_*` groups; treat unknown values as unrecognised. A new major renames the shared library (`libqvntuner.so.2`). Log texts and error messages are not part of the contract.

Deprecations are marked in the header and the changelog in a minor release and removed no sooner than the next major.

## Compiler

| Target | Built with |
|---|---|
| Windows x64 and Linux | GCC 16.2. Other compilers are unsupported for the C++ interface |
| macOS | AppleClang |
| C interface | Any C23 or C++ compiler on a 64-bit target |

## Error codes

A status is one plus the position of its `Error` value. New errors take the next number.

| C++ value | C status | Number | Code |
|---|---|---|---|
| `Error::invalid_option` | `QVN_STATUS_INVALID_OPTION` | 1 | `option.invalid` |
| `Error::unknown_backend` | `QVN_STATUS_UNKNOWN_BACKEND` | 2 | `backend.unknown` |
| `Error::backend_unavailable` | `QVN_STATUS_BACKEND_UNAVAILABLE` | 3 | `backend.unavailable` |
| `Error::unknown_plan` | `QVN_STATUS_UNKNOWN_PLAN` | 4 | `band_plan.unknown_plan` |
| `Error::invalid_plan_table` | `QVN_STATUS_INVALID_PLAN_TABLE` | 5 | `band_plan.invalid` |
| `Error::unknown_channel` | `QVN_STATUS_UNKNOWN_CHANNEL` | 6 | `channel.unknown` |
| `Error::tuner_busy` | `QVN_STATUS_TUNER_BUSY` | 7 | `tuner.busy` |
| `Error::no_signal` | `QVN_STATUS_NO_SIGNAL` | 8 | `tuner.no_signal` |
| `Error::tuner_gone` | `QVN_STATUS_TUNER_GONE` | 9 | `tuner.gone` |
| `Error::tuner_failed` | `QVN_STATUS_TUNER_FAILED` | 10 | `tuner.failed` |
| `Error::plp_required` | `QVN_STATUS_PLP_REQUIRED` | 11 | `tuner.plp_required` |
| `Error::plp_unsupported` | `QVN_STATUS_PLP_UNSUPPORTED` | 12 | `tuner.plp_unsupported` |
| `Error::cancelled` | `QVN_STATUS_CANCELLED` | 13 | `tuner.cancelled` |
| `Error::scan_already_running` | `QVN_STATUS_SCAN_ALREADY_RUNNING` | 14 | `scan.already_running` |
| `Error::scan_generation_exhausted` | `QVN_STATUS_SCAN_GENERATION_EXHAUSTED` | 15 | `scan.generation_exhausted` |
| `Error::scan_persistence_refused` | `QVN_STATUS_SCAN_PERSISTENCE_REFUSED` | 16 | `scan.persistence_refused` |
| `Error::scan_worker_unavailable` | `QVN_STATUS_SCAN_WORKER_UNAVAILABLE` | 17 | `scan.worker_unavailable` |
| `Error::recording_disabled` | `QVN_STATUS_RECORDING_DISABLED` | 18 | `recording.disabled` |
| `Error::lease_unknown` | `QVN_STATUS_LEASE_UNKNOWN` | 19 | `lease.unknown` |
| `Error::lease_channel_mismatch` | `QVN_STATUS_LEASE_CHANNEL_MISMATCH` | 20 | `lease.channel_mismatch` |
| `Error::unknown_device` | `QVN_STATUS_UNKNOWN_DEVICE` | 21 | `device.unknown` |
| `Error::passport_unavailable` | `QVN_STATUS_PASSPORT_UNAVAILABLE` | 22 | `device.passport_unavailable` |
| `Error::listen_failed` | `QVN_STATUS_LISTEN_FAILED` | 23 | `server.listen_failed` |
| `Error::guide_refresh_running` | `QVN_STATUS_GUIDE_REFRESH_RUNNING` | 24 | `guide.refresh_running` |
| `Error::guide_refresh_empty_lineup` | `QVN_STATUS_GUIDE_REFRESH_EMPTY_LINEUP` | 25 | `guide.refresh_empty_lineup` |
| `Error::guide_refresh_worker_unavailable` | `QVN_STATUS_GUIDE_REFRESH_WORKER_UNAVAILABLE` | 26 | `guide.refresh_worker_unavailable` |
| `Error::teletext_absent` | `QVN_STATUS_TELETEXT_ABSENT` | 27 | `teletext.absent` |
| `Error::teletext_session_limit` | `QVN_STATUS_TELETEXT_SESSION_LIMIT` | 28 | `teletext.session_limit` |
| `Error::teletext_opening` | `QVN_STATUS_TELETEXT_OPENING` | 29 | `teletext.opening` |
| `Error::teletext_busy` | `QVN_STATUS_TELETEXT_BUSY` | 30 | `teletext.busy` |
| `Error::teletext_page_unknown` | `QVN_STATUS_TELETEXT_PAGE_UNKNOWN` | 31 | `teletext.page_unknown` |
| `Error::invalid_carrier` | `QVN_STATUS_INVALID_CARRIER` | 32 | `scan.invalid_carrier` |
| `Error::invalid_channel_identity` | `QVN_STATUS_INVALID_CHANNEL_IDENTITY` | 33 | `channel.invalid_identity` |
| `Error::invalid_guide_window` | `QVN_STATUS_INVALID_GUIDE_WINDOW` | 34 | `guide.invalid_window` |
| `Error::logo_absent` | `QVN_STATUS_LOGO_ABSENT` | 35 | `logo.absent` |
| `Error::logo_too_large` | `QVN_STATUS_LOGO_TOO_LARGE` | 36 | `logo.too_large` |
| `Error::logo_unsupported` | `QVN_STATUS_LOGO_UNSUPPORTED` | 37 | `logo.unsupported` |
| `Error::logo_store_full` | `QVN_STATUS_LOGO_STORE_FULL` | 38 | `logo.store_full` |
| `Error::events_busy` | `QVN_STATUS_EVENTS_BUSY` | 39 | `events.busy` |
| `Error::invalid_component_selection` | `QVN_STATUS_INVALID_COMPONENT_SELECTION` | 40 | `stream.invalid_components` |
| `Error::no_service_table` | `QVN_STATUS_NO_SERVICE_TABLE` | 41 | `tuner.no_service_table` |

Zero is `QVN_STATUS_OK`. `QVN_STATUS_INVALID_ARGUMENT` (-1), `QVN_STATUS_INTERNAL_FAULT` (-2) and `QVN_STATUS_OUT_OF_MEMORY` (-3) belong to the C boundary. The C interface never returns status 20, nor 41 for a scan.
