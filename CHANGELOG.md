# Changelog

All notable changes to qvntuner are documented in this file. Versions follow Semantic Versioning. The native HTTP interface retains its independent API version.

## [Unreleased]

### Fixed
- State what the entry of 1.2.0 overstates: the scan status of the C++ and C interfaces carries no issues, so a carrier refused as `tuner.no_service_table` reaches a program through `GET /scan` `issues[]` alone, although `Error::no_service_table` and status 41 are defined; on Windows the warning of the refusal carries no packet counts, since the TSDuck bridge writes no diagnostics of its own.

## [1.2.0] - 2026-12-16

### Added
- Add the workflow Native on hosted runners, started by hand, which builds and tests one revision on the GitHub hosted runners of the six platforms and publishes nothing.
- Name a carrier whose packets arrived and gave no service table: `tuner.no_service_table` among the issues of a scan, `Error::no_service_table` and `QVN_STATUS_NO_SERVICE_TABLE` (41, interface 1.2), where such a carrier read `tuner.no_signal` like one without signal. The warning of the refusal counts the packets received and those flagged as errors. A carrier without a programme table is told the same way when its packets arrived.

### Changed
- Register the check of the exports of the library on Windows only where objdump is GNU objdump: the Arm64 environment carries LLVM's, whose export table the check does not read, and the case failed on every export.

## [1.1.5] - 2026-12-15

### Added
- Count the packets that arrive flagged as errors: `flaggedPackets` in `GET /tuners`, `flagged_packets` in `qvntuner::TunerOccupancy` and in `qvn_tuner` (a field appended, read by a caller whose `struct_size` covers it), and an information line at the end of a reception that delivered flagged or out-of-sequence packets. A USB bridge that reports overflows of its driver or bytes it discarded is now a warning of the reception.

### Changed
- Host the macOS tuner driver qvnusbdvblib 0.3.3 in the macOS packages, built from its revision e7762cc, which refuses a control request and an isochronous transfer that outsize their buffer and a length no int can hold, and closes only the device files that a failed open reached.
- Name a removed tuner when a channel is opened: `/auto/v<number>` and the recording leases answer 503 `{"code":"tuner.gone"}` and `Session::open_channel` gives `Error::tuner_gone`, where they gave `tuner.failed` and `Error::tuner_failed`.

### Fixed
- Name the parameters of the comparison of event kinds, so that the documentation of the public interface builds with Doxygen 1.10, which refused a parameter that the function did not name.
- Name the code of every refusal of a viewer at `/auto/v<number>`: a channel that did not lock (`tuner.no_signal`), a tuner that failed (`tuner.failed`), busy tuners (`tuner.busy`) and an unknown channel (`channel.unknown`) answered an empty body, so a client could not tell a fade from a fault. The statuses and the `X-HDHomeRun-Error` header are unchanged, and one class, `ChannelRefusalDocuments`, now writes the answer to a viewer and to a recording lease.
- Name an absent tuner when a channel is opened on Linux: with the adapter unplugged, TSDuck reports `unknown tuner ":0"`, which answered `tuner.failed`; it now answers `tuner.gone`. A device that failed while it was away is listed `ready` when it returns instead of `error`.
- Close the tuners a listing opens: the inventory of devices and the resolution of a device name left one frontend open for each tuner and each call on Linux, so a host that was asked for its devices once a second held tens of descriptors, and the kernel does not finish the removal of an unplugged DVB device while one is open.
- End a read blocked on a removed tuner under Linux: the build takes TSDuck from the fork rebased on its upstream (version 3.47 in development), whose receive timeout is a timer aimed at the thread that reads; a timer to the process was not always received by it, so the read on the device never returned and the stream stayed open.
- Read the teletext of a channel whose line-up holds no components from the programme map of its stream: such a channel answered `teletext.absent` although it carries teletext. `teletext.absent` now means the map lists none; `tuner.no_signal` means no map came within the open wait or the stream ended first.
- Log a failed stream through the Windows bridge at the level of its failure: since 1.1.4 the text of the failure carries what TSDuck said after its code, and the proxy read the whole text as a code, so a busy tuner, a fade or a removed device were logged at Error. The text is written and read by one value object, `FailureText`.
- Free a viewer waiting for a tuner whose start throws: the viewer waited for ever on a reception left in the starting phase. The waiting viewers now open a new reception and the exception still reaches the viewer that asked.
- Refuse an octet with a leading zero in `--listen`: a resolver may read `010.0.0.1` as octal and bind 8.0.0.1.
- Close the tuners the TSDuck fork lists to find a device by its description: the fork left one frontend open for each tuner of the machine on each such open. The pin names the fork commit that closes them.
- Classify the service types and the sound of EN 300 468 that were left unclassified: service types 0x07, 0x1D, 0x1E and 0x20 read as unknown instead of radio or television, and an AC-4 sound carried by the extension descriptor (tag 0x7F, extension 0x15) read as data.
- Read the stream types of the line-up from the table of the programme map: DTS (0x82, 0x85, 0x86), the other picture types and MPEG-4 audio read as data in the line-up and as a picture or a sound in a stream.

## [1.1.4] - 2026-12-15

### Fixed
- Give a tuner on Linux the vendor and product identifiers of its USB device: the inventory read them through TSDuck on Windows only, so `GET /devices` on Linux listed a tuner with neither and with no USB link. They are now read from the class folder of the DVB interface in the kernel, from the device itself or from the parent of its interface.

### Changed
- Tell the log the words TSDuck gave when it refused a carrier or ended a stream, after the code of the failure, so that a `tuner.failed` names its cause: a refusal of a carrier at error level when the cause is not one the library knows, at debug level otherwise, and an ended stream at the level of its code.
- Let the packet input wait on a clock it is given, the system clock by default, so that its tests of a window of tens of milliseconds run on a simulated clock and take no real time.

### Verified
- Read the positions of the control bits C4 to C14 and of the sub-code of a page header against clause 9.3.1 of ETSI EN 300 706 V1.2.1 (the order of the three option bits in a designation, which the standard states by position only, stays as the 7-bit value of table 32 gives it), and the layout of the SES1 announcement of SAT>IP against a client that decodes it (packet type, name, identifier and string length, the fields `ver`, `src` and `tuner` with their ranges 0 to 255, 0 or 1, and 0 to 15); none differs.

## [1.1.3] - 2026-12-12

### Fixed
- Receive on Linux when no `--device` is given: the position `:0` that the host names then, and an empty name, reached TSDuck, which knows device paths only there, so every scan, probe and stream ended with `tuner.failed`.

### Changed
- Host the macOS tuner driver qvnusbdvblib 0.3.2 in the macOS packages, built from its revision b3692b6, which fixes the choice of an alternate interface setting and a write past the end of a resubmitted transfer in its hosted kernel code.
- Write a line in the log for each refusal that the SAT>IP server and the USB bridge answered without one, a warning for a stream that the bridge closed for a reason the library does not know, and a debug line when an SSDP announcement does not leave the machine.
- Write every refusal that a busy tuner causes at info level, which the frontends, the SAT>IP session and the TSDuck tuner wrote as a warning and the teletext routes and the probe as debug.

## [1.1.2] - 2026-12-12

