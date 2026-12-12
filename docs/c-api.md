# The C interface

The C interface lets a program in any language that can call C use the library: `include/qvntuner/qvntuner.h` declares it and the shared library `qvntuner` implements it. It covers the catalog of backends, the session, the line-up with the description of each service, scans, the guide and its refresh, the signal of each tuner, the stream of a channel, the devices and their passports, the tuners and what holds them, recording leases, the signal probe, events and the server. What it leaves out is listed in [api-stability.md](api-stability.md). The functions mirror those of the C++ interface in [sdk.md](sdk.md), whose behaviour they share.

The header needs C23, or C++; a test compiles it alone in each. It uses `static_assert` for the layouts it fixes, `[[nodiscard]]` on every function that returns a status, and an enumeration of the type of `qvn_status` for the statuses. The programs of the project that use the interface (the example, the smoke test of the library and the consumer of the package) are written in C23 too. The interface supports 64-bit targets only.

## Building and linking

The build makes the shared library when `QVN_C_ABI` is on, which is the default: `libqvntuner.so.1` on Linux, `libqvntuner.1.dylib` on macOS and `qvntuner.dll` with its import library on Windows. The library exports the functions of the header and nothing else. On Windows and macOS it loads its bridge files from its own folder, wherever the program that loaded it lives. A program defines `QVN_SHARED` before it includes the header on Windows, and calls `qvn_abi_version` before anything else: the major number of the result, `qvn_abi_version() >> 16`, must equal `QVN_ABI_MAJOR`.

`examples/c/list_channels.c` is built with the library. It opens a session, scans when it is asked to, and prints each channel with the components of its service.

## Statuses

Every function that can fail returns a `qvn_status`. Zero is success. A positive value is a refusal of the library and equals one plus the value of the matching `Error` of the C++ interface, so the two share one table; `qvn_status_code` gives the text the HTTP interface writes for it, such as `tuner.busy`. Three negative values belong to the boundary: `QVN_STATUS_INVALID_ARGUMENT` for a null pointer, a small structure or a small buffer, `QVN_STATUS_OUT_OF_MEMORY`, and `QVN_STATUS_INTERNAL_FAULT` for an exception the library does not name, which it writes to the log of the session. No exception crosses the boundary. `QVN_STATUS_TUNER_FAILED` also says an internal fault of the session or of the archive of logos, not only a tuner that failed: the name is older than its later uses and is never renamed within a major.

## Handles and texts

A handle is made by a function that takes the address of a pointer, and destroyed by the function named after it; destroying a null handle does nothing. A list, a text, a set of channels, a scan report, a guide and a signal reading are snapshots: they never change after they are made, and they own the texts they give. A text a function returns is borrowed. It stays valid until the snapshot or handle that gave it is destroyed, and the library never changes it. A text the caller passes is copied before the function returns.

Destroying a session stops a running scan and ends every stream it opened; a stream that is still held then reads `QVN_STREAM_SOURCE_ENDED` and is destroyed on its own. Four handles outlive the session they came from: a stream, which ends; a lease, which is void; a subscription, whose callbacks receive `on_ended` and then no more; and a server, which holds the state of its session and keeps serving until it is stopped. A snapshot never depends on its session.

## Structures

Each structure starts with `struct_size`, which the caller sets to the `sizeof` it compiled with; `qvn_options_init` does it for the options. A function that fills a structure refuses one smaller than the first version. A later version of the library may add fields at the end. A program built with this header keeps working against it: a structure at least as large as the first version is accepted, the library reads no field the declared `struct_size` does not cover, and it fills no more than that size. Collections never sit inside a structure that the library fills: a channel gives its number of components, and `qvn_channels_component` copies each one out, so the size of a component can grow without moving anything. Two structures hold a collection, and each says how it is read: `qvn_open_options::selectors`, which the caller fills and the library only reads, as an array whose stride the caller declares in `selector_size`, and the lines of a teletext event, which belong to the event and are valid during the call.

The accessors of a snapshot come in families, each with the same four functions or fewer: a function of the session that makes the snapshot, `_count`, `_get` or a named accessor, and `_destroy`. They are `qvn_devices_*` with `qvn_devices_system`, `qvn_tuners_*`, `qvn_leases_*`, `qvn_components_*`, `qvn_lease_get` for one lease, and `qvn_open_options_init` and `qvn_server_options_init` for the two options structures a caller fills.

## Threads and the log

A function may be called from any thread at the same time as any other. Destroying a handle must not overlap another call on that handle, or on a handle made from it, other than a stream. Two handles are the exception: `qvn_subscription_destroy` and `qvn_teletext_subscription_destroy` may be called while a callback of the subscription runs. From another thread they return after that callback has returned; from the callback itself they return at once and take effect when it returns. No callback may destroy the session, and none may destroy a server that serves it.

The function a caller gives in `qvn_options::log_function` is called from threads of the library, concurrently, with at most five lines a minute for one place of the code and one level. It must return quickly, must not throw and must not call into the library; the callbacks of a subscription are different, and may call the library as the section on events says. It and its `log_user` pointer must outlive the session. A line is cut at 511 bytes.

## Devices, tuners, leases, health and the server

`qvn_session_devices` gives a snapshot of the devices, each with a state and a connection; a device the system stops listing keeps its position with `QVN_DEVICE_REMOVED`. `qvn_session_passport` gives the passport as the JSON document of version 1 that the HTTP interface serves, as a text. `qvn_session_tuners` gives what holds each tuner. `qvn_session_take_recording` makes a `qvn_lease`, `qvn_session_open_recording` opens its stream, `qvn_lease_release` gives the tuner back and `qvn_lease_destroy` does the same if the lease still holds it; a lease outlives its session, void. `qvn_session_recording_leases` lists the leases held. `qvn_session_health` fills a `qvn_health`. `qvn_session_start_probe` and `qvn_session_stop_probe` start and stop the signal probe, whose reading `qvn_signal_get` gives with `probe` set. `qvn_server_start` serves the frontends of a session from a `qvn_server_options`, `qvn_server_ports` reads the ports found, and `qvn_server_stop` stops them; the server keeps the state of its session, so the session may be destroyed first.

