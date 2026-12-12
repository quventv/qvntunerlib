# C++ SDK

The headers in `include/qvntuner` are the whole public surface. They include the standard library and each other, nothing else; a test refuses a header that reaches further. Installing the library as a package comes with the build of 0.6.0; this page states what the headers promise.

## Requirements

| Item | Guarantee |
|---|---|
| Language | C++23 at the least: the headers use `std::expected`. |
| Compiler | GCC 16.2 on Windows x64 and on Linux. On macOS the payload is built with AppleClang, which the platform requires. Any other compiler is at the risk of the person who uses it. |
| Errors | A function that can fail returns `std::expected` and throws nothing. What a role of the library throws is logged with its cause and comes back as an `Error`, or as the empty value of a function that returns none. Only `std::bad_alloc` can leave a function. |
| Namespace | `qvntuner`. Everything in `qvn` is internal and absent from the installed headers. |

## Headers

| Header | Content |
|---|---|
| `qvntuner/qvntuner.hpp` | The session, its values, its errors and the version. |
| `qvntuner/session.hpp` | `Options`, `LogSink`, `Session`, `ChannelStream`. |
| `qvntuner/types.hpp` | `Channel`, `ScanStatus`, `SignalReading`, `Device` and the enumerations they use. |
| `qvntuner/catalog.hpp` | `BackendCatalog`, which sessions are opened from. |
| `qvntuner/guide.hpp` | `GuideEvent`, `GuideRating`, `ChannelGuide`, `ClockComparison`, `GuideRefreshStatus` and `GuideRefreshOutcome`. |
| `qvntuner/service.hpp` | `ServiceDetails`, `Stream` with its five stream types, and the enumerations of what a service is and carries. |
| `qvntuner/passport.hpp` | `Passport` and the enumerations of what a tuner can do. |
| `qvntuner/devices.hpp` | `DeviceState` and `DeviceConnection`. |
| `qvntuner/tuners.hpp` | `TunerUse`, `TunerOccupancy` and `RecordingLeaseInfo`. |
| `qvntuner/events.hpp` | `Event` with its alternatives, `EventKinds`, `EventSink` and `Subscription`. |
| `qvntuner/health.hpp` | `Health`. |
| `qvntuner/selection.hpp` | `ComponentKind`, `ComponentSelector`, `ComponentSelection` and `OpenOptions`. |
| `qvntuner/error.hpp` | `Error` and `code_of`. |
| `qvntuner/version.hpp` | `version()`. |
| `qvntuner/server.hpp` | `Server`, `ServerOptions`, `DiscoveryOptions` and `SatIpOptions`, in the `qvntuner::server` component. |
| `qvntuner/export.hpp` | `QVNTUNER_API`. |

## Installing and finding the library