### Fixed
- Wake the reader of the events of a session whenever a subscription is made, whoever made it: the stream of GET /events of a server subscribed to the bus directly and never woke it, so it answered with its greeting and keep-alives and no scan, line-up, device, guide or tuner event. The bus now tells one observer of every subscription it admits, which wakes the reader, and Session::subscribe no longer does it by itself.
- Answer a read of the logo of a channel with `Cache-Control: no-cache` in place of `max-age=86400`: the address is the same for every version of the image, so a browser or a proxy kept the old one for a day after a replacement or a removal; the entity tag now decides at each use, and a read that holds the old tag gets the new image.
- Write at debug level, no longer at info or warning, the refusal of a logo and the refusal of chosen carriers that the input of a caller caused, so a client that sends a wrong image does not fill the log of the host.
- Write one warning at the end of a scan through the HDHomeRun, SAT>IP or TSDuck tuner, with how many carriers gave services and no programme map, in place of one warning for each such carrier, which a plan of fifty carriers repeated fifty times.
- Tell an entry of a content identifier descriptor whose location is reserved apart from one that ended inside its bytes: the first is left out with a warning of its own, `event.crid_reserved`, and is no longer counted as a cut descriptor.
- Keep, when a service has the image of a logo in two formats, as can follow a replacement that could not remove the old file, the one written last, so that a restart no longer shows the old image.
- Compute the version of a logo from its image when the logo is first asked for, outside the lock of the archive, or when it is set, and keep it until the logo changes, so that opening an archive of 2,048 logos reads no image and no later question reads one.
- Refuse a window of the guide whose ends lie at the limits of the 64-bit range as `guide.invalid_window`: the length of the window was a signed subtraction that overflowed for a pair such as the lowest and the highest instant, through `Session::guide_window` and `qvn_session_guide_window`.
- Leave the queue of events of a subscription as it was when its end cannot be queued: it was marked ended and had taken the number of the end though none was queued, so a second attempt was refused as already done.
- Take the version of a logo from the image just read at each read, so that a logo replaced in its storage by an image of the same size no longer gets the old version with the new bytes, as a read made while the logo was set could also return.
- Ask again for a logo that was replaced by an image of another format while its image was read, in place of answering that the logo is absent; a read that meets 64 replacements in a row answers `tuner.failed` with a warning, `logo.contended`, and never that the logo is absent.
- Keep a reading of the session as the baseline of the watcher of events before its events are published, so that a publisher that throws midway repeats none of them at the next reading.
- Open a channel by the identity of its service from one reading of the line-up: a scan that renumbered the line-up between the search of the service and the opening of its number made `Session::open_channel(const ChannelIdentity&)` and `qvn_session_open_channel_by_identity` open another service.
- Answer a request body over the limit of any route other than the logo with the document `{"code":"request.too_large"}`, where it answered the status 413 and no body.
- Refuse a window of the guide whose `from` or `to` is given twice as `guide.invalid_window`, where the first value was taken and the other ignored.
- Read and write the image of a logo outside the lock that guards the table of the archive, so that a slow disk delays no other question about a logo; setting and removing take turns on a second lock, which keeps the count of logos exact.
- Drop from the archive a logo whose image is gone from its storage when the first question about it finds that, where it kept its place among the 2,048 and was read again at each question.
- Leave out of the debug line that ends a carrier scan the times of the first service and of the last change when the scan found no service, where it wrote -1 in their place.
- Read the events of one channel from the guide store by service, which the store keeps in order, so that a window of the guide no longer walks the events of every channel under the lock of the store.
- Give `tools/measure-scan-window.ps1` the arguments of the host quoted, so that a device name or a data folder with spaces reaches it whole, hand the host the token in `QVNTUNER_TOKEN`, wait for the host to end before removing its data folder, and remove the temporary log after the report.

### Changed
- Answer a request for a teletext page whose sub-code is past 0x3F7F as `teletext.page_unknown` at once, on the HTTP interface, the C++ interface and the C interface alike: the HTTP interface opened the channel and waited for a page that cannot exist, and `qvn_session_teletext_page` answered `QVN_STATUS_INVALID_ARGUMENT` and read a sub-code of more than 16 bits as its low bits.
- Leave out of the page cache of a channel a page of a magazine outside 1 to 8 or of a sub-code past 0x3F7F, which no stream carries, and write a warning for it, so that the changes of the cache name only pages that can be.
- Cut the magazine and the page number that `QVN_TELETEXT_ADDRESS` takes to their own bits, so that a page number above 255 no longer changes the magazine.
- Tell a subtitle that the library could not make for a subscriber to the teletext as a `QVN_TELETEXT_EVENT_MISSED`, in place of dropping it without a word.
- Name a USB device by its serial number only when the number is printable ASCII, has no colon and holds at most 64 characters, and write the warning about a place or a serial number that is not well formed once for the backend, in place of every listing.
- End the array of lines of a teletext cue with a null pointer, so that `lines[line_count]` is null: it was left as it was allocated. The cue that cannot be allocated is now also warned of through the log function of the session, and `qvn_teletext_index_subcode` leaves zero in its output when it refuses a call, as the other functions of the C interface do.
- Name the colours of a teletext cell `QVN_TELETEXT_COLOUR_*` and the last sub-code `QVN_TELETEXT_LAST_SUBCODE`, and refuse to build when a colour, a cell flag or the size of the grid in the C++ and the C interface differ.
- Make the examples refuse an option given twice, an option that is not known and a value that is another option, answer `--help` before any other check, write the times of the guide in the time zone of the machine, and wait for a scan with a limit when it never begins; the example `logo` no longer replaces a logo the service already has.
- Make the C examples share one opening of a session (`examples/c/example_session.h`), wait for a scan to begin for at most ten seconds and end with its outcome, name a channel, a component or a plan that cannot be read, and the example `guide_refresh` wait for the refresh to begin and end non-zero when it never did; `find_channel` validates its arguments before it opens the session, and it and `stream_to_file` read through one function that ends the last read with the time that remains.

## [1.1.1] - 2026-12-12

### Added
- Write at debug level, for each carrier a scan through the HDHomeRun or SAT>IP tuner gathers, what ended the gathering, how long it took, how many services were decoded and when the services and their programme maps last grew; `tools/measure-scan-window.ps1` reads these lines and reports whether the fixed gathering window of four seconds suits the carriers of a place.

### Changed
- Host the USB tuner driver of version 0.3.1 in the macOS packages, built from its revision 573e077, which writes a warning when a device states a serial number that it cannot give and documents how a program makes the identity of a device from the information of the bridge. The package still runs the driver and refuses one that says another version than the one the script names.

### Fixed
- Refuse, in the choice of the components of a stream, a class or a kind that the enumeration does not name, which a cast could build: it reached an unreachable branch, or was accepted and written as "unknown", a word the reader of the choice refuses.
- Stop the signal probe without joining its own thread when a stop comes from that thread, and refuse a start that comes from it as `tuner.busy`: a thread cannot join itself, and under the thread sanitizer the attempt ended the process.

## [1.1.0] - 2026-12-12

