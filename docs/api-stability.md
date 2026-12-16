# API stability

Three surfaces are public: the C++ interface in `include/qvntuner/*.hpp`, the C interface in `include/qvntuner/qvntuner.h` with the shared library `qvntuner`, and the HTTP interface of the `qvntuner` host, specified in [native-api.md](native-api.md). Everything else is internal and may change in any release, a minor one included: the sources under `src/`, every header outside `include/qvntuner/`, the static libraries and CMake targets of the build, and every symbol the shared library does not list in `src/cabi/exports.txt`.

## Rules

| Surface | Version it carries | Stays the same within a major |
|---|---|---|
| C++ interface | The library version | Names, signatures and meaning of what the headers declare; an enumeration only gains values at its end |
| C interface | `QVN_ABI_MAJOR` and `QVN_ABI_MINOR`, read with `qvn_abi_version` | Every function and constant, the layout of every structure up to the size it was released with, the number and the code of every status |
| HTTP interface | The `/api/v1/` routes, version 1 | Routes, fields and error codes of version 1 |

The C interface adds functions, constants and fields at the end of a structure in a minor release and raises `QVN_ABI_MINOR`. A caller built against an older header keeps working, since each structure carries its size, the library reads no field past it and fills no more than the caller declared. A removal or a change of meaning needs a new major: `QVN_ABI_MAJOR` rises and so does the soname, `libqvntuner.so.1` becoming `libqvntuner.so.2`, so that a program built against one major never loads the other by mistake. On Windows the file name does not carry the major, so a program calls qvn_abi_version before anything else, as [c-api.md](c-api.md) says.

A status keeps its number and its text for good. A new refusal gets a new number, one above the last, and a new value of `qvntuner::Error`; the two tables are the same list, one value apart. A program treats a status it does not know as a failure and may log `qvn_status_code` for it.

The constants of a `QVN_*` group, such as the codecs or the kinds of component, may gain values in a minor release. A program treats a value it does not know as the unrecognised value of its group.

The rules of ownership, of texts and of threads in [c-api.md](c-api.md) are part of the contract, and so are the codes of the statuses. The text of a log line and of an error message is not: it may change in any release.

The C interface supports 64-bit targets only, and the layout of each structure is fixed by `static_assert` in the header.

## The C++ interface

The public names are those of namespace `qvntuner` that the headers in `include/qvntuner/*.hpp` declare. The C++ interface is supplied as static libraries with these headers, so a program links it into itself; the shared library `qvntuner` exports the functions of the C interface and nothing else, as `src/cabi/exports.txt` lists them. `QVNTUNER_API` marks the symbols of a build of the C++ interface as a shared library, which no build makes. Namespace `qvn`, the sources and every header outside `include/qvntuner/` are internal.

Within a major version, these stay as released: the names and signatures of the functions, classes and enumerations; the meaning of each function as [sdk.md](sdk.md) states it, threads and lifetimes included; the values of `Error` and the text `code_of` gives each one. An enumeration gains values at its end only. A structure of the interface gains a member only at its end and with a default value, so a caller that names its fields keeps compiling.

The C++ interface is a source interface. Its signatures carry types of the standard library (`std::expected`, `std::string`, `std::vector`, `std::span`) and the layout of its classes may change in a release, so a program is built again against the headers of the library it links, with the compiler and the standard library the library was built with. Only the C interface keeps a binary promise.

## The C interface: version and structures

`QVN_ABI_MAJOR` and `QVN_ABI_MINOR` give the version of the interface, and `qvn_abi_version` gives it as the major in the high sixteen bits and the minor in the low ones. Library 1.0.0 is version 1.0, library 1.1.0 is version 1.1, and library 1.2.0 is version 1.2.

Each structure of the header starts with `struct_size`, which is its only version. The caller sets it to the `sizeof` of the structure in the header it compiled with, and `qvn_options_init` does it for the options. The library then follows these rules:

- A `struct_size` smaller than the first version of the structure is refused with `QVN_STATUS_INVALID_ARGUMENT`.
- A structure of the first version or any later one is accepted. The library reads no field that `struct_size` does not cover and fills no more than `struct_size` holds. A structure larger than the library knows is read as far as the library knows, and what lies past that changes nothing.
- A later version adds fields at the end of a structure and never changes the first-version size, which is the number below. A collection never sits inside a structure.