`cmake --install <build> --prefix <folder>` installs the shared library with its import library, the archives of the C++ interface, every header of `include/qvntuner` and the files that find them: `qvntunerConfig.cmake`, its version file and `qvntuner.pc`. A project finds the package with `find_package(qvntuner CONFIG REQUIRED)`; the version file accepts any version of the same major number. Three targets come with it: `qvntuner::c_api`, the shared library with the C interface, which is the one surface that is stable in binary; `qvntuner::qvntuner`, the session and the catalog of the C++ interface; and `qvntuner::server`, the component of `qvntuner/server.hpp`, which `find_package(qvntuner CONFIG REQUIRED COMPONENTS server)` names. The C++ interface is stable in source for the compiler that built the archives, which is GCC 16.2 for the packages that are guaranteed; it exports no symbol from the shared library, so a program of another compiler uses the C interface. The packages that the archives link (`spdlog`, `nlohmann_json`, `httplib` and `unofficial-live555`) are found by `find_package` itself. Where an archive links TSDuck, which is the build on Linux, the package installs `FindTSDuck.cmake` in `lib/cmake/qvntuner/modules`, its configuration asks for TSDuck 3.45 or later through it, and the program that uses the archives needs TSDuck installed as the build does (`TSDUCK` in the environment names its folder when it is not in a default place). The bridges to TSDuck and SAT>IP, which Windows and macOS need, are installed with the shared library (`bin` on Windows, `lib` on macOS) and are loaded from the folder of the module that holds the code: for the shared library that is its own folder, for a program that links the archives it is the folder of the program. Such a program copies the bridges beside itself; the package gives their folder as `qvntuner_BRIDGE_DIR` and every file to copy, the libraries and the configuration files of TSDuck included, as `qvntuner_BRIDGE_FILES`. On Windows the install holds the TSDuck libraries the bridge needs beside it, and the files are the ones the build stages beside its own programs; with a MinGW build it also copies beside the shared library every DLL that library imports (the compiler runtime and `libhdhomerun`), by the script that stages them for the host, and the package lists the folder as `qvntuner_RUNTIME_FILES`. That list is every `*.dll`, `ts*.names` and `ts*.xml` file of the folder of the bridges, so a package installed into a prefix that other packages share also lists their files there; install the package into a prefix of its own. On macOS the bridge is installed as the build made it, with the search path for the TSDuck libraries that the build gave it, so TSDuck must stand where the build found it; the libraries of TSDuck are not copied by the install, and a release package that carries them is made by the packaging scripts. On Linux the shared library carries `$ORIGIN` and the folders outside the build tree of the libraries it was linked with (TSDuck, for one) in its search path, so the shared libraries installed beside it (`libhdhomerun`) and TSDuck are found; a test reads the search path of the installed library and refuses a folder of the tree that built it. A catalog that cannot load a bridge says why, as a warning, to the sink of the session it opens: `Options::log`.

`pkg-config --cflags --libs qvntuner` gives the flags of the C interface. `cmake --build <build> --target docs` writes the documentation of the public headers with Doxygen into `<build>/docs/html`, and a public name, parameter or return value without a comment is an error. Without Doxygen the configuration says so and goes on, unless `QVN_REQUIRE_DOCS` is on, which the `hardened` preset sets and which stops the configuration instead. `ctest -R package` installs the build into a folder, then builds and runs a project outside the tree that finds the package, in C and in C++, and builds the documentation. The C++ program of that project opens a session on a recording it writes, starts a server on `127.0.0.1` with free ports and reads the ports back, so the archives, their dependencies and the order they are linked in are run, not only linked; a catalog that holds no backend for a recording fails the case.

## Moved-from objects

A `Session`, a `ChannelStream`, a `RecordingLease` or a `Server` that was moved from may only be destroyed or assigned to. Any other call on it fails a precondition and ends the program; the check is in every build. A function with a precondition is not `noexcept`, since a violation must be observable by a handler that throws; `noexcept` stays on destructors and moves.

## Threads

| Member | Rule |
|---|---|
| Every function of `Session` except the destructor and the move operations | May be called from any thread at the same time as any other. |
| Destructor and move operations of `Session` | Must not overlap another call on the same session. |
| `ChannelStream::read` | One thread at a time on one stream; separate streams are independent. |
| `EventSink::deliver` | Called from a thread of the library, one for each subscription; two calls of one subscription never overlap. |
| `Subscription::cancel` | From any thread; from another thread than the delivery one it returns after the delivery under way has returned. |
| `LogSink::write` | Called from any thread of the library, so an implementation must be safe for concurrent use. At most five lines a minute reach it for one place of the code and one level. |
| `Server` | Started and destroyed from one thread; its frontends serve requests on threads of their own. |

## Lifetimes

| What | When its session is destroyed |
|---|---|
| A running scan | Stopped. |
| A running refresh of the guide | Stopped. |
| An open `ChannelStream` | Ended: `read` gives `StreamEnd::source_ended`. The stream may be read and destroyed after the session. |
| A `Subscription` | Void: no event follows, and cancelling it is not an error. |
| A `RecordingLease` | Void. Nothing releases it, as its tuner went with the session. |
| A `Server` over it | Keeps serving: the server holds the state of the session. The scan stops, the streams end and the device closes when the last of the two is gone. |