### Added
- List the plans of the plan table with their stable English title, the ISO 3166-1 alpha-2 codes of the countries they cover, their systems, their carrier groups and the longest a scan of each takes when nothing locks: `GET /scan/plans`, `Session::plan_infos` and `qvn_session_plans_info`.
- Scan carriers the caller chose, up to 64, in the grammar of `--carrier`: `POST /scan` with `carriers`, `Session::start_scan(const ScanRequest&)`, `CarrierSpec::parse` and `qvn_session_start_scan_carriers`; the status of a scan says what it was asked to visit.
- Give each guide event the CRID of its series and of its episode and the running status the broadcaster states, and list the events of one channel in a window of up to fourteen days: `GET /guide?channel=<n>&from=<unix>&to=<unix>`, `Session::guide_window` and `qvn_session_guide_window`.
- Find and open a channel by the identity of its service, which a scan does not change: `GET /channels?service=<onid>.<tsid>.<sid>`, `Session::find_channel`, `Session::open_channel(const ChannelIdentity&)` and `qvn_session_find_channel`.
- Keep a logo for each service in an archive keyed by its identity, which a scan does not change, and supply it to clients with the line-up: ``Session::channel_logo``, ``set_channel_logo`` and ``remove_channel_logo``, ``GET``, ``PUT`` and ``DELETE`` on ``/channels/<number>/logo`` and ``qvn_session_logo_get``, ``qvn_session_logo_set`` and ``qvn_session_logo_remove``; only PNG, JPEG and WebP are kept, as their first bytes tell, up to 256 KiB each.
- Read the teletext of a channel from the C++ and the C interfaces as the HTTP interface serves it: the list of pages, one page or sub-code with a wait, and a subscription to the pages stored and to the subtitles of a page.
- Give each device a `state` (`ready`, `tuning`, `locked`, `removed`, `error`) and a `connection` (`usb`, `network`, `pcie`, `unknown`) in the list of devices, `GET /devices`, the passport and `qvn_device`, and keep a device the system stops listing at its position with the state `removed` until it is connected again.
- Report what holds each tuner with the bytes and the continuity errors of its multiplex: `GET /tuners`, `Session::tuners` and `qvn_session_tuners`.
- Add the signal probe for pointing an antenna: `POST` and `DELETE /signal/probe`, `Session::start_probe` and `qvn_session_start_probe`, whose readings carry `probe`.
- Add events without polling: `GET /events` as a stream of server-sent events, `Session::subscribe` with `Sink<TEvent>` and `Subscription`, and `qvn_session_subscribe` with `qvn_event_callbacks`; a slow reader gets a `lagged` event and the end of the session an `ended` one.
- Bring devices, passports, recording leases, the list of leases, health and the server into the C interface and the list of leases and health into the C++ one, as `qvn_session_devices`, `qvn_session_passport`, `qvn_session_take_recording`, `qvn_session_recording_leases`, `qvn_session_health` and `qvn_server_start`.
- Let a viewer choose the components of a stream: `ComponentSelection` and `OpenOptions` for `open_channel` and `open_recording`, `ChannelStream::components`, `?components=` on `/auto/v<number>`, and `qvn_session_open_channel_ex` with `qvn_stream_components`. The filter runs for each viewer after the multiplex is shared, so viewers with different selections still use one tuner.
- Refuse a surface that lacks a capability another has, with a check that compares the routes of the HTTP interface, the members of the C++ interface and the exports of the C interface with `tests/architecture/surface_parity.txt`.
- Add the examples `plans`, `chosen_carriers`, `find_channel`, `guide_window` and `logo`, and the C example `list_plans`, one for each capability of this version that a program of its own may use.

### Changed
- Answer `channel.unknown`, in place of `teletext.absent`, on every teletext route and call for a channel the line-up does not hold; `teletext.absent` now says only that the channel exists and carries no teletext.
- Give each entry of the line-up and each channel the member `logo`, `null` or `{version, contentType}`, each scan status the members `origin` and `plan`, and each guide event the members `seriesCrid`, `episodeCrid` and `runningStatus`, with the CRIDs also in the XMLTV guide as `episode-num` of the systems `crid-series` and `crid`.
- Refuse a request that declares a transfer coding instead of a length with 411 `request.length_required`, and refuse a body longer than its route allows from its declared length before it is read: 64 KiB, and 256 KiB for the image of a logo.
- Raise the minor version of the C interface and add the fields of the new capabilities at the end of `qvn_channel`, `qvn_scan_status` and `qvn_guide_event`, as the rules of stability allow.
- Package the macOS tuner driver `qvnusbdvb` 0.3.0 in place of 0.2.4: it serves the device a host names by bus and address, lists and watches devices as JSON, tells whether the demodulator sees a carrier, and tells in the information of its bridge the bus, the ports and the serial number of the device, from which the host makes the identity that keeps two units of one model apart.

### Fixed
- Write the warning that no programme map was read for the services of a multiplex only when a whole read ends without one, and once when a scan of the packet input ends with services and none of their maps, instead of at every decoding of a capture that is still growing.
- Count a service description table of another transport stream than the one of the programme association table as no table, so that its names are not given to the services of this stream and the carrier is skipped with the warning `tuner.no_service_table`.
- Order the library path of GCC 16 before the one of the system in the Linux builder image, so that the C interface and its examples link against the standard library of GCC 16 on arm64, where the file of the system sorted before the file of the compiler and the link failed on the symbols of GCC 16.

## [1.0.1] - 2026-12-11

### Fixed
- Write the warning with the code `tuner.no_service_table` also when a scan through a recording, such as the one `--emulate` names, reads packets and no service table, as a scan through TSDuck and through the packet input already does.
- Read only the calls of `ctest` in the check of the macOS build script, so that a comment that names `ctest` no longer fails it, and give the two scan cases that fill the packet cap a window of 60 seconds, so that a loaded machine under the thread sanitizer no longer ends them before the cap.

### Changed
- Package the macOS tuner driver qvnusbdvb 0.2.4, which names its socket and its firmware files without their folders in its log, refuses a firmware folder under a folder it cannot search with its usage and status 2, writes one warning or error at most five times a minute and refuses a control transfer whose setup states another length than its buffer.

## [1.0.0] - 2026-12-11

First stable release; the code is that of 0.9.9-rc04 with the fix for carriers that give no service table.

### Fixed
- Skip, in a scan through TSDuck, a carrier that gives its programme table and no service table within the wait, as a carrier without signal; on Windows a weak carrier listed services without a name, and those services took the channel numbers of named ones.
- Write a warning with the code `tuner.no_service_table` when a carrier is received and gives no service table within the wait of its scan, through TSDuck and through the packet input alike, so that a scan that finds no channel says why.

### Changed
- Release the version as stable: the default of `QVN_VERSION_SUFFIX` is empty again, so the program, the library and the package state 1.0.0.
- State in `docs/api-stability.md` the rules of stability as the ones in force from this release, where they were the rules of the version to come.

## [0.9.9-rc04] - 2026-12-11

### Fixed
- Destroy the receivers of time and of details of a stream of the TSDuck bridge only after its reading thread has ended; a table that arrived while the stream was destroyed could reach a receiver already freed.
- Give a service the network announces only as hidden no channel number on a tuner, as a recording already gave it none.
- Wait, in a scan through the USB bridge, an HDHomeRun or a SAT>IP server, until every service found has its programme map, so that the line-up lists the audio, the subtitles and the teletext of each channel; a scan often ended with its services and none of their programme maps.
- Keep the paths of the machine that builds a package out of the binaries and the files of the macOS and Windows packages, and refuse a package that names one; a Linux package is refused when it names the folder of a person, and keeps the paths of its build container, which name no one.
- Give the package consumer test the folder of its compiler on Windows, where the test runner of the builder keeps only the system folders on the path and the consumer could not be configured.
- State the version the source names when a builder of Linux, macOS or Windows reuses a kept build tree and the run gives no suffix; the tree kept the suffix of its previous run, so a candidate could state the version without its suffix and a release could state the suffix of a candidate.
- Limit the lines of one kind, from one site and at one level, that the log of the library writes in a minute, as the log of the host does.
- Refuse at the start, with `invalid_option`, a port named twice among the four the server listens on; zero, which asks for a free port, may repeat.
- Refuse an option an example does not know with the usage status, and end `stream_to_file` with status 1 when the channel ends early.
- Cut the text of a log line on the boundary of a character, never inside one.
- Leave the buffer of a read empty when the default read of a channel stream fails.
- List in the sentence that refuses a tuner only the delivery systems the device receives after its quirks, not those a quirk removed.
- Keep a SAT>IP session alive every thirty seconds instead of every second when the server states no timeout for it.
- Give the inventory of the USB bridge the vendor and the product the bridge states.
- Say on every platform that the USB bridge needs a socket, not on Windows alone.
- Write a line for each way the SSDP announcement ends without starting, and let it listen on an address that is named.
- Refuse a macOS payload that holds no Mach-O file, or a folder the architecture check cannot read, instead of passing the check.
- Show the example of a cable plan table on the host configuration page as a code block; the stray fence made the rest of the page read as code.
- State on the interface page that a teletext request for a channel the line-up does not hold answers `teletext.absent`, and the 503 refusals a recording lease may give.