| Structure | Size of the first version, in bytes | Last field of the first version |
|---|---|---|
| `qvn_options` | 64 | `log_user` |
| `qvn_component` | 40 | `language` |
| `qvn_channel` | 72 | `provider` |
| `qvn_scan_status` | 64 | `generation` |
| `qvn_scan_band` | 24 | `services` |
| `qvn_channel_guide` | 24 | `name` |
| `qvn_guide_event` | 56 | `extended_description` |
| `qvn_guide_rating` | 16 | `country` |
| `qvn_clock_comparison` | 32 | `observed` |
| `qvn_guide_refresh_status` | 56 | `events` |
| `qvn_signal_reading` | 64 | `quality` |
| `qvn_device` | 48 | `detail` |
| `qvn_tuner` | 72 | `continuity_errors` |
| `qvn_lease_info` | 24 | `id` |
| `qvn_health` | 24 | `log_failures` |
| `qvn_scan_event` | 40 | `services` |
| `qvn_lineup_event` | 16 | `channels` |
| `qvn_device_event` | 24 | `ordinal` |
| `qvn_guide_update_event` | 24 | `events` |
| `qvn_lease_event` | 24 | `tuner` |
| `qvn_tuner_event` | 24 | `index` |
| `qvn_lagged_event` | 16 | `missed` |
| `qvn_ended_event` | 8 | `reason` |
| `qvn_event_callbacks` | 80 | `on_ended` |
| `qvn_server_options` | 64 | `discovery_address` |
| `qvn_component_selector` | 24 | `language` |
| `qvn_open_options` | 24 | `selectors` |
| `qvn_plan_info` | 40 | `title` |
| `qvn_logo_info` | 40 | `bytes` |
| `qvn_teletext_entry` | 16 | `reserved` |
| `qvn_teletext_info` | 32 | `pts` |
| `qvn_teletext_cell` | 24 | `flags` |

`qvn_signal_reading` grew in interface 1.1 to 72 bytes, with `probe` and a reserved field after `quality`; its first version is still the 64 bytes above, so a caller built against 1.0 keeps working. `qvn_channel` grew to 96 bytes, with the logo at its end, `qvn_scan_status` to 80, with the origin and the plan, and `qvn_guide_event` to 80, with the CRIDs and the running status; their first versions are the sizes above. The structures from `qvn_device` down to `qvn_teletext_cell` in the table were released with 1.1 and carry their first size from it. `qvn_teletext_event` is filled by the library alone and a caller never sets its size, so it has no first version.

The header asserts each size and the offset of each field added in 1.1 with `static_assert`, and `src/cabi/first_version.hpp` checks each first-version size against the end of the field named above.

## The surfaces of 1.1

Interface 1.1 is `QVN_ABI_MINOR` 1. Each row below names what a program may rely on for the rest of the major version; what it does not name is internal. The same capability is offered on the three surfaces, and `tests/architecture/surface_parity.txt` lists, for each, its HTTP routes, its C++ members and its C functions, so a route, a member or an export that no row names fails the build.

| Capability | Stable | Internal |
|---|---|---|
| Plans | `PlanInfo` and `Session::plan_infos`; `GET /scan/plans`; `qvn_session_plans_info`, `qvn_plans_*` and `qvn_plan_info`. The countries are ISO 3166-1 alpha-2 codes in capitals and in alphabetical order, the title is English and never translated, and the estimate is the longest a scan takes when nothing locks | The plan table and its text format, which `--plan-file` reads |
| Chosen carriers | `ScanRequest`, `ConfiguredPlan`, `NamedPlan` and `ChosenCarriers` (one to 64 carriers of distinct tunings), `CarrierSpec::parse` and the text it gives back; the `carriers` member of `POST /scan`; `qvn_carrier_parse` and `qvn_session_start_scan_carriers`; the members `origin` and `plan` of the scan status | The grammar parser behind `CarrierSpec` |
| Identity of a channel | `ChannelIdentity`, `parse_channel_identity` and `to_string`; `Session::find_channel` and `open_channel(const ChannelIdentity&)`; `GET /channels?service=<onid>.<tsid>.<sid>`; `qvn_channel_identity_parse`, `qvn_session_find_channel` and `qvn_session_open_channel_by_identity`. A service numbered twice is found at its lowest number | The text reader of the routes |
| Guide window | `Session::guide_window`, a window of up to fourteen days; `GET /guide?channel=<n>&from=<unix>&to=<unix>`; `qvn_session_guide_window` and `qvn_guide_events_*`; the members `series_crid`, `episode_crid` and `running_status` of an event, which `RunningStatus` words as EN 300 468 does and may gain values at its end, and the CRIDs as `episode-num` of the guide as XMLTV | The reading of the content identifier descriptor |
| Logos | `Session::channel_logo`, `set_channel_logo` and `remove_channel_logo`, `Channel::logo` and `LogoInfo`; `GET`, `PUT` and `DELETE` on `/channels/<number>/logo` and the member `logo` of the line-up; `qvn_session_logo_*`, `qvn_logo_get_info` and `qvn_logo_info`. PNG, JPEG and WebP only, at most 262144 bytes, at most 2048 logos; `version` is a validator of caches and no guarantee of security | The files of the archive and their names |
| State and connection of a device | `DeviceState` and `DeviceConnection`, which gain values at their end, in `Device`, `GET /devices`, the passport and `qvn_device` | How a platform reads them |
| Tuners | `Session::tuners` and `TunerOccupancy`; `GET /tuners`; `qvn_session_tuners` and `qvn_tuner` | The counters the multiplex sharing keeps |
| Signal probe | `Session::start_probe` and `stop_probe`; `POST` and `DELETE /signal/probe`; `qvn_session_start_probe` and `qvn_session_stop_probe`; the member `probe` of a signal reading | The probe job and its use of a tuner |
| Events | `Session::subscribe`, `Sink<TEvent>`, `Subscription`, `EventKinds` and the alternatives of `EventBody`, which gain alternatives at their end, so a program ignores a kind it does not know; `GET /events`; `qvn_session_subscribe` and `qvn_event_callbacks`. The delivery is promised as `sdk.md` states it: one thread for each subscription, in order, a queue of 64 events, `lagged` for the events dropped and `ended` last and once | The queue, the dispatcher and the bus |
| Components of a stream | `ComponentSelection` and `OpenOptions`, `ChannelStream::components`, `?components=` on `/auto/v<number>`; `qvn_session_open_channel_ex`, `qvn_stream_components` and `qvn_open_options` | The filter that rewrites the tables of a multiplex |
| Teletext | `Session::teletext_pages`, `teletext_page` and `teletext_subscribe`, `TeletextAddress`, `TeletextPage`, `TeletextIndex` and the numbered `TeletextEvent`; the routes under `/channels/<n>/teletext`; the functions `qvn_session_teletext_*` and `qvn_teletext_*` and the structures `qvn_teletext_entry`, `qvn_teletext_info`, `qvn_teletext_cell` and `qvn_teletext_event`, whose sizes the header asserts. A channel the line-up does not hold is `channel.unknown` and `teletext.absent` says that it carries no teletext | The sessions that read the stream and the cache of pages |