## Reading a stream

`ChannelStream::read(into, wait)` writes into a buffer the caller keeps, which holds at least one transport packet of 188 bytes, and returns the number of bytes written: a whole number of packets whenever the buffer holds that many. What does not fit stays for the next read. Once the buffers of the library have grown, a steady stream makes no allocation per read, and each byte is copied once. `read(wait)` makes a buffer for the call, of at most 24064 bytes, and is the form for code that does not care. A read that waits returns at once when the session ends or the stream is destroyed; there is no polling interval.

## Functions that answer empty on a fault

A fault of an internal role is written at error level with its cause. These functions then answer an empty value, which reads the same as an honest empty one: `channels` an empty line-up, `lineup_origin` `empty`, `scan_status` the status of a scan that never ran, `plans` no plan, `signal` an entry with no reading, `guide_refresh_status` the status of a refresh that never ran. `guide_xmltv` and `guide_now` are the exceptions: they answer `Error::tuner_failed`, since a caller that replaces its own guide with the answer must not do so on a fault.

## The guide as values

`guide_now` answers one `ChannelGuide` for each channel of the line-up, in its order: the event on the air and the one that follows, as `GuideEvent` values with their times in universal time (`std::chrono::sys_seconds`), their texts, the names of their main genres, each once, and the ratings that name an age. An empty list is an empty line-up and an entry with no `now` and no `next` is a channel the guide holds nothing for at this instant; neither is a failure. `clock_check` answers how the clock of the machine stood against the time a multiplex broadcast, or nothing while no time table has been read, and cannot fail; a skew of more than two minutes either way is `suspect`.

## The description of a service

Each `Channel` carries `details`, a `ServiceDetails`: its `kind` (television, radio, data or unclassified), the `service_type` the network announces, the `provider`, whether it is `scrambled`, whether it is `high_definition`, and its `streams`. A field that the tables did not give is empty and not a guess: a channel read before its service description table has no type, and one whose programme map was not read has no list of streams, which is not an empty list. A `Stream` is a `std::variant` of `VideoStream`, `AudioStream`, `SubtitleStream`, `TeletextStream` and `DataStream`, each holding its packet identifier and what its kind says (the codec, the language as three letters, the purpose, the pages). The variant is closed: a new kind of stream comes with a version of the library that says so, and a caller that visits it without a branch for each alternative is told by its compiler. The HTTP interface gives the same fields on `GET /api/v1/channels/<number>`. What the tables carry and where they come from is in [guide.md](guide.md).

## The refresh of the guide

`start_guide_refresh` starts a refresh on a thread of its own and returns at once: the event tables of each carrier of the line-up are read in turn, on a tuner nobody holds, which a viewer, a recording or a scan may take at any moment and the refresh then lets go. It returns `Error::guide_refresh_running` when one is running, `Error::guide_refresh_empty_lineup` when the line-up names no carrier and `Error::guide_refresh_worker_unavailable` when the thread could not be made. `guide_refresh_status` says where it stands (`running`, the carriers `total`, `visited` and `skipped`, the `events` the guide holds, how the last one ended as a `GuideRefreshOutcome`, and the `refusal` of the last start), and `stop_guide_refresh` asks it to stop without waiting. Destroying the session stops it. A session and a host that serves the same line-up each run their own refresh: they share nothing.

## Devices, tuners and leases

`devices()` lists the devices in an order that holds for the life of the session. Each `Device` carries a `state` and a `connection`; a device the system stops listing stays at its position with `DeviceState::removed` and takes the position back when it is connected again, so a program that keeps an ordinal keeps pointing at the same unit. `passport(ordinal)` of a removed device answers `Error::tuner_gone`. The passport carries the same `state` and `connection`.