### Changed
- State in the headers and the SDK page the contracts that were loose: the null arguments of the C interface, the end of a stream read, the device of a session a server holds, the plan a host part replaces, the files `qvntuner_RUNTIME_FILES` lists and the refusal of SAT>IP over a carrier plan without a terrestrial or cable carrier.
- Build the SAT>IP bridge of the MSVC build in `src/adapters/satip`; `QVN_SATIP_BRIDGE_DIR` names that folder of the MSVC build tree.
- Leave the test that joins a multicast group out of the test runs of the Windows and macOS builds, so that no test opens the firewall of a developer machine; the Linux builder still runs it.

### Added
- Run the contract tests of the Linux builder with the test suite on Linux, with the variables of the builder unset as it expects.
- Test the C interface with a read of no wait and one of the longest wait, the options of the server that the discovery and identity documents carry and a server assigned over another.
- Test the refusal of a USB bridge that greets with text that is not a JSON object, and the end of a SAT>IP reception when the server says goodbye.
- Feed the scan cases of the packet input one packet a millisecond, so that each case ends by the window or the decoding it proves and not by the packet cap a fast machine reaches first.

## [0.9.9-rc03] - 2026-12-11

### Fixed
- Warn at the start when the tuner named with `--device` receives none of the systems the plan asks for, naming the tuner and both lists, and keep the choice.
- End a startup scan that found no channel on such a tuner with "no carrier was tried: the tuner does not receive the systems the plan asks for", instead of "nothing to serve".

## [0.9.9-rc02] - 2026-12-11

### Fixed
- Count no log failure for the first notice of the TSDuck bridge, which arrived before the logger was set: `/health` showed `logFailures` 1 from the start, with nothing in the log to say why.
- Tell once, on the standard error, of the first failure of the log of the host, with what the logger said (withheld when it may name a folder), instead of counting it in silence.

## [0.9.9-rc01] - 2026-12-11

### Fixed
- Open a receiver that lists a filter for each system, such as the Hauppauge WinTV-soloHD, on the filter that receives the plan when no tuner is named, instead of on the first filter; a terrestrial scan was refused on its cable filter.
- Stop with a sentence that names the tuners found and the systems the plan asks for when no tuner receives the plan, instead of "nothing to serve".
- Name `tuner.unsupported_system` in the log when a tuner is asked for a delivery system it does not list, instead of `bridge.foreign_diagnostic`.
- Set the sanitizer options of the Linux builder before the build, which lists the tests by running them, and suppress in the ThreadSanitizer run the lock order inversion of the name tables of TSDuck and the report of the control block of a shared pointer, which the sanitizer cannot order; the listing of a test program ended with status 66.

## [0.9.9] - 2026-12-10

### Fixed
- Document the parameters and the results of the copy and move members of the public classes and of the protected members of the log sink, and the macro that marks an exported function in the C header, which the documentation check refused.

### Changed
- Show in the README how a project outside the tree finds the installed package with a minimal `CMakeLists.txt`, which packages it needs, where the bridge files go, and the `recording` backend that opens a transport stream file with no bridge.
- Print every Doxygen warning of the documentation target before it fails, instead of stopping at the first.

## [0.9.8] - 2026-12-10

### Fixed
- Count a stream diagnostic line that could not be written instead of swallowing the failure in an empty handler.
- Leave the temporary folder as the tests found it: the folders and files the tests name are removed when the test process ends, including the empty ones the host tests left behind.

### Added
- Test the domain: the range of a teletext page identifier at its two ends, the comparison of channel numbers in every order, and the destruction of a visitor of service components through its base.
- Test the application: the leases of a recording and the ids they take, the control of a scan (what it refuses, what it reports and what a start does to the generation), and the unsupported device probe.
- Test the adapters: the reception of TSDuck without a platform or a device, the signal wire across every unit and scale, the arguments of the probe, the inventories of the SAT>IP and USB bridge backends, and the SAT>IP service.
- Test the delivery: the announcement answers a search sent to the port of its group with the description and the device, and the description frontend names the route it serves and an unknown path as `<unmatched>`.
- Test the host: the deadline that bounds the teardown of the host, the stream diagnostic and every name of the built-in backends, and the revision check of the bridges.

## [0.9.7] - 2026-12-10

### Fixed
- Replace every allocation function of the test support, including the aligned, nothrow and sized forms, so that a sanitizer sees no allocation released by another family.
- Instrument the C programs of the tests with the sanitizers of the build, so an ASan or UBSan run no longer loads an instrumented library into an uninstrumented program.
- Stop the systemd test from racing the first refresh of the guide against the check of the signal slot, and wait for the refusal of the initial scan of the restored console instead of reading it at the first answer.

### Added
- State a pre-release version with `QVN_VERSION_SUFFIX`, empty or `-rcNN`: the program (`qvntuner --version`, `--build-info`), the library (`qvn_version`), the telemetry release, the manifest of the package, the `qvntuner.pc` file and `qvntuner_STATED_VERSION` of the package configuration carry it; the version file of the package keeps the numbers alone. The builders for Linux, macOS and Windows take the suffix from the environment variable of the same name and refuse any other form.
- Go on from the last build of a preset in the Linux builder with `QVN_INCREMENTAL=1`, run several presets at once with `QVN_PARALLEL_RUNS`, and take the number of jobs from one function, `qvn_machine_jobs`, in a file the layers that build the compiler do not depend on.
- Start the host in a test with the arguments that end it (`host_process_cases`) and check its status and its text.
- Forward the C flags of the build to the consumer of the package and admit the search paths a sanitizer build adds to a bridge.

### Changed
- Check that the USB driver in the macOS package reports the version it was built from, and record that version and its revision in the manifest.
- Suppress the stop flag race of libhdhomerun in the ThreadSanitizer run, with its reason in `tests/tsan.supp`; the race is in the library, which writes the flag before it joins the thread that reads it.

## [0.9.6] - 2026-12-10

### Fixed
- Keep the DLL of a bridge loaded on Windows after it is loaded, so that destroying a catalog no longer unloads code whose threads are still running; the C consumer of the package crashed at times a few hundredths of a second after the destruction.
- Never destroy the bridge object of the host at process exit, so that the host makes no call into the bridge while the process unloads; the consumer of the C interface hung once in twenty-one runs.
- Wait for the notices in flight with an atomic count that every way out of a dispatch lowers; a callback that threw between the count and its decrement left a call that clears the notice recipient waiting for good.

### Added
- Make and destroy the catalog fifty times in one process in the smoke test of the shared library and in the consumer of the package.

## [0.9.5] - 2026-12-10