Two limits apply to the HTTP interface of 1.1: a body is at most 64 KiB, except the image of a logo, which may hold 262144 bytes, and a request that declares a transfer coding instead of a length is refused with 411 `request.length_required`.

Interface 1.2, of library 1.2.0, adds the status of a carrier without a service table and no function or structure. No function returns it for a scan: the scan status of the C++ and C interfaces carries no issues, and `GET /scan` reports the code among them.

## Error codes

The numbers, the names of the constants and the codes of this table never change. A positive status is one plus the position of its `Error` value, and `code_of` and `qvn_status_code` give the same text, the one the HTTP interface writes in its refusals. A new refusal takes the next value, the next number and a new code.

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

Three negative statuses belong to the boundary and have no value in `Error`: `QVN_STATUS_INVALID_ARGUMENT` is -1, `QVN_STATUS_INTERNAL_FAULT` is -2 and `QVN_STATUS_OUT_OF_MEMORY` is -3. Zero is `QVN_STATUS_OK`.

## The compiler

| Target | Guarantee |
|---|---|
| Windows x64 and Linux, the C++ interface and the payload | Built with GCC 16.2. Any other compiler, clang for Windows on Arm among them, is at the risk of the person who uses it. |
| macOS | The payload is built with AppleClang, which the platform requires. |
| C interface | Any compiler for C23, or C++, on a 64-bit target; the header includes only `stdint.h`. |

The guarantee on GCC 16.2 is the one the C++ interface needs, since its binary form depends on the compiler and the standard library. The C interface does not depend on either.

## Deprecation

A function, constant or field is deprecated in a minor release: the header marks it, the changelog names it under Deprecated, and it keeps working until the next major release removes it. Nothing a documented use depends on is removed in a minor release. A deprecated item is removed no sooner than the next major version, whose changelog lists it under Removed. Nothing is deprecated in 1.1.

## What the C interface leaves out

Interface 1.1 brings into the C interface what only the C++ one had: the list of devices, the passport of a device, recording leases and the server. Of the statuses in the table, only `QVN_STATUS_LEASE_CHANNEL_MISMATCH` is returned by no function of the C interface, since it is the refusal of a stream route of the HTTP interface.

## Known limits

A text ends at its first zero byte, so a name or a title that a broadcaster wrote with a zero byte inside reads shorter in C, and never longer. `qvn_text_size` counts every byte of a document the library writes, which holds no zero byte.

## How it is checked

The export list is versioned in `src/cabi/exports.txt`. One test compares it with the functions the header declares and another with what the built library exports, so a function cannot be added or leaked without a change to the list. The layout assertions run whenever the header is compiled, as C23 and as C++. A test names every `qvntuner::Error` and its status, and fails when the C++ interface gains a value the C one lacks. The checks do not compare two builds of the library with each other; no ABI diff tool is pinned yet.