`Session::passport_document(ordinal)` reads what a tuner can do, as `passport` does, and writes it as the compact JSON document of version 1 that `GET /api/v1/devices/<n>/capabilities` serves.

`tuners()` answers one `TunerOccupancy` for each tuner: what holds it (`TunerUse`), the channel, the viewers and leases on it, and the bytes and continuity errors of its current multiplex. It reads the state of the session and never asks a tuner. `recording_leases()` lists the leases that are held, with their identifiers, and answers `Error::recording_disabled` when the session offers none; `take_recording`, `open_recording` and `RecordingLease::release` are as before.

`health()` answers a `Health`: how the line-up came to be, why the last start of a scan was refused, and how many lines the log failed to write. It asks no tuner and cannot fail.

## Choosing the components of a stream

`open_channel(number, options)` and `open_recording(lease, options)` take an `OpenOptions` whose `selection` is a `ComponentSelection`: all components by default, or one to sixteen `ComponentSelector` values, each a kind (`video`, `audio`, `subtitle`, `teletext`, `data`) with an optional language of three lowercase letters and an optional packet identifier from 0x0010 to 0x1FFE. `ComponentSelection::make` and `ComponentSelection::parse` check the list and answer `Error::invalid_component_selection`, so a function that takes a selection is never handed one it would refuse. The filter acts for each viewer after the multiplex is shared: viewers of one multiplex with different selections use one tuner. The stream carries the table of programmes, the map of the programme rewritten with the components kept, and their packets; the packet identifier of the programme clock is always delivered, and when its component is not kept it carries packets of the clock alone. A selector that matches nothing is not an error. `ChannelStream::components()` lists what the stream delivers now, as `Stream` values, and follows the programme map when the source changes it while the stream is open, applying the selection to the new map and changing the version of the rewritten one. It is empty until the tables of the multiplex have named the service. The text form, `video,audio:ita,subtitle:eng@0x0301`, is the one the HTTP interface takes in `components=`.

## The signal probe

`start_probe(carrier)` tunes a free tuner to a carrier, in the form the option `--carrier` takes, and answers the index of the tuner. While the probe runs, `signal()` gives the reading of that tuner with `SignalReading::probe` set. A viewer, a recording lease, a scan or a refresh of the guide takes the tuner from the probe at once; the probe ends by itself five minutes after the last read of the signal, whoever made it. `stop_probe()` gives it up without waiting. A carrier the tuner cannot lock to is not a refusal: the readings say `locked` false, which is what a person pointing an antenna wants to watch.

## Events

`subscribe(sink, kinds)` connects an `EventSink` to the events of the session and answers a `Subscription`, which disconnects when it is destroyed. An `Event` is a sequence number and a `std::variant` of closed alternatives (`ScanEvent`, `LineupEvent`, `DeviceEvent`, `GuideUpdateEvent`, `LeaseEvent`, `TunerEvent`, `LaggedEvent` and `EndedEvent`), so a visitor without a branch for each is told by its compiler when a version adds one. The sink is a `Sink<TEvent>` and `Subscription` is one type for every kind of event the library delivers; `EventSink` is `Sink<Event>`. The library calls the sink from a thread of its own, one for each subscription: events of one subscription arrive in order and never at the same time. The events are told from a reading of the session that is made four times a second, the devices once in two seconds, so a change shorter than a reading, or a scan that ends and another that begins between two readings, may tell one event or none: an event says that the state changed, and a program that needs the state reads it. When the session is destroyed the sink receives one `EndedEvent`, last, unless its subscription was cancelled. The queue of a subscription holds 64 events. A progress event is replaced by a newer one of the same kind and subject while it waits; an event that states a fact is queued; when the queue is full it is emptied and one `LaggedEvent` takes its place, after which the program reads the state it follows. The sequence grows by one for each event made, so a gap counts the events replaced. A sink may call any function of the session and may cancel its own subscription, which takes effect when it returns; it must not destroy the session. A lease event names no identifier. A session serves at most 64 subscriptions at once, those of the HTTP interface and of the C interface included, and the 65th gets `Error::events_busy`, which is also what a subscription gets when the system cannot make the thread that serves it. Events that come from a change of state, which are those of a scan, of the line-up, of the guide, of a tuner and of a device, are read from the session by one thread that runs only while a subscription exists: a change reaches the sink within 250 milliseconds, and a change of a device within two seconds, since the machine is asked what it lists at that pace; the events of a lease are made when the lease changes. `EventKinds::all()` is built from `event_kind_count`, which `code_of(EventKind)` fixes, and a check ties each `EventKind` to its alternative of `EventBody`, so a kind added without its event does not compile.