### Fixed
- Install the DLLs a MinGW shared library imports beside it, so a program that loads the installed library starts without them on the path.
- Stop writing the lines of the native bridges to the standard output of the program that embeds the library: they go to a logger named qvntuner on the standard error, and the default logger of spdlog is never read or changed.
- End the scan example with status 1 and a line on the standard error when the scan found no service, was interrupted or ended with no outcome; it ended with 0.
- Warn once, with the group and its port, when the SSDP group of the announcement cannot be joined, where the failure was silent; a host that is not a member of the group still serves no searches.

### Added
- Answer `--help` and `-h` in every example with the usage and the shared options, and refuse an option without a value with the usage line and status 2.
- List the bridges and runtime files of the install in the package configuration (`qvntuner_BRIDGE_FILES`, `qvntuner_RUNTIME_FILES`) and check in the package tests the search path of the installed library, the packages named for the linked targets and the options forwarded to the consumer.
- Give `TsduckDecoding::open` and `BuiltInBackends` the logger they write to, and `SatIpBridge` the diagnostics it warns through.

## [0.9.4] - 2026-12-10

### Fixed
- Refuse a wire entry that declares a stride past 4,096 bytes; a count times a huge stride read past the array.
- Continue the reception when the bridge refuses a batch for the event reader, counting and logging the refusal; it ended the reception and the visit of a carrier.
- Run the HDHomeRun discovery worker again after an exception, up to five failures in a row, logging each cause at error level; the worker ended and discovery stopped.
- Limit to four the viewers that wait for a tuner a leaving viewer holds and refuse the next; each held a worker of the HDHomeRun server for half a second.
- Report the platform the host runs on in the passport the USB bridge gives, skip bytes that start no transport packet, ignore the late answer to a request that gave up, reach the bridge from a descriptor beyond the limit of `select`, and write why a carrier or a tuner is refused.
- Tell the HDHomeRun batches that are not whole transport packets and were dropped, join COM before the topology of a BDA device is read, accept the widths of 1.712 and 10 MHz only in the DVB-T2 spelling of a carrier, check the options of a session once, and name the type, not the text, of an exception the SAT>IP bridge meets.
- Log the cause of a failed channel stream and of a failed tuner enumeration.

## [0.9.3] - 2026-12-10

### Fixed
- End a teletext session as `failed` when reading or decoding throws, where the exception stopped the process; keep every cue of a subtitle page that is rewritten between two reads, tell a cue that no page ended once it has been on show for ten seconds, refuse a new user once a session has decided to end, and let the table wait for its sessions before it goes, even those a lease still holds.
- Ask for the first guide refresh again at the next poll, up to five times, when the worker could not be created; a single refusal gave it up.
- Build the XMLTV document only when an event or the line-up changed; every request built it from the whole store.
- End a guide refresh as completed when the stop comes after its last carrier; it ended as interrupted.
- Read the origin of the line-up in the health answer as a value that may be absent, not as the text "unknown".
- Count the events a full guide refuses; only the first was warned about.
- Log the number of events left out when a guide snapshot passes its byte limit and is not written.

## [0.9.2] - 2026-12-10

### Fixed
- Read every SAT>IP frame that has arrived in one read, where each read took one frame and five milliseconds and capped a stream near two megabits a second; count the frames that do not hold whole transport packets and say so, and report a server that never answers its setup as a failure, not as a lost device.
- Pass on the packets of the entitlement control messages named by the programme map of a filtered service, which a scrambled service needs.
- Number services from descriptor 0x83 only under the EACEM, NorDig and UK DTG private data specifiers and only when the entry is marked visible; hidden services received a number.
- Stop the wait for a programme map the multiplex does not send after 50,000 packets with no new map; a scan waited for the whole acquisition time.
- Save a line-up whose service name is not valid UTF-8, writing the replacement character; the save was refused.
- Log, with a count, an event of the guide that declares a descriptor loop past the end of its section.
- Name every TSDuck polarization in the satellite carrier switch, so a new one fails the build; take the packet size and sync byte from their constants.
- Pin in a table test the texts of the pinned TSDuck that the failure mapping reads.

## [0.9.1] - 2026-12-10

### Fixed
- Give the bridge to TSDuck on macOS the folder of the TSDuck libraries as its run path; a bridge without one loaded only where the environment named the libraries, and an installed bridge failed with no `LC_RPATH` found.

### Added
- Install the library with `cmake --install`: the shared library of the C interface, the archives and headers of the C++ interface, `qvntunerConfig.cmake` with its version file (any version of the same major number), `qvntuner.pc`, and the targets `qvntuner::c_api`, `qvntuner::qvntuner` and `qvntuner::server`. A test installs the build and compiles a project outside the tree against it, in C and in C++. The shared library is installed with `$ORIGIN` (`@loader_path` on macOS) in its search path, and the bridges with the files the build stages beside its own programs.
- Write the documentation of the public headers with `cmake --build <build> --target docs`; a name, parameter or return value that lacks a comment fails it; where Doxygen is absent the configuration says so, and `QVN_REQUIRE_DOCS`, on in the `hardened` preset, stops it.
- Run the sanitizer and coverage presets in the Linux builder, each with its own plan in `cmake/ci/linux-presets.sh`, install gcovr from pinned wheels in a stage of the image of its own, and check the documentation with the `gcc-docs` preset in a stage that builds Doxygen 1.18.0 from its released sources.

### Changed
- Write the C of the project, the example, the smoke test of the shared library and the consumer of the package, in C23 (`nullptr`, `bool`, `constexpr`, `[[nodiscard]]`, empty initialisers). The header of the C interface needs C23, or C++: it uses `static_assert`, marks every function that returns a status `[[nodiscard]]` and gives the statuses the type of `qvn_status`; the layout of the structures and the exported names are unchanged.
- Compile the project as C++23 on every compiler, with no step up to C++26 where one is offered; a precondition is always reported to the contract handler of the library, never to the contracts of a newer standard.
- Rewrite the README from the source as the technical page of the library, and state in `docs/api-stability.md` what is stable and what is internal in the C++ and C interfaces, that the C++ interface is a source interface, and the rules of `struct_size`.

## [0.9.0] - 2026-12-10

### Added
- Check the preconditions of a function with one contract that every layer includes, domain/contract.hpp: a violation ends the process, or reports to a handler that a test replaces.
- Declare the C++ interface of the library in `include/qvntuner`: a session over a tuner with its line-up, scans, channel streams, recordings, guide and signal, and a server over a session. [docs/sdk.md](docs/sdk.md) states what the headers promise; the library behind them follows.
- Add the C interface for programs that are not written in C++: `include/qvntuner/qvntuner.h` declares opaque handles over the catalog of backends, the session, the line-up with the components of each service, scans, the guide and its refresh, the signal of each tuner and channel streams, and the shared library `qvntuner` implements it. A function returns a status that equals one plus the matching `Error` of the C++ interface, and each structure begins with its size, so that a later version may add fields at the end. [docs/c-api.md](docs/c-api.md) states the contract, [docs/api-stability.md](docs/api-stability.md) the rules of stability, and `examples/c/list_channels.c` is built with the library.
- Read a channel stream into a buffer the caller keeps: `ChannelStream::read` takes a span and gives whole transport packets, and a steady stream allocates nothing once its buffers have grown; `qvn_stream_read` does the same in C.
- Describe each service in the C++ interface with its type, provider, scramble state and components, and start, stop and read the refresh of the guide from a session.
- Read the devices and the passport of a tuner as values in the C++ interface, with `Session::devices` and `Session::passport`.
- Open a session from a `BackendCatalog` (`qvntuner/catalog.hpp`) in the C++ interface: it lists the backends the build holds and opens a session over the one `Options::backend` names, with `Error::unknown_backend` for a name it does not hold. The host, the session and the catalog read one registry of backends, which moved from the host to the session layer.
- Read the guide as values in the C++ interface: `Session::guide_now` gives the event on the air and the next one of each channel, with times, texts, genres and age ratings, and `Session::clock_check` gives how the clock of the machine stood against the broadcast time. `guide_now` answers `Error::tuner_failed` on an internal fault, so that nothing is mistaken for an empty guide.
- Build the examples of the C++ interface with the library: channels, scan, signal, guide, now and next, guide refresh and stream to a file.
- Answer the SSDP searches of SAT>IP clients, so that a client that searches finds the device at once instead of at its next announcement.
- Serve the line-up, the guide and its refresh, the passports of the devices and the teletext from a `Server` over a session, as the host does: the host is now a session and a server, with the guide kept on disk beside them, so a route that a document describes is served by both. The refresh of the guide the native interface starts is the refresh of the session.
- Spare the disk, the memory and the processor: the guide is written again only when an event changed (an event a broadcast repeats unchanged no longer counts), the folder of a snapshot is made when the first snapshot is written, a snapshot is read into a buffer of its own size instead of one of the 64 MiB limit and is written without building its document whole, and `GET /api/v1/guide/now` reads the events once without copying the guide.

