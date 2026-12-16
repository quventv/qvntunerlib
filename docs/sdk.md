# Library guide

Two interfaces share one behaviour:

| Interface | Header | Binary stability |
|---|---|---|
| C++23 | `include/qvntuner/*.hpp`, namespace `qvntuner` | Source only; build with the library's compiler |
| C (C23 or C++) | `include/qvntuner/qvntuner.h`, shared library `qvntuner`, 64-bit | Stable ABI within a major version |

Anything under `src/` or namespace `qvn` is internal. The versioning rules are in [API stability](api-stability.md).

## Install and link

```sh
cmake --install <build> --prefix <folder>
```

| Target | Use |
|---|---|
| `qvntuner::qvntuner` | C++ session |
| `qvntuner::server` | HTTP server over a session (`find_package(qvntuner CONFIG REQUIRED COMPONENTS server)`) |
| `qvntuner::c_api` | C interface |

The package finds `spdlog`, `nlohmann_json`, `httplib` and `unofficial-live555`, so put their prefix on `CMAKE_PREFIX_PATH`. On Linux it also needs TSDuck 3.45 or later (`TSDUCK` names a non-default folder). C programs can use `pkg-config --cflags --libs qvntuner`.

On Windows and macOS the TSDuck bridge must sit beside the program, so copy `qvntuner_BRIDGE_FILES`, plus `qvntuner_RUNTIME_FILES` on Windows. The C shared library is installed with them beside it.

For a session without a tuner, set `Options::backend` to `"recording"` and `Options::source` to a `.ts` file.

## Errors

C++ functions return `std::expected<T, Error>` and throw only `std::bad_alloc`. `code_of` gives the stable code, the same one the HTTP API writes. A few functions answer an empty value on an internal fault (`channels`, `plans`, `signal`, `scan_status`, `guide_refresh_status`), while `guide_xmltv` and `guide_now` return `Error::tuner_failed`.

C functions return a `qvn_status`: 0 is success, a positive value is `Error` plus one, and -1, -2, -3 mean invalid argument, internal fault and out of memory. `qvn_status_code` gives the text. No exception crosses the C boundary.

## Threads

| Call | Rule |
|---|---|
| `Session` functions, C functions | From any thread, concurrently |
| Destroying or moving a session or handle | Not while another call uses it |
| `ChannelStream::read` | One thread per stream |
| `Server` | Start and destroy from one thread |
| Event sinks and callbacks | A library thread per subscription, one event at a time. Cancelling from another thread waits for the delivery |
| `LogSink` / `log_function` | Concurrent calls, at most five a minute per line. Must not throw; the C callback must not call the library |

A moved-from object may only be destroyed or assigned.

## Lifetimes

Destroying a session stops its scan and guide refresh, ends its streams with `source_ended` and voids its subscriptions and leases. A `Server` made over it keeps the session's state, so all this waits until the server is destroyed too. In C, a handle is destroyed by its matching `_destroy` function, snapshots never change, and returned text stays valid as long as its snapshot.

## Sessions

`BackendCatalog` lists the backends of the build (`names`, `holds`) and opens a session. `Options` covers backend, source (`:0`, the first listed tuner, by default), data folder, plan, plan table, lock wait (1 ms to 60 s) and log. It fails with `invalid_option`, `unknown_backend`, `backend_unavailable`, `unknown_plan` or `invalid_plan_table`.