`subscribe_to<TBody>(sink)` connects a `Sink<TBody>` of one kind of event instead, and delivers only that kind: `LaggedEvent` and `EndedEvent` go to the adapter, which drops them, so a sink of one kind never learns of a loss or of the end.

## Options

`Options::lock_wait` is more than zero and at most sixty seconds; any other value is `Error::invalid_option`. A session is opened from a `BackendCatalog`, in the next section.

## Opening a session

`BackendCatalog` holds the ways of receiving this build brings. `names()` lists them in alphabetical order and `holds(name)` says whether one is there; these are the values `Options::backend` takes, since the one registry answers both. `open(options)` makes the backend the options name and a session over it: with the data folder, the plan table, the sink of the caller (behind a cap of five lines a minute for one place of the code and one level), the probe of the platform and the clocks of the system. It answers `Error::invalid_option` for an option out of range, before any backend is made, `Error::unknown_backend` for a name the catalog does not hold, `Error::backend_unavailable` for a backend that could not be made or has no tuner, and `Error::unknown_plan` or `Error::invalid_plan_table` for the plan the options name. Making a catalog opens no device, copies share what the first holds, and a catalog that was moved from may only be destroyed or assigned to.

## Server options

`ServerOptions::token` is empty, which refuses every request that changes the device, or at least sixteen characters. The HDHomeRun and native ports are distinct unless both are zero. The backend has from one to 255 tuners, which a discovery answer can name. `ServerOptions::discovery` answers discovery requests on the address of `DiscoveryOptions::address`, `0.0.0.0` by default, so a request that must stay on this machine names a loopback address; with `ServerOptions::satip` set it also announces the SAT>IP device, which is the one switch for both. Anything else is `Error::invalid_option`.

The native interface of a server serves every route [native-api.md](native-api.md) describes: the line-up, the guide and its refresh, the passports of the devices where the platform reads them, and the teletext of the channels. The refresh it starts is the refresh `Session::start_guide_refresh` starts, so the two never run at once.

## Errors

`Error` lists every refusal and failure of the library. Values are only added, never renamed, removed or renumbered, so a `switch` without a default label keeps compiling until its compiler says a value is missing. `code_of` gives the stable code of a value, the one the HTTP interface writes in its refusals (`tuner.busy`, `scan.already_running`, `band_plan.unknown_plan`).

## Plans, chosen carriers and the identity of a channel

`Session::plan_infos` lists the plans of the plan table as `PlanInfo`: the name a scan asks for, a stable English `title`, the ISO 3166-1 alpha-2 `countries` the plan covers, the systems it tries, the number of carrier groups and the longest a scan of it takes when nothing locks. The library does not translate a country. `Session::start_scan(const ScanRequest&)` takes a `ConfiguredPlan`, a `NamedPlan` or `ChosenCarriers`: a variant, so a request that names a plan and carriers at once cannot be written. `CarrierSpec::parse` checks a carrier in the grammar of `--carrier` and returns `Error::invalid_carrier` outside it; `ChosenCarriers::make` refuses an empty list, more than 64 carriers and a repeated tuning. `ScanStatus::origin` and `ScanStatus::plan` say what the last scan was asked to visit. `Session::find_channel` and `Session::open_channel` take a `ChannelIdentity`, the original network, the transport stream and the service, which a scan does not change; `parse_channel_identity` reads the text `<onid>.<tsid>.<sid>`.