### Changed
- Keep the passport of a tuner for ten minutes while its device is unchanged, where every request read the machine again; a Linux passport without statistics, which the frontend states only after a lock, is read again.
- Keep at most 512 teletext pages for a channel, within eight mebibytes, and give them back when its session ends for want of a user.
- Write the document of a teletext page once while the page is unchanged.
- Read the transport packets of a teletext session where they arrive and receive from the USB driver without clearing a buffer each time.
- Serve the restored line-up at once when a console host restarts with one, and scan in the background as a service does, instead of scanning for minutes before the first client can ask for a channel. A console host with no line-up still scans before it serves, and the line-up is replaced only when the scan completes. The guide is no longer read from the air at that start; when the restored guide holds no event, one refresh of the guide starts when the first scan ends.
- Look for the TSDuck and SAT>IP bridges in the folder of the library, not of the program, on Windows and macOS, so that a program that loads the shared library from another folder finds them.
- Guarantee the Windows and Linux payloads only when GCC 16.2 builds them; the macOS payload stays on AppleClang. Windows on Arm is no longer a guaranteed payload, and the Linux builder compiles GCC 16.2.0 from its released sources instead of taking a March 2026 snapshot of the toolchain PPA.
- Name the hardening options of a release build in one switch, `QVN_HARDENING`, and the `hardened` preset that turns it on.
- Read the versions and checksums of the tools the Linux builders download from one file, `cmake/ci/tool-pins.sh`.
- Let the Linux builder read a local clone of the TSDuck fork through `QVN_TSDUCK_SOURCE`, which spares its clone from GitHub.
- Read the size and the sync byte of a transport packet from one definition.
- Remove `EuropeanBandPlan`: select the plan by name from the plan table; its `europe` entry is the former plan.

### Fixed
- Ask an HDHomeRun how many tuners it has up to three times, half a second apart, before taking it for one; a device slow to answer kept a single tuner for as long as the host ran. The host says so in its log when the device never answers.
- Go on when a signal interrupts a wait on the socket of the USB bridge, where the exchange ended as if the bridge had failed or left.
- Serve at most eight signal event streams at once and refuse the next with `signal.busy`, so that readers who never leave cannot take every worker of the native interface from its other routes.
- Remove at start the unfinished snapshot files that an interrupted run left beside the line-up, which stayed there for good.
- Find `systemctl` in the folders a Linux distribution installs it in, not in one fixed place, and write the whole service unit when the system takes it in parts.

## [0.8.0] - 2026-12-10

### Added
- Serve `GET /api/v1/devices/<n>/capabilities` for a Windows tuner, from the device topology and without connecting a graph: the driver, the delivery systems the inventory lists, the two standard signal statistics as uncalibrated percentages when the tuner offers them, and the group of tuners that stand on one receiver.
- Answer `501` with `passport.unsupported` at the same path where the platform reads no passport, where the route was left out before, and `503` with `tuner.failed` where the reader of the platform could not start.
- Read a table of devices and the delivery systems they list and cannot tune with `--device-quirks`, so that a passport does not offer them; a refused table stops the host and names its line.
- Tune cable carriers through the USB driver on macOS, and read the signal quality the driver states, with qvnusbdvb 0.2.0, which speaks bridge protocol 3 and lists the delivery systems each device supports.
- Read the teletext of a channel from its transport stream, in a session opened by the first request, shared by every request for the channel and closed after thirty seconds without a user or ten seconds without a packet.
- Answer `GET /api/v1/channels/<number>/teletext` with the pages received and their sub-codes, and `GET /api/v1/channels/<number>/teletext/<page>` with the latest transmission of a page or of one sub-code, each row as cells with character, colour and mosaic; a channel that is not a number from 1 to 4294967295 answers `400` with `channel.invalid` on every teletext path, and a channel that carries no teletext answers `404` with `teletext.absent`.
- Stream the pages stored as they arrive at `GET /api/v1/channels/<number>/teletext/events`, and the subtitle cues of a page at `GET /api/v1/channels/<number>/teletext/subtitles/<page>`, both as `text/event-stream`.
- Hold an empty answer until a page arrives with `?wait=<milliseconds>`, for at most ten seconds.
- Limit the work teletext asks of the host to two channels at a time and four streams and four waits at once; a request past a limit answers `503` with `teletext.session_limit`, `teletext.opening` or `teletext.busy`.
- Build and run the local-input fuzz harnesses on Windows, with the `msvc-fuzz` preset.

### Changed
- Remove the two workflows of `.github/workflows`: the project is built and verified on its own machines, with the scripts of `cmake/ci` on Windows, in the Linux builder and on macOS, and with the sanitizer and fuzz presets of `CMakePresets.json`.
- Write the log lines of the device and reception adapters at the level of their cause, from Trace to Error, at most five a minute for each kind of line, with no path, channel name or personal data; warnings and errors are sent to the diagnostics service when it is enabled.
- Lower the baseline of the static analysis gate again after the fixes of the device and teletext areas.

### Fixed
- Say `unrecognised`, with the notice `STATISTIC_SCALE_UNKNOWN`, for a signal statistic the Linux kernel reports in a scale this build does not know, where the passport read `not available`.
- Keep a USB tuner start waiting for a lock while the driver says it has no signal yet, until the lock wait ends, where it failed at the first answer.
- Let the HDHomeRun device tests wait for the protocol port when another run of the suite holds it.

## [0.7.1] - 2026-12-10

### Changed
- Lower the baseline of the static analysis gate to the count measured after the fixes of the guide and service areas.

### Fixed
- Keep the guide in `guide.json` between runs: the host never wrote the file in 0.7.0, so a restart still emptied the guide; it is now written every minute and when the host stops.
- Mount the routes of the channel card, `GET /api/v1/guide/now`, `GET /api/v1/guide/clock` and `/api/v1/guide/refresh` in the host, which answered 404 in 0.7.0; a test composes the host graph and fails when a route the interface document describes answers 404.
- Remove at the start the temporary files an interrupted write of the guide left.

## [0.7.0] - 2026-12-10