| Feature | C++ | C |
|---|---|---|
| Scan | `start_scan(ScanRequest)`: configured plan, named plan or up to 64 carriers; `stop_scan`, `scan_status`, `plan_infos` | `qvn_session_start_scan`, `qvn_session_start_scan_carriers`, `qvn_session_stop_scan`, `qvn_session_scan_status`, `qvn_session_plans_info` |
| Line-up | `channels`, `find_channel(identity)` | `qvn_session_channels`, `qvn_session_find_channel` |
| Streams | `open_channel(number or identity, OpenOptions)` | `qvn_session_open_channel_ex`, `qvn_stream_read` |
| Recording | `take_recording`, `open_recording`, `recording_leases` | `qvn_session_take_recording`, `qvn_session_open_recording`, `qvn_session_recording_leases` |
| Guide | `guide_now`, `guide_window` (up to 14 days), `guide_xmltv`, `clock_check`, `start_guide_refresh` | `qvn_session_guide_*`, `qvn_session_clock_check`, `qvn_session_start_guide_refresh` |
| Devices | `devices`, `passport`, `passport_document`, `tuners`, `health` | `qvn_session_devices`, `qvn_session_passport`, `qvn_session_tuners`, `qvn_session_health` |
| Signal | `signal`, `start_probe`, `stop_probe` | `qvn_session_signal`, `qvn_session_start_probe`, `qvn_session_stop_probe` |
| Events | `subscribe(sink, kinds)`, `subscribe_to<TBody>` | `qvn_session_subscribe` |
| Teletext | `teletext_pages`, `teletext_page`, `teletext_subscribe` | `qvn_session_teletext_*` |
| Logos (PNG, JPEG, WebP you supply, up to 256 KiB) | `channel_logo`, `set_channel_logo`, `remove_channel_logo` | `qvn_session_logo_*` |
| Server | `Server::start(session, ServerOptions)` | `qvn_server_start` |

The scan status of both interfaces does not list the carriers a scan skipped; `GET /scan` does.

## Streams

`read(buffer, wait)` fills whole 188-byte packets without allocating once warmed up. `OpenOptions::selection` takes up to 16 components, for example `video,audio:ita,subtitle:eng@0x0301` (`ComponentSelection::parse`); `components()` lists what is delivered. In C, `qvn_stream_read` reports `QVN_STREAM_OPEN`, `QVN_STREAM_IDLE` or a final end.

## Events and teletext

The event kinds are scan, line-up, device, guide update, lease and tuner, plus `LaggedEvent` and `EndedEvent`. Events come from polling (250 ms, devices 2 s), so read the state when you need it. The queue holds 64 events; progress events replace older ones, and overflow is reported as lagged. `subscribe_to<TBody>` never delivers lagged or ended. A sink may cancel itself but must not destroy the session. A session allows 64 subscriptions.

Teletext subscriptions deliver stored pages or subtitle cues, at most eight per session, with `TeletextMissed` on overflow and `TeletextEnded` last. Two channels can be open at once. In C a page address is magazine times 256 plus page (`QVN_TELETEXT_ADDRESS`).

## Server options

`ServerOptions::token` is empty (changes refused) or at least 16 characters. Ports must differ from one another; 0 takes a free one. `discovery` answers on `0.0.0.0` unless an address is given; with `satip` it also announces SAT>IP. SAT>IP needs a plan with terrestrial or cable carriers.

## C structures

Each structure starts with `struct_size`; set it to `sizeof` (`qvn_options_init` does it). The library reads and fills only what it covers, and later versions append fields. Returned text lives as long as its snapshot, and text you pass in is copied. Call `qvn_abi_version` first and check that `>> 16` equals `QVN_ABI_MAJOR`. On Windows define `QVN_SHARED` before including the header. Constants and limits are documented in the header.

## Examples

Built as `qvntuner-<name>`, each takes `--backend`, `--source` and `--data`.

| Example | Shows |
|---|---|
| `channels` | Line-up with service details |
| `plans` | Band plans |
| `scan`, `chosen_carriers` | Scanning a plan or chosen carriers |
| `find_channel` | Opening a channel by service identity |
| `guide`, `guide_window`, `now_and_next`, `guide_refresh` | XMLTV, a time window, current events, refresh |
| `signal` | Signal per tuner |
| `logo` | Channel logos |
| `stream_to_file` | Recording to a file |
| [`c/list_channels.c`](../examples/c/list_channels.c), [`c/list_plans.c`](../examples/c/list_plans.c) | The C interface |

`cmake --build <build> --target docs` writes the Doxygen reference of the headers.