`Session::stop_scan` asks the running scan to stop and returns without waiting for it; it does nothing when no scan can be stopped, and `scan_status` says how the scan ended.

## Logos

`Session::channel_logo`, `Session::set_channel_logo` and `Session::remove_channel_logo` keep one logo for each service in an archive keyed by the identity of the service, so a logo survives every scan and may be set before the service is in the line-up. The broadcast carries no logo; the caller supplies the images. `set_channel_logo` takes the bytes and reads the format from their first bytes: PNG, JPEG and WebP are kept, SVG is refused whatever its name says since it can hold a script, an image of more than `max_logo_bytes` is `Error::logo_too_large`, and an archive of `max_logos` logos for other services refuses another with `Error::logo_store_full` instead of dropping one; a logo of a service that left the line-up stays until `remove_channel_logo` removes it. With a data folder the image is a file of that folder written so that a reader never sees half of it; without one the archive lives in memory. `Channel::logo` carries the `LogoInfo` of a channel, whose `version` changes whenever the image does.

## The guide of a window

`Session::guide_window` lists the events of one channel that overlap a window of at most fourteen days, ordered by start time; an empty list is a channel the guide holds nothing for. `GuideEvent` carries `series_crid` and `episode_crid`, empty when the broadcaster gives none, and `running_status`.

## Teletext

`Session::teletext_pages` lists what a channel has sent, `Session::teletext_page` gives the latest transmission of a page or of one of its sub-codes, and both may wait up to ten seconds for a page to arrive. The first request for a channel opens its teletext, which tunes a tuner when none is on its multiplex; a session keeps the channel for 30 seconds after its last user and at most two channels are open at once, so `Error::teletext_session_limit` is an answer to expect. `Session::teletext_subscribe` follows a channel with a `Sink<TeletextEvent>`: `TeletextPageChanges` delivers a `TeletextPageStored` for each page stored, `TeletextSubtitleCues` delivers the subtitles of one page as `TeletextCueShown`. The sink is a `Sink<TeletextEvent>` and the subscription is the `Subscription` of the events of a session, so the delivery is the one `Sink` describes: a thread for each subscription, events in order and one at a time, no lock of the session held, a queue of 64 events that is emptied in favour of one `TeletextMissed` when the sink falls behind, and `TeletextEnded` last and once. Each `TeletextEvent` carries a `sequence`, the number of the event within its subscription, which grows by one for every event the library makes for it, so a gap between two numbers delivered counts the events replaced while they waited: a page stored again replaces the pending event of the same transmission, and `TeletextPageStored::change` is the number of the change of the channel, the one `TeletextIndex::sequence` counts. `TeletextMissed::missed` counts the events dropped when the queue overflowed and adds up when more are dropped while it waits; the event that follows it carries the next number. `TeletextEnded::reason` is `source_ended` when the channel is lost, `too_slow` when its stream fell behind and was cut off, `silent` when it sent nothing for longer than the patience of the session, `stopped` when the session is destroyed or stopped and `failed` when reading or decoding failed. A subscription is cancelled or destroyed from the sink or from another thread, and the sink is not called again once that returns. A session serves at most eight subscriptions to teletext at once and answers `Error::teletext_busy` to the ninth; a server answers it too when it already holds the streams or the waits it allows.

`TeletextAddress::from_parts(magazine, page)` makes the address of a page from a magazine from 1 to 8 and a page number from 0x00 to 0xFF, and `TeletextAddress::from_label` reads the label of three characters, a digit from 1 to 8 and two hexadecimal digits in either case; both answer nothing for what is not an address. A sub-code past 0x3F7F names no page: `teletext_page` answers `Error::teletext_page_unknown` for it before it opens the channel.