### Added
- Read the type, provider, scrambling, picture size and streams of each service from the service and programme tables: video, audio with language and purpose, DVB subtitles, teletext pages and data. The TSDuck bridge carries them from interface version 2.5, which also declares the event details and the device topology read.
- Keep the kind, provider, scrambling, picture size and streams of each service in `lineup.json`, now version 3. Snapshots of versions 1 and 2 are still read.
- Answer `GET /api/v1/channels/<number>` with the type, provider, scrambling, picture size and streams of a channel, and add the kind, provider, scrambling and picture size to each entry of `GET /api/v1/lineup`.
- Give each entry of the HDHomeRun `lineup.json` its video and audio codec, `HD` when the service is high definition and `DRM` when it is scrambled.
- Read the long description, the genres, the age ratings and the streams of each event from its extended event, content, parental rating and component descriptors, and write the long description, a category for each main genre and a rating for each age in the XMLTV guide.
- Answer `GET /api/v1/guide/now` with the event on the air and the next one of each channel.
- Refresh the guide on request with `POST /api/v1/guide/refresh`: the event tables of each carrier of the line-up are read in turn on a tuner nobody holds, which a viewer or a recording may take at any moment, and `GET` and `DELETE` of the same path give its progress and stop it.
- Compare the local clock with the time and date and time offset tables of the multiplex being read, report a clock more than two minutes off, and give the last comparison at `GET /api/v1/guide/clock`.
- Read the demodulator nodes of a Windows tuner, whether it reports signal statistics, the provider and version of its driver, whether its model has an extension of its own and which filters stand on one receiver, without connecting a graph, for the device topology read.
- Keep the guide in `guide.json` in the data folder, so that a restart does not empty it: the events that have not ended are read back at the start, and the file is written again only when an event was stored.

## [0.6.0] - 2026-12-10

### Added
- Report a running scan in `lineup_status.json`, with the share of the band asked and the services found.
- Name the product version as `FirmwareVersion` in `discover.json`.
- Choose the band plan a scan asks with `--plan`: `europe`, `uk`, `france` or `usa`. `--plan-file` reads a plan table of your own, which may hold cable plans that try several symbol rates on each channel.
- Start a scan of a named plan with `POST /api/v1/scan` and `{"plan":"<name>"}`, without restarting the host; a body that is empty or `{}` keeps scanning the configured plan.
- Serve `GET /api/v1/devices/<n>/capabilities` on Linux, where the host reads the passport of each tuner from its frontend; the reader builds against the kernel headers of Ubuntu 22.04.

### Changed
- End an HDHomeRun stream that has delivered nothing for thirty seconds, which frees its tuner while the client stays connected.
- Answer at most fifty HDHomeRun discovery requests a second.
- Keep the tuner open after a carrier without signal during a scan, which spares the seconds a driver takes to open it again.
- Refuse in the tests an include that crosses the layers against their direction, and a new handler that catches every exception and reports none.
- Refuse a rise in the findings of the static analysis: `cmake/ci/check-clang-tidy.ps1` counts them and compares the count with a baseline that only goes down.

### Fixed
- Carry the configured device name into the SAT>IP description, which read `Quven tuner` whatever the option said.
- Say in the log why a request of a frontend failed and why a line-up snapshot was refused; a cause that may name a folder is withheld.
- Ignore the signal of a closed connection on Linux and macOS in the host itself, where it relied on the HTTP library to do so.
- Name the cause when the host fails under systemd or the Windows service manager.

## [0.5.5] - 2026-12-10

### Changed
- Build qvntuner for Windows on Arm with clang in MSYS2 CLANGARM64, with the bridges built by MSVC for ARM64. It is not one of the packages, and reception on Arm has not been verified.
- Choose the MSYS2 environment of a Windows build with `build-windows.ps1 -Environment`: UCRT64 with GCC for x64, the default, or CLANGARM64 with clang for Arm64.
- Name the files that stand in the way when a checkout is not clean enough to package.
- Build and run the tests on every core of the machine in the Windows and macOS builders, instead of a fixed count; the sanitizer tests stay serial.
- Keep the OpenSSL, TSDuck and driver of the macOS build in the folder `QVN_BUILD_CACHE` names, each built once for its version, architecture and oldest supported system.
- Check frequencies and pipe identifiers while compiling where their value is known; the domain types are headers alone.
- Log a carrier without signal at Debug during a scan and a reception lost to the antenna or the device as a warning; Error is kept for a failure the build does not name.

### Fixed
- Start the Linux builder without a cache folder on a host whose shell predates Bash 4.4, as macOS ships.
- Package a second Windows build of the same revision, which took an earlier copy of the TSDuck libraries.
- Run the HDHomeRun device tests alone, as their protocol port can be taken by another test on Windows.
- Stop a scan whose tuner stays busy, as another program holding it makes it refuse every frequency, and keep the frequency pending so the next scan resumes there; a busy tuner cost each frequency of the band before.
- Name the failure of a refused tune in the log, such as `tuner.busy`, beside the diagnostic the bridge allows.
- Say in the log what a scan threw when it fails to start, to receive or to complete.
- Go on with the requested carrier when a tuner cannot report the one it locked or those its network announces, instead of ending the whole scan.
- Read a tuner as gone only when its device is not found; a service missing from its tables ended a scan as if the tuner had been unplugged.
- Keep a reception through a brief loss of signal: it ends once it has been silent or without its lock for the lock wait, where one second without packets or one unlocked reading ended it for every viewer.

## [0.5.4] - 2026-12-09

### Added
- Package qvntuner for macOS on Intel, built on an Apple silicon Mac under Rosetta: every compiler the build starts targets the architecture of the builder, with qvnusbdvb 0.1.3, and a file of the payload built for another architecture is refused.

### Changed
- Build in the Ubuntu 22.04 builder with one job per core, as far as available memory allows, instead of two, and build every Windows part on every core without leaving build processes behind.

### Fixed
- Run the macOS tests against the configuration files of the pinned TSDuck producer instead of a copy installed on the builder.

## [0.5.3] - 2026-12-09

### Added
- Package qvntuner for Linux on 64-bit ARM with the same pinned Ubuntu 22.04 builder.

### Changed
- Build TSDuck from the producer revision that compiles without libcurl and OpenSSL, which the Linux package leaves out, and against the C library of Ubuntu 22.04; every system reads that revision from one file.
- Build, test and package Windows and Linux with scripts in `cmake/ci` that the workflows run too. The Windows script keeps its work between runs, and the Linux builder keeps vcpkg and its caches in the folder `QVN_BUILD_CACHE` names.

### Fixed
- Install GnuPG in the Ubuntu 22.04 builder, which needs it to import the signing key of its compiler repository.
- Let the Ubuntu 22.04 builder compile TSDuck although the GCC 16 snapshot reports a false array-bounds warning in the standard library.
- Install TSDuck in the Ubuntu 22.04 builder without its HTML guides, which need a tool the image does not carry.
- Find the Ninja that Visual Studio carries when the Windows build environment has none on its path.
- Keep a complete vcpkg clone for the Windows build, since vcpkg could not fetch the port files a partial clone lacks.
- Configure a kept Windows build tree again when its checkout has moved.
- Build the macOS package on a machine with no tuner attached, with qvnusbdvb 0.1.2.
- Keep the false array-bounds warning that GCC 16 reports inside the standard library from stopping the build; it is still reported.
- Package a Linux library that names the dynamic loader, as thread-local storage makes it do, with the loader taken as part of the system.

## [0.5.2] - 2026-12-08

### Fixed
- Keep the OpenSSL of the macOS package from reading configuration or modules in the folder it was built in, and look for trusted certificates where macOS keeps them.

### Changed
- Carry `qvnusbdvb` 0.1.1 in the macOS package.

## [0.5.1] - 2026-12-08