## Choosing the components of a stream

`qvn_session_open_channel_ex` and `qvn_session_open_recording` take a `qvn_open_options`, started with `qvn_open_options_init`, which asks for all components. Its selectors are an array of `qvn_component_selector` whose stride is the declared `selector_size`, so that a selector can grow; at most sixteen are taken, and a list the C++ `ComponentSelection::make` would refuse is `QVN_STATUS_INVALID_COMPONENT_SELECTION`. A null options pointer asks for all components. `qvn_stream_components` gives a snapshot of what the stream delivers now, as the `qvn_component` of the line-up gives each one.

## Events

`qvn_session_subscribe` connects a `qvn_event_callbacks`: one function for each kind of event, a null function asking for none of that kind, and `on_lagged` and `on_ended`, called whatever the others are. The library calls the functions from a thread of its own, one for each subscription, so two calls of one subscription never overlap and arrive in order. A function must not throw or jump out of the call. It may call any function of this interface on the session, with no lock of the library held, and may destroy its own subscription with `qvn_subscription_destroy`, which takes effect when it returns; it must not destroy the session. Each call gets the sequence number of the event and a structure valid during the call. The rules of the queue, of replacement and of `lagged` are those of the C++ interface in [sdk.md](sdk.md). The 65th subscription of a session, those of the C++ and HTTP interfaces counted, is refused with `QVN_STATUS_EVENTS_BUSY`.

## Reading a stream

`qvn_stream_read` takes a buffer of at least `QVN_TRANSPORT_PACKET_SIZE` bytes and a wait in milliseconds. It writes whole transport packets whenever the buffer holds that many, and keeps what does not fit for the next read. The `end` it returns is `QVN_STREAM_OPEN` while the stream may give more, `QVN_STREAM_IDLE` when nothing arrived within the wait, and a final end otherwise.

## Plans, chosen carriers and the identity of a channel

`qvn_session_plans_info` gives a snapshot of the plans, read with `qvn_plans_count`, `qvn_plans_get`, `qvn_plans_country` and `qvn_plans_system`. `qvn_carrier_parse` checks a carrier in the grammar of `--carrier` and gives its full spelling, `qvn_session_start_scan_carriers` starts a scan of one to `QVN_SCAN_MOST_CARRIERS` carriers, and `qvn_scan_status` carries the `origin` and the `plan` of the last scan. `qvn_channel_identity_parse`, `qvn_session_find_channel` and `qvn_session_open_channel_by_identity` find and open a channel by its original network, transport stream and service; `qvn_session_find_channel` gives a snapshot of one channel, read as any other.

## Logos

`qvn_session_logo_get` gives a snapshot of the logo of a service, described by `qvn_logo_get_info` with its format, its size, its media type, its version and the bytes, which stay valid until `qvn_logo_destroy`. `qvn_session_logo_set` reads the format from the first bytes of the image and refuses a format other than PNG, JPEG and WebP with `QVN_STATUS_LOGO_UNSUPPORTED` and a full archive with `QVN_STATUS_LOGO_STORE_FULL`; `qvn_session_logo_remove` removes the logo. `qvn_channel` carries `has_logo`, `logo_format`, `logo_size` and `logo_version` at its end.

## The guide of a window

`qvn_session_guide_window` gives a snapshot of the events of one channel in a window of at most fourteen days, read with `qvn_guide_events_count`, `qvn_guide_events_get`, `qvn_guide_events_genre` and `qvn_guide_events_rating`. `qvn_guide_event` gains `running_status`, `series_crid` and `episode_crid` at its end, and so does `qvn_scan_status` its `origin` and `plan`; a program built with the first header keeps working, as the section on structures says.

## Teletext

`qvn_session_teletext_index` and `qvn_session_teletext_page` give the snapshots of what a channel has sent and of one page, read with `qvn_teletext_index_*`, `qvn_teletext_page_info`, `qvn_teletext_page_cell` and, for the 1,000 cells in one call, `qvn_teletext_page_cells`; an address is the magazine times 256 plus the page number, so `0x100` is page 100, and `QVN_TELETEXT_ADDRESS(magazine, page)` makes it. `qvn_session_teletext_subscribe` follows a channel with a function: it is called from a thread of the library, one event at a time and in order, with no lock of the session held, so it may call the library and may destroy its own subscription, which takes effect when it returns. Each event is a `qvn_teletext_event` whose `event_sequence` is the number of the event within its subscription, so a gap between two numbers delivered counts the events replaced while they waited, and whose `sequence` is the number of the change of a `QVN_TELETEXT_EVENT_PAGE_STORED`. A subscription that falls behind by more than 64 events loses the oldest and is told with `QVN_TELETEXT_EVENT_MISSED`, whose `missed` counts the events dropped and adds up when more are dropped while it waits; `QVN_TELETEXT_EVENT_ENDED` is the last event, with its `end_reason`, and the lines of a `QVN_TELETEXT_EVENT_CUE` are valid during the call alone and end with a null pointer after the `line_count` texts. A cue the library cannot make for the subscriber is told as a `QVN_TELETEXT_EVENT_MISSED` with `missed` of one, and a warning goes to the log function. A session serves eight subscriptions to teletext at once and answers `QVN_STATUS_TELETEXT_BUSY` to the ninth. `qvn_teletext_subscription_destroy` from another thread waits for the delivery in progress, and the function is not called again once it returns.