### Added
- Package qvntuner on macOS from the pinned TSDuck producer: a closed set of libraries referenced beside the executable, their notices and a manifest stating the oldest system the files require, signed with a Developer ID and notarized when the builder names an identity and a notary profile, and ad hoc otherwise.
- Carry in the macOS package `qvnusbdvb`, a separate GPL-2.0 program that drives the DVB USB tuners Linux supports, with its notices and source.
- Report the signal strength and noise ratio of a USB tuner, and name it with the systems it receives, also while another program uses it.
- Run the macOS package on macOS 14 and later, with OpenSSL, libusb and every other library it carries built for that system.
- Build and run the host on macOS through a C interface to TSDuck built with AppleClang, with the loopback and entropy calls compiled against the Apple headers; stop whatever a package probe leaves behind, as on Linux, and no longer abort when a process that loaded the interface exits.

### Changed
- Pin fmt 12.2.1 and Catch2 3.16.1 consistently with the dependencies of the GCC host.

### Fixed
- Report a lost tuner at start only when the tuner left; stopping the host during the first scan logged that error.
- Ask a busy tuner again before refusing a viewer, so that changing channel on a single tuner succeeds.
- Stop losing memory and a socket at every HDHomeRun discovery, a leak in libhdhomerun.
- Report a USB bridge that is not running at once; macOS and Windows waited two seconds at every inventory and tune.
- Flush saved state to the drive itself on macOS, where an ordinary flush stops at its cache.
- Release the tuner of a channel whose reader stops reading when one write outlasts the write deadline, on every system; macOS kept it for about 25 seconds.
- Omit characters forbidden by XML 1.0 from programme and channel text while preserving valid Unicode.
- Reject inactive or foreign recording leases when checking whether they are the last tuner holder.
- Refuse new recording claims and retire inactive claims when the lease clock cannot be read, preserving active readers.
- Preserve readable JSON documents when a broadcast or device name contains invalid UTF-8.
- Refuse partially parsed frequency and duration arguments before the tuner probe opens a device.
- Interrupt recorded-stream pacing immediately on stop rather than waiting for the next packet deadline; stop when a shortened recording contains no complete packet.
- Refuse missing backend makers and null factory results instead of accepting an unusable backend.
- Contain packet-input reception failures and close readers and signal state before reporting the outcome.
- Log the cause when a TSDuck stream is closed because a delivery from the native interface failed.
- Take the SAT>IP port again after a restart on Linux and macOS; a control connection the server had closed kept it unavailable until the system released it.
- Preserve the previous lineup when a recording revokes a scan during tuner teardown.
- Keep complete Unicode characters at the log byte limit and replace invalid encoding.
- Contain exceptions escaping application telemetry and count failed log delivery without interrupting primary work.
- Do not reuse scan generations when replacement succeeds but the directory flush fails.
- Contain scan worker and diagnostic exceptions, returning named refusal and releasing the tuner.
- Distinguish network and USB inventory failures from successful empty device lists.
- Keep reception ownership consistent when viewers or released recording readers outlive a failed stream.
- Reject incomplete multiplex dispatch and inconsistent carrier groups; normalize published lineup order and mappings.
- Preserve actual terminal reception failures and report an unlocked scan instead of publishing stale decoded services.
- Refuse duplicate built-in backend registrations and synchronize HTTP contract fixture state.
- Return fixed HTTP error responses on provider failures, preserve release refusals and serve the complete advertised channel-number range.
- Keep HTTP and discovery lifecycle and request handling independent of a failed diagnostic receiver.
- Require the pinned TSDuck producer revision in every payload and keep unproved arm64/macOS jobs verification-only.
- Contain UDP and SAT>IP reception failures and preserve explicit unlocked or invalid measurements across native adapters.
- Preserve missing or invalid HDHomeRun percentages without fabricating calibrated values.
- Do not infer a locked packet-input scan signal when the initial measurement fails.
- Keep valid native signal fields available when another measurement cannot be represented by the HTTP contract.
- Report scan clock failures without holding the scan-state lock, allowing diagnostic observers to read status.
- Preserve HTTP outcomes when logging fails, and terminate only the affected streamed response on provider failure.
- Preserve SAT>IP tuning refusals when the diagnostic receiver fails instead of ending the RTSP listener.
- Preserve packet-input scan and reception outcomes when the discarded-batch diagnostic cannot be delivered.
- Preserve SAT>IP client refusals independently of diagnostic delivery in the direct and bridged sessions.
- Preserve TSDuck proxy status and fixed failure contracts when bridge diagnostics cannot be delivered.
- Preserve USB bridge protocol refusals and closed-stream status if diagnostic delivery fails.
- Retain auto-detected carrier identities across scan checkpoints to avoid scanning them again on resume.
- Keep USB fixture observations alive until the scripted peer stops and isolate recording fixtures from concurrent test invocations.
- Bound native TSDuck reception and scanner reads; require consistent PAT and SDT evidence for pipe confirmation.
- Preserve network-qualified channel numbers, refuse out-of-range native tuner indices and keep replay pacing bounded.
- Validate bridge output shapes and report terminal stream errors; a shortened probe cannot pass as a full capture.
- Serialize ownership of the optional telemetry session and allocate its owner before it starts.
- Stage TSDuck DLLs in the SDK library directory expected by the native build, alongside their import libraries.
- Avoid echoing supplied configuration names and paths, and keep the watched parent handle owned during allocation.
- Continue delivery to independent log outputs after one fails and keep repeat allowances safe across extreme clock readings.
- Declare that stopping a multiplex stream never throws, as destructors and lease expiry require of every implementation.
- State that the SAT>IP frontend announces itself and does not answer SSDP searches.

### Notes
- The linux-x64 payload announced under 0.5.0 for this version is not part of it and has no version yet.

## [0.5.0] - 2026-12-07

### Added
- Release packaging with embedded revision, binary architecture, runtime licence closure and atomic publication checks.
- Windows runtime smoke probes and versioned payload manifests.
- Generation-scoped live scan signal observations, with TSDuck ABI 2.4 and SAT>IP ABI 1.1 reporting the bridge revision.
- Signal quality from the patched TSDuck fork on Windows, recorded in the package provenance.
- A distinct cancelled outcome for tuning and channel openings (`tuner.cancelled` in the native interface).
- Pinned Ubuntu 22.04 builder with a glibc 2.35 floor, prepared for the Linux package; the builder had not been run when this version was published. No Linux or macOS package is part of this release.

### Fixed
- SAT>IP transport validation before tuner reservation, full delivery-specific SES1 reports, counters of unknown scale reported as zero, and session cleanup on preemption.
- Bounded reclaim after control disconnects and credential-safe bridge error notices.
- Staged bridge libraries bound to the verified build outputs, revision-private builder directories and bounded runtime probes.
- Guide dates bounded to the XMLTV calendar; an invalid event no longer empties the guide.
- Scan stops reported as cancellations, explicit restoration of the receive timeout after network table reads, and native notice failures contained without ending the process.

## [0.4.0] - 2026-12-07

### Added
- Durable scan generations, named start refusals, and the cumulative logger failure count.
- Stream lifecycle diagnostics.

### Changed
- Carrier parsing registry.
- Credential-safe native diagnostics and bounded callback lifetimes.

### Fixed
- Report a failed device inventory as the tuner refusal, 503 with its code, where 0.3.0 gave an empty list.

## [0.3.0] - 2026-12-07

### Added
- Windows SAT>IP client and server through a versioned MSVC C ABI.
- Shared carrier and signal representations, and executable-relative bridge loading.
- Pinned LIVE555 source archive for reproducible builds.

### Changed
- Explicit TSDuck platform and vendor extension ownership instead of singleton accessors.
- Shared ABI status mapping.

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
