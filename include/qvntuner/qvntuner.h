#ifndef QVNTUNER_QVNTUNER_H
#define QVNTUNER_QVNTUNER_H

/// @file
/// @brief Declares the C interface of the library: opaque handles over the catalog, the session and the stream of a channel.
///
/// The header needs C23 or C++. The interface supports 64-bit targets only.
///
/// Rules every function follows:
/// - A function returns a `qvn_status`: zero for success, a positive value for a refusal of the library, a negative value for
///   a failure only this boundary can have. No exception crosses the boundary.
/// - A handle is made by a function that takes the address of a pointer and is destroyed by the function named after it.
///   Destroying a null handle does nothing.
/// - Every function that takes a handle, an address or a text fails with `QVN_STATUS_INVALID_ARGUMENT` when it is given a null
///   one, and then leaves what it was to write untouched; any other failure writes null to the handle it was to make.
/// - A text is UTF-8 and ends with a zero byte. A text a function returns is borrowed: it is valid until the handle that gave it
///   is destroyed and the library never changes it. A text a caller passes is copied before the function returns.
/// - A structure starts with its `struct_size`, which the caller sets to the `sizeof` it compiled with. A later version of the
///   library may add fields at the end; it fills no more than the caller's `struct_size` holds.
/// - A function may be called from any thread at the same time as any other, except that destroying a handle must not overlap
///   another call on that handle or on a handle made from it, other than a stream: a stream outlives its session and ends.
/// - Handles made from a session are destroyed independently of it. A snapshot never changes after it was made.

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32)
#if defined(QVN_BUILDING_SHARED)
/// @brief Marks a function the shared library exports; the library hides every other symbol.
#define QVN_API __declspec(dllexport)
#elif defined(QVN_SHARED)
/// @brief Marks a function the shared library exports; the library hides every other symbol.
#define QVN_API __declspec(dllimport)
#else
/// @brief Marks a function the shared library exports; the library hides every other symbol.
#define QVN_API
#endif
#else
/// @brief Marks a function the shared library exports; the library hides every other symbol.
#define QVN_API __attribute__((visibility("default")))
#endif

/// @brief The major number of the interface; it changes when a function or a field is removed or changes meaning.
#define QVN_ABI_MAJOR 1
/// @brief The minor number of the interface; it changes when a function, a field at the end of a structure or a constant is added.
#define QVN_ABI_MINOR 2
/// @brief The number of the interface as `qvn_abi_version` gives it: the major in the high sixteen bits, the minor in the low ones.
#define QVN_ABI_VERSION ((QVN_ABI_MAJOR << 16) | QVN_ABI_MINOR)

/// @brief The size of a transport packet, the least a buffer given to `qvn_stream_read` holds.
#define QVN_TRANSPORT_PACKET_SIZE 188

// The C interface supports 64-bit targets only.
static_assert(sizeof(void*) == 8);
/// @brief The result of every function.
/// @details Zero is success. A positive value is a refusal of the library and equals one plus the value of the `Error` of the
/// C++ interface with the same meaning; `qvn_status_code` gives the text the HTTP interface writes for it. A negative value is a
/// failure that only this boundary can have.
typedef int32_t qvn_status;

/// @brief The values a `qvn_status` takes.
enum : qvn_status {
    /// @brief The function did what it was asked.
    QVN_STATUS_OK = 0,
    /// @brief The function ran out of memory.
    QVN_STATUS_OUT_OF_MEMORY = -3,
    /// @brief The library met a fault it does not name, which it wrote to the log of the session when there is one.
    QVN_STATUS_INTERNAL_FAULT = -2,
    /// @brief An argument is null, a structure is smaller than its first version or a buffer is too small.
    QVN_STATUS_INVALID_ARGUMENT = -1,
    /// @brief An option is out of range, repeated or contradicts another; `option.invalid`.
    QVN_STATUS_INVALID_OPTION = 1,
    /// @brief No receiving backend has the name that was asked for; `backend.unknown`.
    QVN_STATUS_UNKNOWN_BACKEND = 2,
    /// @brief The backend exists but could not be made; `backend.unavailable`.
    QVN_STATUS_BACKEND_UNAVAILABLE = 3,
    /// @brief No plan of the plan table has the name that was asked for; `band_plan.unknown_plan`.
    QVN_STATUS_UNKNOWN_PLAN = 4,
    /// @brief The plan table could not be read; `band_plan.invalid`.
    QVN_STATUS_INVALID_PLAN_TABLE = 5,
    /// @brief The line-up holds no channel with the number that was asked for; `channel.unknown`.
    QVN_STATUS_UNKNOWN_CHANNEL = 6,
    /// @brief Every tuner is held on another multiplex and none may be taken; `tuner.busy`.
    QVN_STATUS_TUNER_BUSY = 7,
    /// @brief The tuner did not lock to the multiplex; `tuner.no_signal`.
    QVN_STATUS_NO_SIGNAL = 8,
    /// @brief The tuner left, or the device was unplugged; `tuner.gone`.
    QVN_STATUS_TUNER_GONE = 9,
    /// @brief The tuner failed for a reason this version does not name; `tuner.failed`.
    QVN_STATUS_TUNER_FAILED = 10,
    /// @brief The carrier needs a physical layer pipe that the request did not name; `tuner.plp_required`.
    QVN_STATUS_PLP_REQUIRED = 11,
    /// @brief The device cannot select the physical layer pipe; `tuner.plp_unsupported`.
    QVN_STATUS_PLP_UNSUPPORTED = 12,
    /// @brief The operation was cancelled before it finished; `tuner.cancelled`.
    QVN_STATUS_CANCELLED = 13,
    /// @brief A scan is already running; `scan.already_running`.
    QVN_STATUS_SCAN_ALREADY_RUNNING = 14,
    /// @brief The generation counter of the scans cannot be advanced; `scan.generation_exhausted`.
    QVN_STATUS_SCAN_GENERATION_EXHAUSTED = 15,
    /// @brief The generation of the scan could not be stored; `scan.persistence_refused`.
    QVN_STATUS_SCAN_PERSISTENCE_REFUSED = 16,
    /// @brief The thread of the scan could not be created; `scan.worker_unavailable`.
    QVN_STATUS_SCAN_WORKER_UNAVAILABLE = 17,
    /// @brief The session offers no recording leases; `recording.disabled`.
    QVN_STATUS_RECORDING_DISABLED = 18,
    /// @brief The recording lease does not exist, was released or expired; `lease.unknown`.
    QVN_STATUS_LEASE_UNKNOWN = 19,
    /// @brief The recording lease holds another channel; `lease.channel_mismatch`. No function of this version returns it.
    QVN_STATUS_LEASE_CHANNEL_MISMATCH = 20,
    /// @brief The list of devices has no such device; `device.unknown`.
    QVN_STATUS_UNKNOWN_DEVICE = 21,
    /// @brief This platform cannot read the capabilities of the device; `device.passport_unavailable`.
    QVN_STATUS_PASSPORT_UNAVAILABLE = 22,
    /// @brief A frontend of the server could not listen; `server.listen_failed`.
    QVN_STATUS_LISTEN_FAILED = 23,
    /// @brief A refresh of the guide is already running; `guide.refresh_running`.
    QVN_STATUS_GUIDE_REFRESH_RUNNING = 24,
    /// @brief The line-up names no carrier for a refresh to visit; `guide.refresh_empty_lineup`.
    QVN_STATUS_GUIDE_REFRESH_EMPTY_LINEUP = 25,
    /// @brief The thread of the guide refresh could not be created; `guide.refresh_worker_unavailable`.
    QVN_STATUS_GUIDE_REFRESH_WORKER_UNAVAILABLE = 26,
    /// @brief The channel exists and its programme map lists no teletext; `teletext.absent`. A number the line-up does not hold is `QVN_STATUS_UNKNOWN_CHANNEL`.
    QVN_STATUS_TELETEXT_ABSENT = 27,
    /// @brief As many channels are open for teletext as the session allows; `teletext.session_limit`.
    QVN_STATUS_TELETEXT_SESSION_LIMIT = 28,
    /// @brief Another request has been opening the teletext of the channel for too long; `teletext.opening`.
    QVN_STATUS_TELETEXT_OPENING = 29,
    /// @brief The server allows no more teletext streams or waits; `teletext.busy`. Only a server gives it.
    QVN_STATUS_TELETEXT_BUSY = 30,
    /// @brief The channel has not sent the page, or the sub-code, that was asked for; `teletext.page_unknown`.
    QVN_STATUS_TELETEXT_PAGE_UNKNOWN = 31,
    /// @brief A carrier is not in the grammar of a carrier, repeats another or exceeds the limit; `scan.invalid_carrier`.
    QVN_STATUS_INVALID_CARRIER = 32,
    /// @brief The text that names a service is not three decimal numbers separated by dots; `channel.invalid_identity`.
    QVN_STATUS_INVALID_CHANNEL_IDENTITY = 33,
    /// @brief The window of the guide is empty, reversed or longer than fourteen days; `guide.invalid_window`.
    QVN_STATUS_INVALID_GUIDE_WINDOW = 34,
    /// @brief The archive of logos holds none for the service; `logo.absent`.
    QVN_STATUS_LOGO_ABSENT = 35,
    /// @brief The image is empty or larger than `QVN_LOGO_MAX_BYTES`; `logo.too_large`.
    QVN_STATUS_LOGO_TOO_LARGE = 36,
    /// @brief The image is not a PNG, a JPEG or a WebP; `logo.unsupported`.
    QVN_STATUS_LOGO_UNSUPPORTED = 37,
    /// @brief The archive holds `QVN_LOGO_MOST` logos for other services; `logo.store_full`.
    QVN_STATUS_LOGO_STORE_FULL = 38,
    /// @brief The session already serves the most subscriptions to events it allows, which is 64, or the HTTP interface the most streams of them, which is eight; `events.busy`.
    QVN_STATUS_EVENTS_BUSY = 39,
    /// @brief The selection of the components of a stream is empty, too long, repeats a selector or holds one that is not valid; `stream.invalid_components`.
    QVN_STATUS_INVALID_COMPONENT_SELECTION = 40,
    /// @brief Packets of a carrier arrived and no service table did within the wait of its scan; `tuner.no_service_table`. A scan reports it through `GET /scan` only.
    QVN_STATUS_NO_SERVICE_TABLE = 41
};

/// @brief Tells whether a fact is known.
enum {
    /// @brief The tables of the broadcast did not say.
    QVN_TRI_UNKNOWN = 0,
    /// @brief The fact does not hold.
    QVN_TRI_NO = 1,
    /// @brief The fact holds.
    QVN_TRI_YES = 2
};

/// @brief The levels of a line of the log; a later version may add levels, which a caller treats as errors.
enum {
    /// @brief The finest detail.
    QVN_LOG_TRACE = 0,
    /// @brief A decision or a detail of use when diagnosing.
    QVN_LOG_DEBUG = 1,
    /// @brief A step of the life of the session.
    QVN_LOG_INFO = 2,
    /// @brief Something went wrong and was recovered from.
    QVN_LOG_WARNING = 3,
    /// @brief Something went wrong and was not recovered from.
    QVN_LOG_ERROR = 4
};

/// @brief How the line-up came to be.
enum {
    /// @brief The line-up holds nothing.
    QVN_LINEUP_EMPTY = 0,
    /// @brief The line-up was read from the data folder when the session opened.
    QVN_LINEUP_RESTORED = 1,
    /// @brief The line-up is the result of a scan that completed in this session.
    QVN_LINEUP_SCANNED = 2
};

/// @brief How the last scan that ended did so.
enum {
    /// @brief No scan has ended since the session opened.
    QVN_SCAN_NONE = 0,
    /// @brief The line-up was replaced with what the scan found.
    QVN_SCAN_COMPLETED = 1,
    /// @brief The scan was stopped, or the tuner was taken or left; the line-up was kept.
    QVN_SCAN_INTERRUPTED = 2,
    /// @brief The scan found no service; the line-up was kept.
    QVN_SCAN_NOTHING_FOUND = 3
};

/// @brief How the last refresh of the guide that ended did so.
enum {
    /// @brief No refresh has ended since the session opened.
    QVN_REFRESH_NONE = 0,
    /// @brief Every carrier was visited.
    QVN_REFRESH_COMPLETED = 1,
    /// @brief The refresh was stopped.
    QVN_REFRESH_INTERRUPTED = 2,
    /// @brief A fault ended the refresh before it had visited every carrier.
    QVN_REFRESH_FAILED = 3
};

/// @brief What a service broadcasts.
enum {
    /// @brief Television.
    QVN_SERVICE_TELEVISION = 0,
    /// @brief Radio.
    QVN_SERVICE_RADIO = 1,
    /// @brief Data.
    QVN_SERVICE_DATA = 2,
    /// @brief The tables did not say.
    QVN_SERVICE_UNCLASSIFIED = 3
};

/// @brief The kind of a component of a service.
enum {
    /// @brief A video stream; `codec` holds a `QVN_VIDEO_*` value.
    QVN_COMPONENT_VIDEO = 0,
    /// @brief An audio stream; `codec` holds a `QVN_AUDIO_*` value, `purpose` a `QVN_AUDIO_PURPOSE_*` value.
    QVN_COMPONENT_AUDIO = 1,
    /// @brief A subtitle stream; `purpose` holds a `QVN_SUBTITLE_*` value, `page` the composition page.
    QVN_COMPONENT_SUBTITLE = 2,
    /// @brief A teletext stream; `purpose` holds a `QVN_TELETEXT_*` value, `page` the page.
    QVN_COMPONENT_TELETEXT = 3,
    /// @brief A data stream; `stream_type` holds its type.
    QVN_COMPONENT_DATA = 4
};

/// @brief The codec of a video stream.
enum {
    /// @brief MPEG-2 video.
    QVN_VIDEO_MPEG2 = 0,
    /// @brief H.264.
    QVN_VIDEO_H264 = 1,
    /// @brief H.265.
    QVN_VIDEO_HEVC = 2,
    /// @brief H.266.
    QVN_VIDEO_VVC = 3,
    /// @brief A codec this version does not name.
    QVN_VIDEO_UNRECOGNISED = 4
};

/// @brief The codec of an audio stream.
enum {
    /// @brief MPEG audio.
    QVN_AUDIO_MPEG = 0,
    /// @brief AAC.
    QVN_AUDIO_AAC = 1,
    /// @brief AC-3.
    QVN_AUDIO_AC3 = 2,
    /// @brief Enhanced AC-3.
    QVN_AUDIO_EAC3 = 3,
    /// @brief AC-4.
    QVN_AUDIO_AC4 = 4,
    /// @brief DTS.
    QVN_AUDIO_DTS = 5,
    /// @brief A codec this version does not name.
    QVN_AUDIO_UNRECOGNISED = 6
};

/// @brief What an audio stream is for.
enum {
    /// @brief The tables give no purpose.
    QVN_AUDIO_PURPOSE_UNSPECIFIED = 0,
    /// @brief Sound without speech.
    QVN_AUDIO_PURPOSE_CLEAN_EFFECTS = 1,
    /// @brief A mix for the hearing impaired.
    QVN_AUDIO_PURPOSE_HEARING_IMPAIRED = 2,
    /// @brief A commentary describing the picture.
    QVN_AUDIO_PURPOSE_VISUAL_COMMENTARY = 3
};

/// @brief The style of a subtitle stream.
enum {
    /// @brief Subtitles for general viewing.
    QVN_SUBTITLE_NORMAL = 0,
    /// @brief Subtitles for the hard of hearing.
    QVN_SUBTITLE_HARD_OF_HEARING = 1
};

/// @brief What a teletext stream carries.
enum {
    /// @brief The initial page.
    QVN_TELETEXT_INITIAL = 0,
    /// @brief Subtitles.
    QVN_TELETEXT_SUBTITLES = 1,
    /// @brief Programme information.
    QVN_TELETEXT_INFORMATION = 2,
    /// @brief A programme schedule.
    QVN_TELETEXT_SCHEDULE = 3,
    /// @brief Subtitles for the hearing impaired.
    QVN_TELETEXT_HEARING_IMPAIRED_SUBTITLES = 4
};

/// @brief The unit of a signal measure.
enum {
    /// @brief A count of events.
    QVN_UNIT_COUNTER = 0,
    /// @brief A percentage from 0 to 100.
    QVN_UNIT_PERCENT = 1,
    /// @brief Thousandths of a decibel.
    QVN_UNIT_MILLIDECIBEL = 2
};

/// @brief Why a read of a stream gave no bytes, or that it may give more.
enum {
    /// @brief The stream is open and the read gave bytes.
    QVN_STREAM_OPEN = 0,
    /// @brief Nothing arrived within the wait; the stream is open and can be read again.
    QVN_STREAM_IDLE = 1,
    /// @brief The reader fell behind by more than the buffer of the stream and was cut off; the end is final.
    QVN_STREAM_TOO_SLOW = 2,
    /// @brief The source ended or the session was destroyed; the end is final.
    QVN_STREAM_SOURCE_ENDED = 3
};

/// @brief Whether an event is on the air, as the broadcaster says it.
enum {
    /// @brief The broadcaster says nothing, or says a value this version does not name.
    QVN_RUNNING_UNDEFINED = 0,
    /// @brief The event is not running.
    QVN_RUNNING_NOT_RUNNING = 1,
    /// @brief The event starts in a few seconds.
    QVN_RUNNING_STARTS_SOON = 2,
    /// @brief The event is pausing.
    QVN_RUNNING_PAUSED = 3,
    /// @brief The event is on the air.
    QVN_RUNNING_RUNNING = 4,
    /// @brief The service is off the air.
    QVN_RUNNING_OFF_AIR = 5
};

/// @brief What a scan was asked to visit.
enum {
    /// @brief No scan has been started since the session opened.
    QVN_SCAN_ORIGIN_NONE = 0,
    /// @brief The plan the session is configured with.
    QVN_SCAN_ORIGIN_CONFIGURED_PLAN = 1,
    /// @brief A plan of the plan table named in the request.
    QVN_SCAN_ORIGIN_NAMED_PLAN = 2,
    /// @brief Carriers the caller chose.
    QVN_SCAN_ORIGIN_CHOSEN_CARRIERS = 3
};

/// @brief What a subscription to the teletext of a channel asks for.
enum {
    /// @brief An event each time the channel stores a page.
    QVN_TELETEXT_FEED_PAGES = 0,
    /// @brief The subtitles of one page.
    QVN_TELETEXT_FEED_CUES = 1
};

/// @brief The kind of an event of a teletext subscription.
enum {
    /// @brief A page was stored; `qvn_teletext_event::address`, `subcode` and `sequence` say which.
    QVN_TELETEXT_EVENT_PAGE_STORED = 0,
    /// @brief A subtitle of the page asked for is shown; `start_ticks`, `duration_ticks` and the lines say when and what.
    QVN_TELETEXT_EVENT_CUE = 1,
    /// @brief Changes were lost because the subscriber fell behind, or because a subtitle could not be made for it.
    QVN_TELETEXT_EVENT_MISSED = 2,
    /// @brief The teletext of the channel ended; `end_reason` says why. It is the last event, delivered once.
    QVN_TELETEXT_EVENT_ENDED = 3
};

/// @brief Why the teletext of a channel ended for a subscriber.
enum {
    /// @brief The channel was lost: the tuner left or the session was destroyed.
    QVN_TELETEXT_END_SOURCE_ENDED = 0,
    /// @brief The stream of the channel fell behind and was cut off.
    QVN_TELETEXT_END_TOO_SLOW = 1,
    /// @brief The channel sent nothing for longer than the patience of the session.
    QVN_TELETEXT_END_SILENT = 2,
    /// @brief The session of the channel was stopped.
    QVN_TELETEXT_END_STOPPED = 3,
    /// @brief Reading or decoding failed.
    QVN_TELETEXT_END_FAILED = 4
};

/// @brief The colour of a cell of a teletext page, in the order the standard numbers them.
enum {
    /// @brief Black.
    QVN_TELETEXT_COLOUR_BLACK = 0,
    /// @brief Red.
    QVN_TELETEXT_COLOUR_RED = 1,
    /// @brief Green.
    QVN_TELETEXT_COLOUR_GREEN = 2,
    /// @brief Yellow.
    QVN_TELETEXT_COLOUR_YELLOW = 3,
    /// @brief Blue.
    QVN_TELETEXT_COLOUR_BLUE = 4,
    /// @brief Magenta.
    QVN_TELETEXT_COLOUR_MAGENTA = 5,
    /// @brief Cyan.
    QVN_TELETEXT_COLOUR_CYAN = 6,
    /// @brief White.
    QVN_TELETEXT_COLOUR_WHITE = 7
};

/// @brief How a cell of a teletext page is drawn; the values add up.
enum {
    /// @brief The foreground flashes.
    QVN_TELETEXT_CELL_FLASHING = 1,
    /// @brief The cell is inside a box, the area a newsflash or a subtitle shows.
    QVN_TELETEXT_CELL_BOXED = 2,
    /// @brief The cell is shown as a space until it is revealed.
    QVN_TELETEXT_CELL_CONCEALED = 4,
    /// @brief The character is a block mosaic.
    QVN_TELETEXT_CELL_MOSAIC = 8,
    /// @brief The mosaic is drawn with a border around each block.
    QVN_TELETEXT_CELL_SEPARATED_MOSAIC = 16,
    /// @brief The cell is the upper half of a double-height character.
    QVN_TELETEXT_CELL_DOUBLE_HEIGHT_UPPER = 32,
    /// @brief The cell is the lower half of a double-height character.
    QVN_TELETEXT_CELL_DOUBLE_HEIGHT_LOWER = 64
};

/// @brief The control bits of the header of a teletext page; the values add up.
enum {
    /// @brief The packets of an earlier transmission of the page are to be erased.
    QVN_TELETEXT_HEADER_ERASE = 1,
    /// @brief The page is a newsflash.
    QVN_TELETEXT_HEADER_NEWSFLASH = 2,
    /// @brief The page is a subtitle.
    QVN_TELETEXT_HEADER_SUBTITLE = 4,
    /// @brief The data of row 0 is not displayed.
    QVN_TELETEXT_HEADER_SUPPRESS_HEADER = 8,
    /// @brief The page changed since its last transmission.
    QVN_TELETEXT_HEADER_UPDATE = 16,
    /// @brief The page is not in the numerical order of a sequence.
    QVN_TELETEXT_HEADER_INTERRUPTED = 32,
    /// @brief The data of rows 1 to 24 is not displayed.
    QVN_TELETEXT_HEADER_INHIBIT_DISPLAY = 64,
    /// @brief The service is in serial mode.
    QVN_TELETEXT_HEADER_SERIAL = 128
};

/// @brief The image format of a logo, as the first bytes of the image tell it.
enum {
    /// @brief PNG.
    QVN_LOGO_PNG = 0,
    /// @brief JPEG.
    QVN_LOGO_JPEG = 1,
    /// @brief WebP.
    QVN_LOGO_WEBP = 2
};

/// @brief The most bytes a logo holds.
#define QVN_LOGO_MAX_BYTES 262144
/// @brief The most logos the archive holds, one for each service.
#define QVN_LOGO_MOST 2048
/// @brief The rows of a teletext page, row 0 the header.
#define QVN_TELETEXT_ROWS 25
/// @brief The columns of a teletext page.
#define QVN_TELETEXT_COLUMNS 40
/// @brief The cells of a teletext page, row by row.
#define QVN_TELETEXT_CELLS (QVN_TELETEXT_ROWS * QVN_TELETEXT_COLUMNS)
/// @brief Makes the address of a teletext page from its magazine, from 1 to 8, and its page number, from 0x00 to 0xFF.
/// @details `QVN_TELETEXT_ADDRESS(1, 0x00)` is page 100 and `QVN_TELETEXT_ADDRESS(8, 0xA5)` is page 8a5. The magazine is cut to four bits and the page number to eight, so that neither can disturb the other. The expression has the type `uint32_t`.
#define QVN_TELETEXT_ADDRESS(magazine, page) (((((uint32_t)(magazine)) & 0xFU) << 8) | (((uint32_t)(page)) & 0xFFU))
/// @brief The most carriers one call of `qvn_session_start_scan_carriers` takes.
#define QVN_SCAN_MOST_CARRIERS 64
/// @brief The longest a wait of a teletext call lasts, in milliseconds; a longer one is cut to it.
#define QVN_TELETEXT_LONGEST_WAIT_MS 10000
/// @brief The last sub-code a teletext page can carry.
#define QVN_TELETEXT_LAST_SUBCODE 0x3F7F

/// @brief What a device is doing.
enum {
    /// @brief The device is present and none of its tuners is held.
    QVN_DEVICE_READY = 0,
    /// @brief A tuner of the device is held and has not locked yet.
    QVN_DEVICE_TUNING = 1,
    /// @brief A tuner of the device is held and locked.
    QVN_DEVICE_LOCKED = 2,
    /// @brief The system no longer lists the device; it keeps its position until it is connected again.
    QVN_DEVICE_REMOVED = 3,
    /// @brief The last attempt to open or tune the device failed.
    QVN_DEVICE_ERROR = 4
};

/// @brief How a device is connected to the machine.
enum {
    /// @brief USB.
    QVN_CONNECTION_USB = 0,
    /// @brief The network.
    QVN_CONNECTION_NETWORK = 1,
    /// @brief PCI Express.
    QVN_CONNECTION_PCIE = 2,
    /// @brief The platform does not say.
    QVN_CONNECTION_UNKNOWN = 3
};

/// @brief What holds a tuner.
enum {
    /// @brief Nobody.
    QVN_TUNER_FREE = 0,
    /// @brief One or more viewers.
    QVN_TUNER_VIEWING = 1,
    /// @brief A recording lease.
    QVN_TUNER_RECORDING = 2,
    /// @brief A scan.
    QVN_TUNER_SCANNING = 3,
    /// @brief The refresh of the guide.
    QVN_TUNER_REFRESHING = 4,
    /// @brief A signal probe.
    QVN_TUNER_PROBING = 5
};

/// @brief What happened to a device, in a `qvn_device_event`.
enum {
    /// @brief The system lists a device it did not list before.
    QVN_DEVICE_CHANGE_ADDED = 0,
    /// @brief The state of the device changed.
    QVN_DEVICE_CHANGE_STATE = 1,
    /// @brief The system no longer lists the device.
    QVN_DEVICE_CHANGE_REMOVED = 2
};

/// @brief What happened to the guide, in a `qvn_guide_update_event`.
enum {
    /// @brief The guide holds events it did not hold.
    QVN_GUIDE_CHANGE_UPDATED = 0,
    /// @brief A refresh of the guide ended; `outcome` holds a `QVN_REFRESH_*` value.
    QVN_GUIDE_CHANGE_REFRESH_FINISHED = 1
};

/// @brief What happened to a recording lease, in a `qvn_lease_event`.
enum {
    /// @brief A lease was taken.
    QVN_LEASE_CHANGE_TAKEN = 0,
    /// @brief A lease was released.
    QVN_LEASE_CHANGE_RELEASED = 1,
    /// @brief A lease no stream opened was dropped after its time ran out.
    QVN_LEASE_CHANGE_EXPIRED = 2
};

/// @brief A catalog of the ways of receiving this build brings; sessions are opened from it.
typedef struct qvn_catalog qvn_catalog;
/// @brief A receiving device with its line-up, its scans, its guide and its streams.
typedef struct qvn_session qvn_session;
/// @brief The stream of one channel, read by one viewer; destroying it gives the tuner back.
typedef struct qvn_stream qvn_stream;
/// @brief A list of texts, a snapshot that owns them.
typedef struct qvn_strings qvn_strings;
/// @brief One text, a snapshot that owns it.
typedef struct qvn_text qvn_text;
/// @brief The channels of a line-up, a snapshot that owns their texts and components.
typedef struct qvn_channels qvn_channels;
/// @brief The state of a scan, a snapshot that owns its bands and its preview.
typedef struct qvn_scan_report qvn_scan_report;
/// @brief What each channel shows now and what follows, a snapshot that owns its texts.
typedef struct qvn_guide qvn_guide;
/// @brief What each tuner measures, a snapshot.
typedef struct qvn_signal qvn_signal;
/// @brief The plans a scan may ask with what is known of each, a snapshot that owns their texts.
typedef struct qvn_plans qvn_plans;
/// @brief The events of the guide in a window of time, a snapshot that owns their texts.
typedef struct qvn_guide_events qvn_guide_events;
/// @brief The teletext pages a channel has sent, a snapshot.
typedef struct qvn_teletext_index qvn_teletext_index;
/// @brief One decoded teletext page, a snapshot.
typedef struct qvn_teletext_page qvn_teletext_page;
/// @brief A subscription to the teletext of one channel; destroying it ends the delivery.
typedef struct qvn_teletext_subscription qvn_teletext_subscription;
/// @brief The logo of a service, a snapshot that owns its image and its texts.
typedef struct qvn_logo qvn_logo;
/// @brief The devices of the machine, a snapshot that owns their texts.
typedef struct qvn_devices qvn_devices;
/// @brief What holds each tuner, a snapshot.
typedef struct qvn_tuners qvn_tuners;
/// @brief The recording leases that are held, a snapshot that owns their identifiers.
typedef struct qvn_leases qvn_leases;
/// @brief A tuner held for a recording; destroying it gives the tuner back.
typedef struct qvn_lease qvn_lease;
/// @brief The connection of the callbacks of a session to its events; destroying it disconnects them.
typedef struct qvn_subscription qvn_subscription;
/// @brief The network frontends of a session; destroying it stops them.
typedef struct qvn_server qvn_server;
/// @brief The components a stream delivers, a snapshot that owns their texts.
typedef struct qvn_components qvn_components;
/// @brief The end of a subscription, named before the functions that receive it.
typedef struct qvn_ended_event qvn_ended_event;

/// @brief Receives one line of the log.
/// @details The library calls it from any thread it owns, concurrently, with at most five lines a minute for one place of the
/// code and one level. It must return quickly, must not throw or jump out of the call and must not call into the library. The
/// message ends with a zero byte, holds no file path, no channel name and no personal data, is cut at 511 bytes and is valid during the call only.
/// @param user The pointer given in `qvn_options::log_user`.
/// @param level A `QVN_LOG_*` value.
/// @param message The text.
/// @param length The number of bytes of the text before its zero byte.
typedef void (*qvn_log_function)(void* user, uint32_t level, const char* message, uint64_t length);

/// @brief Holds what a session is made from.
/// @details Start from `qvn_options_init`. A null text takes the default of the same option of the C++ interface.
typedef struct qvn_options {
    /// @brief The `sizeof` this structure had when the caller compiled.
    uint32_t struct_size;
    /// @brief The longest wait for a tuner to lock, in milliseconds: more than zero and no more than sixty thousand.
    uint32_t lock_wait_ms;
    /// @brief The way of receiving by its name in the catalog; null takes `tsduck`.
    const char* backend;
    /// @brief The tuner, the recording or the address the backend receives from; null takes `:0`.
    const char* source;
    /// @brief The folder that keeps the line-up between runs; null or empty keeps nothing.
    const char* data_folder;
    /// @brief The plan a scan asks when none is named; null or empty takes the first of the plan table.
    const char* plan;
    /// @brief The text of a plan table that replaces the compiled one; null or empty keeps the compiled one.
    const char* plan_table;
    /// @brief Receives the lines the library writes; null writes none. It and `log_user` must outlive the session.
    qvn_log_function log_function;
    /// @brief The pointer handed to `log_function`.
    void* log_user;
} qvn_options;

/// @brief One component of a service: a stream with its packet identifier.
typedef struct qvn_component {
    /// @brief The `sizeof` this structure had when the caller compiled.
    uint32_t struct_size;
    /// @brief A `QVN_COMPONENT_*` value.
    uint32_t kind;
    /// @brief The packet identifier.
    uint32_t pid;
    /// @brief The codec of a video or audio stream; zero for the other kinds.
    uint32_t codec;
    /// @brief The purpose of an audio stream, the style of a subtitle stream or the purpose of a teletext stream.
    uint32_t purpose;
    /// @brief The composition page of a subtitle stream or the page of a teletext stream.
    uint32_t page;
    /// @brief The ancillary page of a subtitle stream.
    uint32_t ancillary_page;
    /// @brief The type of a data stream.
    uint32_t stream_type;
    /// @brief The language as three letters, or an empty text; borrowed from the snapshot.
    const char* language;
} qvn_component;

/// @brief One channel of the line-up with what the tables say of its service.
typedef struct qvn_channel {
    /// @brief The `sizeof` this structure had when the caller compiled.
    uint32_t struct_size;
    /// @brief The number the line-up gives the channel.
    uint32_t number;
    /// @brief The identifier of the original network.
    uint32_t original_network;
    /// @brief The identifier of the transport stream.
    uint32_t transport_stream;
    /// @brief The identifier of the service.
    uint32_t service;
    /// @brief A `QVN_SERVICE_*` value.
    uint32_t kind;
    /// @brief Nonzero when `service_type` was read from the service description table.
    uint32_t has_service_type;
    /// @brief The service type the network announces; zero when `has_service_type` is zero.
    uint32_t service_type;
    /// @brief A `QVN_TRI_*` value: whether a conditional access system scrambles the service.
    uint32_t scrambled;
    /// @brief A `QVN_TRI_*` value: whether the service is high definition.
    uint32_t high_definition;
    /// @brief Nonzero when the programme map was read; the list of components is then complete, and may be empty.
    uint32_t components_known;
    /// @brief The number of components `qvn_channels_component` gives for this channel.
    uint32_t component_count;
    /// @brief The frequency of the carrier in hertz; zero when it is not known.
    uint64_t frequency_hz;
    /// @brief The name the broadcaster gives the service; borrowed from the snapshot.
    const char* name;
    /// @brief The provider the network names, or an empty text; borrowed from the snapshot.
    const char* provider;
    /// @brief Nonzero when the archive of logos holds a logo for the identity of the service.
    uint32_t has_logo;
    /// @brief A `QVN_LOGO_*` value, read only when `has_logo` is nonzero.
    uint32_t logo_format;
    /// @brief The size of the logo in bytes, read only when `has_logo` is nonzero.
    uint64_t logo_size;
    /// @brief The version of the logo, 32 lowercase hexadecimal digits, or an empty text; borrowed from the snapshot.
    const char* logo_version;
} qvn_channel;

/// @brief Where a scan stands.
typedef struct qvn_scan_status {
    /// @brief The `sizeof` this structure had when the caller compiled.
    uint32_t struct_size;
    /// @brief Nonzero while a scan runs.
    uint32_t running;
    /// @brief A `QVN_SCAN_*` value.
    uint32_t outcome;
    /// @brief Nonzero when this attempt resumes an interrupted scan and `resumed_from` is set.
    uint32_t has_resumed_from;
    /// @brief The number of bands `qvn_scan_report_band` gives.
    uint32_t band_count;
    /// @brief The number of names `qvn_scan_report_preview` gives.
    uint32_t preview_count;
    /// @brief The carrier groups consumed so far.
    uint64_t asked;
    /// @brief The carrier groups the scan has to ask, those discovered on the way included.
    uint64_t total;
    /// @brief The services found so far.
    uint64_t services;
    /// @brief The number of groups consumed before this attempt.
    uint64_t resumed_from;
    /// @brief The latest generation reserved for a scan.
    uint64_t generation;
    /// @brief A `QVN_SCAN_ORIGIN_*` value: what the running scan or the last one was asked to visit.
    uint32_t origin;
    /// @brief Reserved, zero.
    uint32_t reserved;
    /// @brief The name of the plan a request named, or an empty text for the configured plan, for carriers and when no scan ran; borrowed from the snapshot.
    const char* plan;
} qvn_scan_status;

/// @brief One carrier group of a scan.
typedef struct qvn_scan_band {
    /// @brief The `sizeof` this structure had when the caller compiled.
    uint32_t struct_size;
    /// @brief Nonzero when the group has been asked and `services` is set.
    uint32_t has_services;
    /// @brief The frequency the group asks, in hertz.
    uint64_t frequency_hz;
    /// @brief The number of services read from the group.
    uint64_t services;
} qvn_scan_band;

/// @brief The channel of an entry of the guide.
typedef struct qvn_channel_guide {
    /// @brief The `sizeof` this structure had when the caller compiled.
    uint32_t struct_size;
    /// @brief The number of the channel.
    uint32_t number;
    /// @brief Nonzero when the channel has an event on the air now; `qvn_guide_get_event` then gives it with slot zero.
    uint32_t has_now;
    /// @brief Nonzero when the channel has an event that follows; `qvn_guide_get_event` then gives it with slot one.
    uint32_t has_next;
    /// @brief The name of the channel; borrowed from the snapshot.
    const char* name;
} qvn_channel_guide;

/// @brief One event of the guide.
typedef struct qvn_guide_event {
    /// @brief The `sizeof` this structure had when the caller compiled.
    uint32_t struct_size;
    /// @brief The identifier of the event within its service.
    uint32_t event;
    /// @brief The number of genres `qvn_guide_get_genre` gives.
    uint32_t genre_count;
    /// @brief The number of ratings `qvn_guide_get_rating` gives.
    uint32_t rating_count;
    /// @brief The start, in seconds since 1970-01-01 00:00:00 UTC.
    int64_t start;
    /// @brief The stop, in seconds since 1970-01-01 00:00:00 UTC.
    int64_t stop;
    /// @brief The title; borrowed from the snapshot.
    const char* title;
    /// @brief The short description; borrowed from the snapshot.
    const char* description;
    /// @brief The extended description; borrowed from the snapshot.
    const char* extended_description;
    /// @brief A `QVN_RUNNING_*` value.
    uint32_t running_status;
    /// @brief Reserved, zero.
    uint32_t reserved;
    /// @brief The CRID of the series as `crid://<authority>/<identifier>`, or an empty text; borrowed from the snapshot.
    const char* series_crid;
    /// @brief The CRID of the episode in the same form, or an empty text; borrowed from the snapshot.
    const char* episode_crid;
} qvn_guide_event;

/// @brief The age rating of an event for one country.
typedef struct qvn_guide_rating {
    /// @brief The `sizeof` this structure had when the caller compiled.
    uint32_t struct_size;
    /// @brief The minimum age in years.
    uint32_t age;
    /// @brief The country as three letters; borrowed from the snapshot.
    const char* country;
} qvn_guide_rating;

/// @brief How the clock of the machine stood against the time the multiplexes broadcast.
typedef struct qvn_clock_comparison {
    /// @brief The `sizeof` this structure had when the caller compiled.
    uint32_t struct_size;
    /// @brief Nonzero when a time table has been read; the other fields are zero otherwise.
    uint32_t available;
    /// @brief Nonzero when the skew is more than a limit the library calls suspect.
    uint32_t suspect;
    /// @brief Reserved, zero.
    uint32_t reserved;
    /// @brief The broadcast time minus the local time, in seconds.
    int64_t skew_seconds;
    /// @brief The instant of the last comparison by the clock of the machine, in seconds since 1970-01-01 00:00:00 UTC.
    int64_t observed;
} qvn_clock_comparison;

/// @brief Where a refresh of the guide stands.
typedef struct qvn_guide_refresh_status {
    /// @brief The `sizeof` this structure had when the caller compiled.
    uint32_t struct_size;
    /// @brief Nonzero while a refresh runs.
    uint32_t running;
    /// @brief A `QVN_REFRESH_*` value.
    uint32_t outcome;
    /// @brief Nonzero when the last request to start a refresh was refused and `refusal` holds why.
    uint32_t has_refusal;
    /// @brief The `qvn_status` that says why the last request to start was refused.
    int32_t refusal;
    /// @brief Reserved, zero.
    uint32_t reserved;
    /// @brief The carriers the refresh has to visit.
    uint64_t total;
    /// @brief The carriers visited so far.
    uint64_t visited;
    /// @brief The carriers given up.
    uint64_t skipped;
    /// @brief The events the guide holds now.
    uint64_t events;
} qvn_guide_refresh_status;

/// @brief What one tuner measures.
typedef struct qvn_signal_reading {
    /// @brief The `sizeof` this structure had when the caller compiled.
    uint32_t struct_size;
    /// @brief The zero-based index of the tuner.
    uint32_t tuner;
    /// @brief Nonzero when the tuner is open and its reading was taken; the other fields are zero otherwise.
    uint32_t available;
    /// @brief Nonzero when the tuner holds its lock.
    uint32_t locked;
    /// @brief Nonzero when the device reports the strength.
    uint32_t has_strength;
    /// @brief A `QVN_UNIT_*` value for `strength`.
    uint32_t strength_unit;
    /// @brief Nonzero when the device reports the ratio of the signal to the noise.
    uint32_t has_noise_ratio;
    /// @brief A `QVN_UNIT_*` value for `noise_ratio`.
    uint32_t noise_ratio_unit;
    /// @brief Nonzero when the device reports the quality.
    uint32_t has_quality;
    /// @brief A `QVN_UNIT_*` value for `quality`.
    uint32_t quality_unit;
    /// @brief The strength, in `strength_unit`.
    int64_t strength;
    /// @brief The ratio of the signal to the noise, in `noise_ratio_unit`.
    int64_t noise_ratio;
    /// @brief The quality, in `quality_unit`.
    int64_t quality;
    /// @brief Nonzero when a signal probe holds the tuner.
    uint32_t probe;
    /// @brief Reserved, zero.
    uint32_t reserved;
} qvn_signal_reading;

/// @brief One plan of the plan table.
typedef struct qvn_plan_info {
    /// @brief The `sizeof` this structure had when the caller compiled.
    uint32_t struct_size;
    /// @brief The number of carrier groups a scan of the plan visits.
    uint32_t carriers;
    /// @brief The number of countries `qvn_plans_country` gives.
    uint32_t country_count;
    /// @brief The number of reception systems `qvn_plans_system` gives.
    uint32_t system_count;
    /// @brief The longest a scan of the plan takes when nothing locks, in seconds; an estimate.
    uint64_t estimated_seconds;
    /// @brief The name a scan asks the plan by; borrowed from the snapshot.
    const char* name;
    /// @brief A stable name in English, never translated; borrowed from the snapshot.
    const char* title;
} qvn_plan_info;

/// @brief What the archive holds for a service: the image and what is known of it.
typedef struct qvn_logo_info {
    /// @brief The `sizeof` this structure had when the caller compiled.
    uint32_t struct_size;
    /// @brief A `QVN_LOGO_*` value.
    uint32_t format;
    /// @brief The size of the image in bytes.
    uint64_t size;
    /// @brief The media type, such as `image/png`; borrowed from the snapshot.
    const char* content_type;
    /// @brief The version of the image, 32 lowercase hexadecimal digits; borrowed from the snapshot.
    const char* version;
    /// @brief The image, `size` bytes; borrowed from the snapshot.
    const uint8_t* bytes;
} qvn_logo_info;

/// @brief One page of the index of a channel, with the number of its sub-codes.
typedef struct qvn_teletext_entry {
    /// @brief The `sizeof` this structure had when the caller compiled.
    uint32_t struct_size;
    /// @brief The address of the page: the magazine, from 1 to 8, times 256 plus the page number, so that `0x100` is page 100 and `0x8a5` is page 8a5.
    uint32_t address;
    /// @brief The number of sub-codes `qvn_teletext_index_subcode` gives for the page.
    uint32_t subcode_count;
    /// @brief Reserved, zero.
    uint32_t reserved;
} qvn_teletext_entry;

/// @brief The header of a teletext page.
typedef struct qvn_teletext_info {
    /// @brief The `sizeof` this structure had when the caller compiled.
    uint32_t struct_size;
    /// @brief The address of the page, as `qvn_teletext_entry::address` gives it.
    uint32_t address;
    /// @brief The sub-code, from 0x0000 to 0x3F7F.
    uint32_t subcode;
    /// @brief A bit set of `QVN_TELETEXT_HEADER_*` values.
    uint32_t header_flags;
    /// @brief The national option designation, from 0 to 7.
    uint32_t national_option;
    /// @brief Nonzero when the packet that carried the page had a time stamp and `pts` is set.
    uint32_t has_pts;
    /// @brief The 90 kHz time stamp of the packet that carried the page.
    uint64_t pts;
} qvn_teletext_info;

/// @brief One cell of a teletext page.
typedef struct qvn_teletext_cell {
    /// @brief The `sizeof` this structure had when the caller compiled.
    uint32_t struct_size;
    /// @brief The character as a Unicode code point; a space where nothing is shown.
    uint32_t character;
    /// @brief The combining mark that goes with the character, or zero.
    uint32_t combining;
    /// @brief The colour of the character, a `QVN_TELETEXT_COLOUR_*` value.
    uint32_t foreground;
    /// @brief The colour behind the character, a `QVN_TELETEXT_COLOUR_*` value.
    uint32_t background;
    /// @brief A bit set of `QVN_TELETEXT_CELL_*` values.
    uint32_t flags;
} qvn_teletext_cell;

/// @brief One event of a teletext subscription; valid during the call of the callback only.
typedef struct qvn_teletext_event {
    /// @brief The `sizeof` this structure had when the library compiled; a caller reads no field past it.
    uint32_t struct_size;
    /// @brief A `QVN_TELETEXT_EVENT_*` value.
    uint32_t kind;
    /// @brief The address of the page of a `QVN_TELETEXT_EVENT_PAGE_STORED`, as `qvn_teletext_entry::address` gives it.
    uint32_t address;
    /// @brief The sub-code of a `QVN_TELETEXT_EVENT_PAGE_STORED`.
    uint32_t subcode;
    /// @brief A `QVN_TELETEXT_END_*` value, for a `QVN_TELETEXT_EVENT_ENDED`.
    uint32_t end_reason;
    /// @brief The number of lines of a `QVN_TELETEXT_EVENT_CUE`.
    uint32_t line_count;
    /// @brief The number the change of a `QVN_TELETEXT_EVENT_PAGE_STORED` got, as `qvn_teletext_index_sequence` counts the changes of the channel.
    uint64_t sequence;
    /// @brief The start of a cue, in 90 kHz ticks of the time stamps of the stream.
    uint64_t start_ticks;
    /// @brief The duration of a cue, in 90 kHz ticks.
    uint64_t duration_ticks;
    /// @brief The lines of a cue, `line_count` texts in UTF-8 and then a null pointer, so that `lines[line_count]` is null; null for any other kind.
    const char* const* lines;
    /// @brief The number of the event within its subscription; a gap between two numbers delivered counts the events replaced while they waited.
    uint64_t event_sequence;
    /// @brief The events dropped, for a `QVN_TELETEXT_EVENT_MISSED`; it adds up when more are dropped while the event waits.
    uint64_t missed;
} qvn_teletext_event;

/// @brief Receives the events of a subscription to the teletext of a channel.
/// @details The library calls it from a thread of its own, one event after another and never at the same time with itself, in the order
/// the events happened. It does not hold a lock of the session, so it may call the functions of the library, including destroying its own
/// subscription, which takes effect when it returns. It must return quickly, must not throw or jump out of the call. A caller that falls
/// behind by more than 64 events loses the oldest and is told with `QVN_TELETEXT_EVENT_MISSED`. `QVN_TELETEXT_EVENT_ENDED` comes last, once.
/// @param user The pointer given to `qvn_session_teletext_subscribe`.
/// @param event The event, valid during the call.
typedef void (*qvn_teletext_function)(void* user, const qvn_teletext_event* event);

/// @brief One device of the machine.
typedef struct qvn_device {
    /// @brief The `sizeof` this structure had when the caller compiled.
    uint32_t struct_size;
    /// @brief A `QVN_DEVICE_*` value.
    uint32_t state;
    /// @brief A `QVN_CONNECTION_*` value.
    uint32_t connection;
    /// @brief Nonzero when `vendor_id` is set.
    uint32_t has_vendor_id;
    /// @brief The USB vendor identifier.
    uint32_t vendor_id;
    /// @brief Nonzero when `product_id` is set.
    uint32_t has_product_id;
    /// @brief The USB product identifier.
    uint32_t product_id;
    /// @brief The number of reception systems `qvn_devices_system` gives for this device.
    uint32_t system_count;
    /// @brief The name the system gives the device; borrowed from the snapshot.
    const char* name;
    /// @brief The detail that tells two devices of one name apart, or an empty text; borrowed from the snapshot.
    const char* detail;
} qvn_device;

/// @brief What holds one tuner and what has passed through it.
typedef struct qvn_tuner {
    /// @brief The `sizeof` this structure had when the caller compiled.
    uint32_t struct_size;
    /// @brief A `QVN_TUNER_*` value.
    uint32_t use;
    /// @brief Nonzero when `device` is set.
    uint32_t has_device;
    /// @brief Nonzero when `channel` is set.
    uint32_t has_channel;
    /// @brief The number of the channel the tuner is on.
    uint32_t channel;
    /// @brief Reserved, zero.
    uint32_t reserved;
    /// @brief The zero-based index of the tuner.
    uint64_t index;
    /// @brief The position of the device the tuner is made on, in the list `qvn_session_devices` gives.
    uint64_t device;
    /// @brief The viewers reading the multiplex of the tuner.
    uint64_t viewers;
    /// @brief The recording leases holding the tuner.
    uint64_t leases;
    /// @brief The bytes of transport stream delivered for the current multiplex.
    uint64_t bytes;
    /// @brief The continuity errors found in them.
    uint64_t continuity_errors;
    /// @brief The packets among them delivered with the transport error indicator set. A caller whose `struct_size` ends before this
    /// field reads none.
    uint64_t flagged_packets;
} qvn_tuner;

/// @brief A recording lease that is held.
typedef struct qvn_lease_info {
    /// @brief The `sizeof` this structure had when the caller compiled.
    uint32_t struct_size;
    /// @brief The number of the channel the lease holds.
    uint32_t channel;
    /// @brief The zero-based index of the tuner the lease holds.
    uint64_t tuner;
    /// @brief The opaque identifier; borrowed from the snapshot or the lease.
    const char* id;
} qvn_lease_info;

/// @brief How a session stands.
typedef struct qvn_health {
    /// @brief The `sizeof` this structure had when the caller compiled.
    uint32_t struct_size;
    /// @brief A `QVN_LINEUP_*` value.
    uint32_t lineup;
    /// @brief Nonzero when the last attempt to start a scan was refused and `scan_refusal` holds why.
    uint32_t has_scan_refusal;
    /// @brief The `qvn_status` of the refusal.
    int32_t scan_refusal;
    /// @brief The lines the log failed to write since the session opened.
    uint64_t log_failures;
} qvn_health;

/// @brief The progress of a scan, or its end.
typedef struct qvn_scan_event {
    /// @brief The `sizeof` this structure had when the library compiled.
    uint32_t struct_size;
    /// @brief Nonzero when the scan ended.
    uint32_t finished;
    /// @brief A `QVN_SCAN_*` value; `QVN_SCAN_NONE` while the scan runs.
    uint32_t outcome;
    /// @brief Reserved, zero.
    uint32_t reserved;
    /// @brief The carrier groups consumed so far.
    uint64_t asked;
    /// @brief The carrier groups the scan has to ask.
    uint64_t total;
    /// @brief The services found so far.
    uint64_t services;
} qvn_scan_event;

/// @brief The line-up changed.
typedef struct qvn_lineup_event {
    /// @brief The `sizeof` this structure had when the library compiled.
    uint32_t struct_size;
    /// @brief A `QVN_LINEUP_*` value.
    uint32_t origin;
    /// @brief The channels the line-up holds.
    uint64_t channels;
} qvn_lineup_event;

/// @brief A device was added, removed or changed state.
typedef struct qvn_device_event {
    /// @brief The `sizeof` this structure had when the library compiled.
    uint32_t struct_size;
    /// @brief A `QVN_DEVICE_CHANGE_*` value.
    uint32_t change;
    /// @brief A `QVN_DEVICE_*` value: the state after the change.
    uint32_t state;
    /// @brief Reserved, zero.
    uint32_t reserved;
    /// @brief The position of the device in the list `qvn_session_devices` gives.
    uint64_t ordinal;
} qvn_device_event;

/// @brief The guide changed.
typedef struct qvn_guide_update_event {
    /// @brief The `sizeof` this structure had when the library compiled.
    uint32_t struct_size;
    /// @brief A `QVN_GUIDE_CHANGE_*` value.
    uint32_t change;
    /// @brief A `QVN_REFRESH_*` value; `QVN_REFRESH_NONE` for an update.
    uint32_t outcome;
    /// @brief Reserved, zero.
    uint32_t reserved;
    /// @brief The events the guide holds.
    uint64_t events;
} qvn_guide_update_event;

/// @brief A recording lease was taken, released or expired. It names no identifier.
typedef struct qvn_lease_event {
    /// @brief The `sizeof` this structure had when the library compiled.
    uint32_t struct_size;
    /// @brief A `QVN_LEASE_CHANGE_*` value.
    uint32_t change;
    /// @brief The number of the channel the lease holds.
    uint32_t channel;
    /// @brief Reserved, zero.
    uint32_t reserved;
    /// @brief The zero-based index of the tuner the lease holds.
    uint64_t tuner;
} qvn_lease_event;

/// @brief What holds a tuner changed.
typedef struct qvn_tuner_event {
    /// @brief The `sizeof` this structure had when the library compiled.
    uint32_t struct_size;
    /// @brief A `QVN_TUNER_*` value: what holds the tuner now.
    uint32_t use;
    /// @brief Nonzero when `channel` is set.
    uint32_t has_channel;
    /// @brief The number of the channel the tuner is on.
    uint32_t channel;
    /// @brief The zero-based index of the tuner.
    uint64_t index;
} qvn_tuner_event;

/// @brief Events were lost because the callbacks fell behind.
typedef struct qvn_lagged_event {
    /// @brief The `sizeof` this structure had when the library compiled.
    uint32_t struct_size;
    /// @brief Reserved, zero.
    uint32_t reserved;
    /// @brief The events dropped.
    uint64_t missed;
} qvn_lagged_event;

/// @brief Receives the progress or the end of a scan.
/// @param user The pointer given in `qvn_event_callbacks::user`.
/// @param sequence The number of the event within its subscription; a gap is a count of the events replaced while they waited.
/// @param event The event, valid during the call only.
typedef void (*qvn_scan_event_function)(void* user, uint64_t sequence, const qvn_scan_event* event);
/// @brief Receives a change of the line-up. Parameters as `qvn_scan_event_function`.
typedef void (*qvn_lineup_event_function)(void* user, uint64_t sequence, const qvn_lineup_event* event);
/// @brief Receives a device added, removed or changed. Parameters as `qvn_scan_event_function`.
typedef void (*qvn_device_event_function)(void* user, uint64_t sequence, const qvn_device_event* event);
/// @brief Receives a change of the guide. Parameters as `qvn_scan_event_function`.
typedef void (*qvn_guide_update_event_function)(void* user, uint64_t sequence, const qvn_guide_update_event* event);
/// @brief Receives a recording lease taken, released or expired. Parameters as `qvn_scan_event_function`.
typedef void (*qvn_lease_event_function)(void* user, uint64_t sequence, const qvn_lease_event* event);
/// @brief Receives a change of what holds a tuner. Parameters as `qvn_scan_event_function`.
typedef void (*qvn_tuner_event_function)(void* user, uint64_t sequence, const qvn_tuner_event* event);
/// @brief Receives the count of events lost. Parameters as `qvn_scan_event_function`.
typedef void (*qvn_lagged_event_function)(void* user, uint64_t sequence, const qvn_lagged_event* event);
/// @brief Receives the end of the subscription. Parameters as `qvn_scan_event_function`.
typedef void (*qvn_ended_event_function)(void* user, uint64_t sequence, const qvn_ended_event* event);

/// @brief Why a subscription ended, in a `qvn_ended_event`.
enum {
    /// @brief The session was destroyed.
    QVN_END_SESSION_CLOSED = 0
};

/// @brief The subscription ended and no event follows. It is delivered last and once, and never after the subscription was destroyed.
typedef struct qvn_ended_event {
    /// @brief The `sizeof` this structure had when the library compiled.
    uint32_t struct_size;
    /// @brief A `QVN_END_*` value.
    uint32_t reason;
} qvn_ended_event;

/// @brief The functions a subscription calls, one for each kind of event; a null one asks for none of that kind.
/// @details The library calls them from a thread it owns, one thread for each subscription, so two calls of one subscription never
/// overlap and arrive in the order of the queue. A function may be slow: the queue holds 64 events, and a subscription that falls
/// behind loses the events that overflow it and receives `on_lagged`, with the count lost, in their place; it goes on after that and
/// is not ended. A function must not throw or jump out of the call; it may call any function of
/// the interface on the session, with no lock of the library held, and may destroy its own subscription, which takes effect
/// when it returns; it must not destroy the session, nor a server that serves it. `on_lagged` and `on_ended` are called for every
/// subscription that sets them, whatever kinds it asks for, but they do not make a subscription: at least one of the six functions of a
/// kind must be set. `user` and the functions must outlive the subscription.
typedef struct qvn_event_callbacks {
    /// @brief The `sizeof` this structure had when the caller compiled.
    uint32_t struct_size;
    /// @brief Reserved, zero.
    uint32_t reserved;
    /// @brief The pointer handed to every function.
    void* user;
    /// @brief Called for the progress or the end of a scan.
    qvn_scan_event_function on_scan;
    /// @brief Called for a change of the line-up.
    qvn_lineup_event_function on_lineup;
    /// @brief Called for a device added, removed or changed.
    qvn_device_event_function on_device;
    /// @brief Called for a change of the guide.
    qvn_guide_update_event_function on_guide;
    /// @brief Called for a recording lease taken, released or expired.
    qvn_lease_event_function on_lease;
    /// @brief Called for a change of what holds a tuner.
    qvn_tuner_event_function on_tuner;
    /// @brief Called with the count of events lost when the queue of the subscription overflowed; the subscription goes on.
    qvn_lagged_event_function on_lagged;
    /// @brief Called once, last, when the session is destroyed; a slow subscription is not ended by it.
    qvn_ended_event_function on_ended;
} qvn_event_callbacks;

/// @brief Picks components of a service by their kind and, when given, their language and their packet identifier.
typedef struct qvn_component_selector {
    /// @brief The `sizeof` this structure had when the caller compiled.
    uint32_t struct_size;
    /// @brief A `QVN_COMPONENT_*` value.
    uint32_t kind;
    /// @brief Nonzero when `pid` is set; the identifier is then from 0x0010 to 0x1FFE.
    uint32_t has_pid;
    /// @brief The packet identifier.
    uint32_t pid;
    /// @brief The language as three lowercase letters, or null for any; only audio, subtitle and teletext declare one.
    const char* language;
} qvn_component_selector;

/// @brief Holds what a stream is opened with.
/// @details Start from `qvn_open_options_init`, which asks for all components. The selectors are an array whose stride is declared,
/// so that a later version can add fields to a selector: element `i` starts `i * selector_size` bytes after `selectors`.
typedef struct qvn_open_options {
    /// @brief The `sizeof` this structure had when the caller compiled.
    uint32_t struct_size;
    /// @brief The number of selectors, from 0 to 16; zero asks for all components.
    uint32_t selector_count;
    /// @brief The `sizeof` a `qvn_component_selector` had when the caller compiled; at least the first version.
    uint32_t selector_size;
    /// @brief Reserved, zero.
    uint32_t reserved;
    /// @brief The selectors; may be null when `selector_count` is zero. The array is copied before the function returns.
    const qvn_component_selector* selectors;
} qvn_open_options;

/// @brief Holds what the network frontends of a session are made from.
/// @details Start from `qvn_server_options_init`. A null text takes the default of the same option of the C++ interface.
typedef struct qvn_server_options {
    /// @brief The `sizeof` this structure had when the caller compiled.
    uint32_t struct_size;
    /// @brief The identifier HDHomeRun clients keep the device by.
    uint32_t device_id;
    /// @brief The port of the HDHomeRun documents and channels, from 0 to 65535; zero takes a free port.
    uint32_t port;
    /// @brief The port of the native interface, from 0 to 65535; zero takes a free port.
    uint32_t api_port;
    /// @brief Nonzero answers discovery requests on the network, and announces the SAT>IP device when `enable_satip` is set too.
    uint32_t enable_discovery;
    /// @brief Nonzero serves the SAT>IP frontend.
    uint32_t enable_satip;
    /// @brief The RTSP port of the SAT>IP frontend, from 0 to 65535; zero takes a free port.
    uint32_t satip_rtsp_port;
    /// @brief The HTTP port of the description of the SAT>IP device, from 0 to 65535; zero takes a free port.
    uint32_t satip_description_port;
    /// @brief The IPv4 address every frontend listens on; null takes `127.0.0.1`.
    const char* listen;
    /// @brief The secret a request that changes the device carries, of sixteen characters or more; null or empty refuses those requests.
    const char* token;
    /// @brief The name a person reads in the documents of every frontend; null takes `Quven tuner`.
    const char* name;
    /// @brief The IPv4 address discovery answers are received on; null takes `0.0.0.0`.
    const char* discovery_address;
} qvn_server_options;

// A function pointer is eight bytes.
static_assert(sizeof(qvn_log_function) == 8);
// The layout of qvn_options is fixed.
static_assert(sizeof(qvn_options) == 64);
// The layout of qvn_component is fixed.
static_assert(sizeof(qvn_component) == 40);
// The layout of qvn_channel is fixed.
static_assert(sizeof(qvn_channel) == 96);
static_assert(offsetof(qvn_channel, has_logo) == 72 && offsetof(qvn_channel, logo_format) == 76 && offsetof(qvn_channel, logo_size) == 80
    && offsetof(qvn_channel, logo_version) == 88);
// The layout of qvn_scan_status is fixed.
static_assert(sizeof(qvn_scan_status) == 80);
static_assert(offsetof(qvn_scan_status, origin) == 64 && offsetof(qvn_scan_status, reserved) == 68 && offsetof(qvn_scan_status, plan) == 72);
// The layout of qvn_scan_band is fixed.
static_assert(sizeof(qvn_scan_band) == 24);
// The layout of qvn_channel_guide is fixed.
static_assert(sizeof(qvn_channel_guide) == 24);
// The layout of qvn_guide_event is fixed.
static_assert(sizeof(qvn_guide_event) == 80);
static_assert(offsetof(qvn_guide_event, running_status) == 56 && offsetof(qvn_guide_event, reserved) == 60 && offsetof(qvn_guide_event, series_crid) == 64
    && offsetof(qvn_guide_event, episode_crid) == 72);
// The layout of qvn_guide_rating is fixed.
static_assert(sizeof(qvn_guide_rating) == 16);
// The layout of qvn_clock_comparison is fixed.
static_assert(sizeof(qvn_clock_comparison) == 32);
// The layout of qvn_guide_refresh_status is fixed.
static_assert(sizeof(qvn_guide_refresh_status) == 56);
// The layout of qvn_signal_reading is fixed.
static_assert(sizeof(qvn_signal_reading) == 72);
static_assert(offsetof(qvn_signal_reading, probe) == 64 && offsetof(qvn_signal_reading, reserved) == 68);
// The layout of qvn_logo_info is fixed.
static_assert(sizeof(qvn_logo_info) == 40);
// The layout of qvn_plan_info is fixed.
static_assert(sizeof(qvn_plan_info) == 40);
// The layout of qvn_teletext_entry is fixed.
static_assert(sizeof(qvn_teletext_entry) == 16);
// The layout of qvn_teletext_info is fixed.
static_assert(sizeof(qvn_teletext_info) == 32);
// The layout of qvn_teletext_cell is fixed.
static_assert(sizeof(qvn_teletext_cell) == 24);
// The layout of qvn_teletext_event is fixed.
static_assert(sizeof(qvn_teletext_event) == 72);
// The layout of qvn_device is fixed.
static_assert(sizeof(qvn_device) == 48);
// The layout of qvn_tuner is fixed.
static_assert(sizeof(qvn_tuner) == 80);
static_assert(offsetof(qvn_tuner, flagged_packets) == 72);
// The layout of qvn_lease_info is fixed.
static_assert(sizeof(qvn_lease_info) == 24);
// The layout of qvn_health is fixed.
static_assert(sizeof(qvn_health) == 24);
// The layout of qvn_scan_event is fixed.
static_assert(sizeof(qvn_scan_event) == 40);
// The layout of qvn_lineup_event is fixed.
static_assert(sizeof(qvn_lineup_event) == 16);
// The layout of qvn_device_event is fixed.
static_assert(sizeof(qvn_device_event) == 24);
// The layout of qvn_guide_update_event is fixed.
static_assert(sizeof(qvn_guide_update_event) == 24);
// The layout of qvn_lease_event is fixed.
static_assert(sizeof(qvn_lease_event) == 24);
// The layout of qvn_tuner_event is fixed.
static_assert(sizeof(qvn_tuner_event) == 24);
// The layout of qvn_lagged_event is fixed.
static_assert(sizeof(qvn_lagged_event) == 16);
// The layout of qvn_ended_event is fixed.
static_assert(sizeof(qvn_ended_event) == 8);
// The layout of qvn_event_callbacks is fixed.
static_assert(sizeof(qvn_event_callbacks) == 80);
// The layout of qvn_component_selector is fixed.
static_assert(sizeof(qvn_component_selector) == 24);
// The layout of qvn_open_options is fixed.
static_assert(sizeof(qvn_open_options) == 24);
// The layout of qvn_server_options is fixed.
static_assert(sizeof(qvn_server_options) == 64);
/// @brief Gets the version of the library.
/// @return A Semantic Versioning text with static storage.
QVN_API const char* qvn_version(void);

/// @brief Gets the number of the interface the library implements.
/// @details A caller compares the major of the result, `qvn_abi_version() >> 16`, with `QVN_ABI_MAJOR` before it calls anything else.
/// @return The major in the high sixteen bits and the minor in the low ones.
QVN_API uint32_t qvn_abi_version(void);

/// @brief Gets the stable code of a status.
/// @param status A status a function returned.
/// @return A lowercase code in the form `area.name`, the one the HTTP interface writes in its refusals, with static storage;
/// `ok` for success, `argument.invalid`, `boundary.fault` and `memory.exhausted` for the three failures of this boundary,
/// and `error.unknown` for a value this version does not know.
QVN_API const char* qvn_status_code(qvn_status status);

/// @brief Fills an options structure with the defaults.
/// @param options The structure; it is written whole, and `struct_size` is set.
/// @return `QVN_STATUS_OK`, or `QVN_STATUS_INVALID_ARGUMENT` for a null pointer.
[[nodiscard]] QVN_API qvn_status qvn_options_init(qvn_options* options);

/// @brief Makes the catalog of the backends this build holds; it opens no device.
/// @param out Receives the catalog, or null on failure.
/// @return `QVN_STATUS_OK`, `QVN_STATUS_INVALID_ARGUMENT` or `QVN_STATUS_OUT_OF_MEMORY`.
[[nodiscard]] QVN_API qvn_status qvn_catalog_create(qvn_catalog** out);

/// @brief Destroys a catalog; sessions opened from it stay.
/// @param catalog The catalog, or null.
QVN_API void qvn_catalog_destroy(qvn_catalog* catalog);

/// @brief Lists the names of the backends in alphabetical order.
/// @param catalog The catalog.
/// @param out Receives the snapshot, or null on failure.
/// @return `QVN_STATUS_OK` or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_catalog_names(const qvn_catalog* catalog, qvn_strings** out);

/// @brief Tells whether a name is one of the backends.
/// @param catalog The catalog.
/// @param name The name, matched exactly.
/// @param held Receives one when `qvn_options::backend` may be `name`, zero otherwise.
/// @return `QVN_STATUS_OK` or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_catalog_holds(const qvn_catalog* catalog, const char* name, uint32_t* held);

/// @brief Opens a session over the backend the options name.
/// @param catalog The catalog.
/// @param options What the session is made from, started with `qvn_options_init`.
/// @param out Receives the session, or null on failure.
/// @return `QVN_STATUS_OK`, `QVN_STATUS_INVALID_OPTION`, `QVN_STATUS_UNKNOWN_BACKEND`, `QVN_STATUS_BACKEND_UNAVAILABLE`,
/// `QVN_STATUS_UNKNOWN_PLAN`, `QVN_STATUS_INVALID_PLAN_TABLE` or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_catalog_open(const qvn_catalog* catalog, const qvn_options* options, qvn_session** out);

/// @brief Counts the texts of a list.
/// @param strings The snapshot, or null.
/// @return The count; zero for null.
QVN_API uint64_t qvn_strings_count(const qvn_strings* strings);

/// @brief Gets one text of a list.
/// @param strings The snapshot.
/// @param index The position, from zero.
/// @return The text, borrowed from the snapshot, or null for a null snapshot or a position the list does not have.
QVN_API const char* qvn_strings_get(const qvn_strings* strings, uint64_t index);

/// @brief Destroys a list; the texts it gave are no longer valid.
/// @param strings The snapshot, or null.
QVN_API void qvn_strings_destroy(qvn_strings* strings);

/// @brief Gets the bytes of a text.
/// @param text The snapshot, or null.
/// @return The bytes, which end with a zero byte not counted by `qvn_text_size`, borrowed from the snapshot; null for null.
QVN_API const char* qvn_text_data(const qvn_text* text);

/// @brief Gets the length of a text.
/// @param text The snapshot, or null.
/// @return The number of bytes before the zero byte; zero for null.
QVN_API uint64_t qvn_text_size(const qvn_text* text);

/// @brief Destroys a text.
/// @param text The snapshot, or null.
QVN_API void qvn_text_destroy(qvn_text* text);

/// @brief Stops a running scan, ends every stream the session opened and closes the device.
/// @details A stream that is still held then gives `QVN_STREAM_SOURCE_ENDED`; it is destroyed on its own. A subscription then receives
/// `on_ended`. No callback of a subscription may call this function.
/// @param session The session, or null.
QVN_API void qvn_session_destroy(qvn_session* session);

/// @brief Tells how the line-up came to be.
/// @param session The session.
/// @param origin Receives a `QVN_LINEUP_*` value.
/// @return `QVN_STATUS_OK` or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_session_lineup_origin(const qvn_session* session, uint32_t* origin);

/// @brief Lists the channels of the line-up in the order of their numbers.
/// @param session The session.
/// @param out Receives the snapshot, or null on failure.
/// @return `QVN_STATUS_OK` or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_session_channels(const qvn_session* session, qvn_channels** out);

/// @brief Counts the channels of a snapshot.
/// @param channels The snapshot, or null.
/// @return The count; zero for null.
QVN_API uint64_t qvn_channels_count(const qvn_channels* channels);

/// @brief Gets one channel of a snapshot.
/// @param channels The snapshot.
/// @param index The position, from zero.
/// @param out The structure to fill; its `struct_size` is set by the caller.
/// @return `QVN_STATUS_OK`, or `QVN_STATUS_INVALID_ARGUMENT` for a null argument, a position the snapshot does not have or a
/// structure smaller than the first version.
[[nodiscard]] QVN_API qvn_status qvn_channels_get(const qvn_channels* channels, uint64_t index, qvn_channel* out);

/// @brief Gets one component of the service of a channel.
/// @param channels The snapshot.
/// @param channel The position of the channel, from zero.
/// @param component The position of the component, from zero, below `qvn_channel::component_count`.
/// @param out The structure to fill; its `struct_size` is set by the caller.
/// @return `QVN_STATUS_OK` or `QVN_STATUS_INVALID_ARGUMENT`.
[[nodiscard]] QVN_API qvn_status qvn_channels_component(const qvn_channels* channels, uint64_t channel, uint64_t component, qvn_component* out);

/// @brief Destroys a snapshot of channels; the texts it gave are no longer valid.
/// @param channels The snapshot, or null.
QVN_API void qvn_channels_destroy(qvn_channels* channels);

/// @brief Lists the plans a scan may ask, in the order of the plan table.
/// @param session The session.
/// @param out Receives the snapshot, or null on failure.
/// @return `QVN_STATUS_OK` or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_session_plans(const qvn_session* session, qvn_strings** out);

/// @brief Starts a scan that runs on a thread of its own.
/// @param session The session.
/// @param plan The name of the plan to ask, or null for the configured one; the configured plan resumes an interrupted scan.
/// @return `QVN_STATUS_OK`, `QVN_STATUS_SCAN_ALREADY_RUNNING`, `QVN_STATUS_TUNER_BUSY`, `QVN_STATUS_UNKNOWN_PLAN`,
/// `QVN_STATUS_SCAN_GENERATION_EXHAUSTED`, `QVN_STATUS_SCAN_PERSISTENCE_REFUSED`, `QVN_STATUS_SCAN_WORKER_UNAVAILABLE` or a
/// failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_session_start_scan(qvn_session* session, const char* plan);

/// @brief Asks the running scan to stop, without waiting for it; does nothing when no scan can be stopped.
/// @param session The session.
/// @return `QVN_STATUS_OK` or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_session_stop_scan(qvn_session* session);

/// @brief Tells where the scan stands, read at once without waiting for the tuner.
/// @param session The session.
/// @param out Receives the snapshot, or null on failure.
/// @return `QVN_STATUS_OK` or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_session_scan_status(const qvn_session* session, qvn_scan_report** out);

/// @brief Gets the counters of a scan report.
/// @param report The snapshot.
/// @param out The structure to fill; its `struct_size` is set by the caller.
/// @return `QVN_STATUS_OK` or `QVN_STATUS_INVALID_ARGUMENT`.
[[nodiscard]] QVN_API qvn_status qvn_scan_report_status(const qvn_scan_report* report, qvn_scan_status* out);

/// @brief Gets one carrier group of a scan report, in the order they are asked.
/// @param report The snapshot.
/// @param index The position, from zero, below `qvn_scan_status::band_count`.
/// @param out The structure to fill; its `struct_size` is set by the caller.
/// @return `QVN_STATUS_OK` or `QVN_STATUS_INVALID_ARGUMENT`.
[[nodiscard]] QVN_API qvn_status qvn_scan_report_band(const qvn_scan_report* report, uint64_t index, qvn_scan_band* out);

/// @brief Gets one of the first service names a scan read, without repeats, in the order they were read.
/// @param report The snapshot.
/// @param index The position, from zero, below `qvn_scan_status::preview_count`.
/// @return The name, borrowed from the snapshot, or null for a null snapshot or a position it does not have.
QVN_API const char* qvn_scan_report_preview(const qvn_scan_report* report, uint64_t index);

/// @brief Destroys a scan report; the texts it gave are no longer valid.
/// @param report The snapshot, or null.
QVN_API void qvn_scan_report_destroy(qvn_scan_report* report);

/// @brief Opens a channel for one viewer.
/// @param session The session.
/// @param number The number the line-up gives the channel.
/// @param out Receives the stream, or null on failure.
/// @return `QVN_STATUS_OK`, `QVN_STATUS_UNKNOWN_CHANNEL`, `QVN_STATUS_TUNER_BUSY`, `QVN_STATUS_NO_SIGNAL`,
/// `QVN_STATUS_PLP_REQUIRED`, `QVN_STATUS_PLP_UNSUPPORTED`, `QVN_STATUS_CANCELLED`, `QVN_STATUS_TUNER_GONE`,
/// `QVN_STATUS_TUNER_FAILED` or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_session_open_channel(qvn_session* session, uint32_t number, qvn_stream** out);

/// @brief Reads the next bytes of the transport stream of a channel into a buffer of the caller.
/// @details A stream is read from one thread at a time. A read gives a whole number of transport packets whenever the buffer
/// holds that many. The bytes that do not fit stay for the next read.
/// @param stream The stream.
/// @param into Receives the bytes.
/// @param capacity The size of the buffer, at least `QVN_TRANSPORT_PACKET_SIZE`.
/// @param wait_ms The longest wait, in milliseconds.
/// @param written Receives the number of bytes written, which is zero when none came.
/// @param end Receives a `QVN_STREAM_*` value: `QVN_STREAM_OPEN` when the stream may give more, `QVN_STREAM_IDLE` when nothing
/// arrived within the wait, and a final end otherwise.
/// @return `QVN_STATUS_OK`, or `QVN_STATUS_INVALID_ARGUMENT` for a null argument or a buffer that is too small.
[[nodiscard]] QVN_API qvn_status qvn_stream_read(qvn_stream* stream, uint8_t* into, uint64_t capacity, uint32_t wait_ms, uint64_t* written, uint32_t* end);

/// @brief Gives the tuner back and destroys the stream.
/// @param stream The stream, or null.
QVN_API void qvn_stream_destroy(qvn_stream* stream);

/// @brief Writes the guide as an XMLTV document in UTF-8 whose channel identifiers are the numbers of the line-up.
/// @details The `desc` of a programme holds the short and the extended description. A short one repeated at the start of the extended one is written once.
/// @param session The session.
/// @param out Receives the snapshot, or null on failure.
/// @return `QVN_STATUS_OK`, `QVN_STATUS_TUNER_FAILED` when an internal fault stopped the writing, or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_session_guide_xmltv(const qvn_session* session, qvn_text** out);

/// @brief Tells what each channel of the line-up shows now and what follows.
/// @param session The session.
/// @param out Receives the snapshot, or null on failure.
/// @return `QVN_STATUS_OK`, `QVN_STATUS_TUNER_FAILED` when an internal fault stopped the reading, or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_session_guide_now(const qvn_session* session, qvn_guide** out);

/// @brief Counts the entries of a guide snapshot, one for each channel of the line-up.
/// @param guide The snapshot, or null.
/// @return The count; zero for null.
QVN_API uint64_t qvn_guide_count(const qvn_guide* guide);

/// @brief Gets the channel of one entry of a guide snapshot.
/// @param guide The snapshot.
/// @param index The position, from zero.
/// @param out The structure to fill; its `struct_size` is set by the caller.
/// @return `QVN_STATUS_OK` or `QVN_STATUS_INVALID_ARGUMENT`.
[[nodiscard]] QVN_API qvn_status qvn_guide_get(const qvn_guide* guide, uint64_t index, qvn_channel_guide* out);

/// @brief Gets the event on the air now or the one that follows, for one entry.
/// @param guide The snapshot.
/// @param index The position of the entry, from zero.
/// @param slot Zero for the event on the air, one for the one that follows.
/// @param out The structure to fill; its `struct_size` is set by the caller.
/// @return `QVN_STATUS_OK`, or `QVN_STATUS_INVALID_ARGUMENT` for a null argument, a position or slot the snapshot does not have,
/// or an event the entry does not hold.
[[nodiscard]] QVN_API qvn_status qvn_guide_get_event(const qvn_guide* guide, uint64_t index, uint32_t slot, qvn_guide_event* out);

/// @brief Gets one genre of an event.
/// @param guide The snapshot.
/// @param index The position of the entry, from zero.
/// @param slot Zero for the event on the air, one for the one that follows.
/// @param genre The position of the genre, from zero, below `qvn_guide_event::genre_count`.
/// @return The genre as the XMLTV guide writes it, borrowed from the snapshot, or null for a position the snapshot does not have.
QVN_API const char* qvn_guide_get_genre(const qvn_guide* guide, uint64_t index, uint32_t slot, uint32_t genre);

/// @brief Gets one rating of an event.
/// @param guide The snapshot.
/// @param index The position of the entry, from zero.
/// @param slot Zero for the event on the air, one for the one that follows.
/// @param rating The position of the rating, from zero, below `qvn_guide_event::rating_count`.
/// @param out The structure to fill; its `struct_size` is set by the caller.
/// @return `QVN_STATUS_OK` or `QVN_STATUS_INVALID_ARGUMENT`.
[[nodiscard]] QVN_API qvn_status qvn_guide_get_rating(const qvn_guide* guide, uint64_t index, uint32_t slot, uint32_t rating, qvn_guide_rating* out);

/// @brief Destroys a guide snapshot; the texts it gave are no longer valid.
/// @param guide The snapshot, or null.
QVN_API void qvn_guide_destroy(qvn_guide* guide);

/// @brief Tells how the clock of the machine stood against the time the multiplexes broadcast when they were last compared.
/// @param session The session.
/// @param out The structure to fill; its `struct_size` is set by the caller.
/// @return `QVN_STATUS_OK` also while no time table has been read, which `available` says, or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_session_clock_check(const qvn_session* session, qvn_clock_comparison* out);

/// @brief Starts a refresh of the guide that runs on a thread of its own.
/// @param session The session.
/// @return `QVN_STATUS_OK`, `QVN_STATUS_GUIDE_REFRESH_RUNNING`, `QVN_STATUS_GUIDE_REFRESH_EMPTY_LINEUP`,
/// `QVN_STATUS_GUIDE_REFRESH_WORKER_UNAVAILABLE` or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_session_start_guide_refresh(qvn_session* session);

/// @brief Asks the running refresh of the guide to stop, without waiting for it; does nothing when none runs.
/// @param session The session.
/// @return `QVN_STATUS_OK` or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_session_stop_guide_refresh(qvn_session* session);

/// @brief Tells where the refresh of the guide stands, read at once without waiting for the tuner.
/// @param session The session.
/// @param out The structure to fill; its `struct_size` is set by the caller.
/// @return `QVN_STATUS_OK` or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_session_guide_refresh_status(const qvn_session* session, qvn_guide_refresh_status* out);

/// @brief Reads what each tuner measures now.
/// @param session The session.
/// @param out Receives the snapshot, or null on failure.
/// @return `QVN_STATUS_OK` or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_session_signal(const qvn_session* session, qvn_signal** out);

/// @brief Counts the tuners of a signal snapshot, in index order.
/// @param signal The snapshot, or null.
/// @return The count; zero for null.
QVN_API uint64_t qvn_signal_count(const qvn_signal* signal);

/// @brief Gets the reading of one tuner.
/// @param signal The snapshot.
/// @param index The position, which is the index of the tuner.
/// @param out The structure to fill; its `struct_size` is set by the caller.
/// @return `QVN_STATUS_OK` also for a tuner that is not open, which `available` says, or `QVN_STATUS_INVALID_ARGUMENT`.
[[nodiscard]] QVN_API qvn_status qvn_signal_get(const qvn_signal* signal, uint64_t index, qvn_signal_reading* out);

/// @brief Destroys a signal snapshot.
/// @param signal The snapshot, or null.
QVN_API void qvn_signal_destroy(qvn_signal* signal);

/// @brief Lists the plans a scan may ask, with what is known of each, in the order of the plan table.
/// @param session The session.
/// @param out Receives the snapshot, or null on failure.
/// @return `QVN_STATUS_OK` or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_session_plans_info(const qvn_session* session, qvn_plans** out);

/// @brief Counts the plans of a snapshot.
/// @param plans The snapshot, or null.
/// @return The count; zero for null.
QVN_API uint64_t qvn_plans_count(const qvn_plans* plans);

/// @brief Gets one plan of a snapshot.
/// @param plans The snapshot.
/// @param index The position, from zero.
/// @param out The structure to fill; its `struct_size` is set by the caller.
/// @return `QVN_STATUS_OK`, or `QVN_STATUS_INVALID_ARGUMENT` for a null argument, a position the snapshot does not have or a structure
/// smaller than the first version.
[[nodiscard]] QVN_API qvn_status qvn_plans_get(const qvn_plans* plans, uint64_t index, qvn_plan_info* out);

/// @brief Gets one country a plan covers.
/// @param plans The snapshot.
/// @param index The position of the plan, from zero.
/// @param country The position of the country, from zero, below `qvn_plan_info::country_count`.
/// @return The ISO 3166-1 alpha-2 code in capitals, borrowed from the snapshot, or null for a position the snapshot does not have.
QVN_API const char* qvn_plans_country(const qvn_plans* plans, uint64_t index, uint32_t country);

/// @brief Gets one reception system a plan tries.
/// @param plans The snapshot.
/// @param index The position of the plan, from zero.
/// @param system The position of the system, from zero, below `qvn_plan_info::system_count`.
/// @return The name, such as `DVB-T`, borrowed from the snapshot, or null for a position the snapshot does not have.
QVN_API const char* qvn_plans_system(const qvn_plans* plans, uint64_t index, uint32_t system);

/// @brief Destroys a snapshot of plans; the texts it gave are no longer valid.
/// @param plans The snapshot, or null.
QVN_API void qvn_plans_destroy(qvn_plans* plans);

/// @brief Checks a carrier in the grammar of `--carrier` and gives it in its full spelling.
/// @param text The carrier, such as `546000000` or `t2:546000000:8000000:1`.
/// @param canonical Receives the full spelling, or null when the caller wants none, or null on failure.
/// @param frequency_hz Receives the frequency in hertz, or null when the caller wants none.
/// @return `QVN_STATUS_OK`, `QVN_STATUS_INVALID_CARRIER` for a text outside the grammar, or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_carrier_parse(const char* text, qvn_text** canonical, uint64_t* frequency_hz);

/// @brief Starts a scan of carriers the caller chose, each as its own group in the order given; it runs on a thread of its own.
/// @param session The session.
/// @param carriers `count` texts in the grammar of `qvn_carrier_parse`.
/// @param count The number of carriers, from one to `QVN_SCAN_MOST_CARRIERS`.
/// @return `QVN_STATUS_OK`, `QVN_STATUS_INVALID_CARRIER` for a text outside the grammar, a repeated tuning, no carrier or more than the limit,
/// or the refusals of `qvn_session_start_scan` other than `QVN_STATUS_UNKNOWN_PLAN`.
[[nodiscard]] QVN_API qvn_status qvn_session_start_scan_carriers(qvn_session* session, const char* const* carriers, uint64_t count);

/// @brief Lists the events the guide holds for one channel in a window of time.
/// @param session The session.
/// @param channel The number the line-up gives the channel.
/// @param from The start of the window, in seconds since 1970-01-01 00:00:00 UTC.
/// @param to The end of the window, later than `from` by at most fourteen days.
/// @param out Receives the snapshot, or null on failure.
/// @return `QVN_STATUS_OK` also for a channel the guide holds nothing for, `QVN_STATUS_UNKNOWN_CHANNEL`, `QVN_STATUS_INVALID_GUIDE_WINDOW`,
/// `QVN_STATUS_TUNER_FAILED` when an internal fault stopped the reading, or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_session_guide_window(const qvn_session* session, uint32_t channel, int64_t from, int64_t to, qvn_guide_events** out);

/// @brief Counts the events of a snapshot, ordered by start time.
/// @param events The snapshot, or null.
/// @return The count; zero for null.
QVN_API uint64_t qvn_guide_events_count(const qvn_guide_events* events);

/// @brief Gets one event of a snapshot.
/// @param events The snapshot.
/// @param index The position, from zero.
/// @param out The structure to fill; its `struct_size` is set by the caller.
/// @return `QVN_STATUS_OK`, or `QVN_STATUS_INVALID_ARGUMENT` for a null argument, a position the snapshot does not have or a structure
/// smaller than the first version.
[[nodiscard]] QVN_API qvn_status qvn_guide_events_get(const qvn_guide_events* events, uint64_t index, qvn_guide_event* out);

/// @brief Gets one genre of an event of a snapshot.
/// @param events The snapshot.
/// @param index The position of the event, from zero.
/// @param genre The position of the genre, from zero, below `qvn_guide_event::genre_count`.
/// @return The genre as the XMLTV guide writes it, borrowed from the snapshot, or null for a position the snapshot does not have.
QVN_API const char* qvn_guide_events_genre(const qvn_guide_events* events, uint64_t index, uint32_t genre);

/// @brief Gets one rating of an event of a snapshot.
/// @param events The snapshot.
/// @param index The position of the event, from zero.
/// @param rating The position of the rating, from zero, below `qvn_guide_event::rating_count`.
/// @param out The structure to fill; its `struct_size` is set by the caller.
/// @return `QVN_STATUS_OK` or `QVN_STATUS_INVALID_ARGUMENT`.
[[nodiscard]] QVN_API qvn_status qvn_guide_events_rating(const qvn_guide_events* events, uint64_t index, uint32_t rating, qvn_guide_rating* out);

/// @brief Destroys a snapshot of events; the texts it gave are no longer valid.
/// @param events The snapshot, or null.
QVN_API void qvn_guide_events_destroy(qvn_guide_events* events);

/// @brief Reads the identity of a service from its text, `<onid>.<tsid>.<sid>`, each number in decimal from 0 to 65535.
/// @param text The text.
/// @param original_network Receives the identifier of the original network.
/// @param transport_stream Receives the identifier of the transport stream.
/// @param service Receives the identifier of the service.
/// @return `QVN_STATUS_OK`, `QVN_STATUS_INVALID_CHANNEL_IDENTITY` for any other text, or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_channel_identity_parse(const char* text, uint32_t* original_network, uint32_t* transport_stream, uint32_t* service);

/// @brief Finds the channel of a service by its identity, which a scan does not change.
/// @param session The session.
/// @param original_network The identifier of the original network, from 0 to 65535.
/// @param transport_stream The identifier of the transport stream, from 0 to 65535.
/// @param service The identifier of the service, from 0 to 65535.
/// @param out Receives a snapshot of exactly one channel, the one with the lowest number if the line-up holds several of that identity, or null on failure.
/// @return `QVN_STATUS_OK`, `QVN_STATUS_UNKNOWN_CHANNEL`, `QVN_STATUS_INVALID_ARGUMENT` for an identifier above 65535, or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_session_find_channel(const qvn_session* session, uint32_t original_network, uint32_t transport_stream, uint32_t service, qvn_channels** out);

/// @brief Opens the channel of a service for one viewer.
/// @param session The session.
/// @param original_network The identifier of the original network, from 0 to 65535.
/// @param transport_stream The identifier of the transport stream, from 0 to 65535.
/// @param service The identifier of the service, from 0 to 65535.
/// @param options What the stream is opened with, started with `qvn_open_options_init`, or null for all components.
/// @param out Receives the stream, or null on failure.
/// @return The statuses of `qvn_session_open_channel_ex`, and `QVN_STATUS_INVALID_ARGUMENT` for an identifier above 65535.
[[nodiscard]] QVN_API qvn_status qvn_session_open_channel_by_identity(qvn_session* session, uint32_t original_network, uint32_t transport_stream, uint32_t service, const qvn_open_options* options, qvn_stream** out);

/// @brief Lists the teletext pages a channel has sent.
/// @details The first request for a channel opens its teletext, which tunes a tuner when none is on its multiplex.
/// @param session The session.
/// @param channel The number the line-up gives the channel.
/// @param wait_ms How long to hold an empty answer until a page arrives; more than `QVN_TELETEXT_LONGEST_WAIT_MS` is cut to it.
/// @param out Receives the snapshot, or null on failure.
/// @return `QVN_STATUS_OK` also for no page, `QVN_STATUS_UNKNOWN_CHANNEL`, `QVN_STATUS_TELETEXT_ABSENT`, `QVN_STATUS_TELETEXT_SESSION_LIMIT`,
/// `QVN_STATUS_TELETEXT_OPENING`, the tuner statuses of `qvn_session_open_channel`, or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_session_teletext_index(qvn_session* session, uint32_t channel, uint32_t wait_ms, qvn_teletext_index** out);

/// @brief Gets the number of changes the channel had stored when the snapshot was made.
/// @param index The snapshot, or null.
/// @return The sequence; zero for null.
QVN_API uint64_t qvn_teletext_index_sequence(const qvn_teletext_index* index);

/// @brief Counts the pages of a snapshot, in the order the channel first sent them.
/// @param index The snapshot, or null.
/// @return The count; zero for null.
QVN_API uint64_t qvn_teletext_index_count(const qvn_teletext_index* index);

/// @brief Gets one page of a snapshot.
/// @param index The snapshot.
/// @param page The position, from zero.
/// @param out The structure to fill; its `struct_size` is set by the caller.
/// @return `QVN_STATUS_OK`, or `QVN_STATUS_INVALID_ARGUMENT` for a null argument, a position the snapshot does not have or a structure
/// smaller than the first version.
[[nodiscard]] QVN_API qvn_status qvn_teletext_index_get(const qvn_teletext_index* index, uint64_t page, qvn_teletext_entry* out);

/// @brief Gets one sub-code of a page of a snapshot.
/// @param index The snapshot.
/// @param page The position of the page, from zero.
/// @param position The position of the sub-code, from zero, below `qvn_teletext_entry::subcode_count`.
/// @param subcode Receives the sub-code, from 0x0000 to 0x3F7F, or zero when the call is refused.
/// @return `QVN_STATUS_OK` or `QVN_STATUS_INVALID_ARGUMENT`.
[[nodiscard]] QVN_API qvn_status qvn_teletext_index_subcode(const qvn_teletext_index* index, uint64_t page, uint64_t position, uint32_t* subcode);

/// @brief Destroys a snapshot of the index.
/// @param index The snapshot, or null.
QVN_API void qvn_teletext_index_destroy(qvn_teletext_index* index);

/// @brief Gets the latest transmission of a teletext page of a channel.
/// @param session The session.
/// @param channel The number the line-up gives the channel.
/// @param address The address of the page, as `qvn_teletext_entry::address` gives it, from 0x100 to 0x8FF.
/// @param has_subcode Nonzero when `subcode` names the sub-code to get; zero for the latest transmission of any sub-code.
/// @param subcode The sub-code, from 0x0000 to 0x3F7F, read only when `has_subcode` is nonzero; a larger value names no page.
/// @param wait_ms How long to wait for the page when the channel has not sent it; more than `QVN_TELETEXT_LONGEST_WAIT_MS` is cut to it.
/// @param out Receives the snapshot, or null on failure.
/// @return `QVN_STATUS_OK`, `QVN_STATUS_TELETEXT_PAGE_UNKNOWN` when none arrived within the wait or the sub-code is past 0x3F7F,
/// `QVN_STATUS_INVALID_ARGUMENT` for an address out of range, or the statuses of `qvn_session_teletext_index`.
[[nodiscard]] QVN_API qvn_status qvn_session_teletext_page(qvn_session* session, uint32_t channel, uint32_t address, uint32_t has_subcode, uint32_t subcode, uint32_t wait_ms, qvn_teletext_page** out);

/// @brief Gets the header of a page.
/// @param page The snapshot.
/// @param out The structure to fill; its `struct_size` is set by the caller.
/// @return `QVN_STATUS_OK` or `QVN_STATUS_INVALID_ARGUMENT`.
[[nodiscard]] QVN_API qvn_status qvn_teletext_page_info(const qvn_teletext_page* page, qvn_teletext_info* out);

/// @brief Gets one cell of a page.
/// @param page The snapshot.
/// @param row The row, from 0 to `QVN_TELETEXT_ROWS` less one.
/// @param column The column, from 0 to `QVN_TELETEXT_COLUMNS` less one.
/// @param out The structure to fill; its `struct_size` is set by the caller.
/// @return `QVN_STATUS_OK`, or `QVN_STATUS_INVALID_ARGUMENT` for a null argument, a cell the page does not have or a structure smaller
/// than the first version.
[[nodiscard]] QVN_API qvn_status qvn_teletext_page_cell(const qvn_teletext_page* page, uint32_t row, uint32_t column, qvn_teletext_cell* out);

/// @brief Gets every cell of a page in one call, row by row.
/// @details The cells are `QVN_TELETEXT_CELLS`, `QVN_TELETEXT_COLUMNS` to a row. The elements of the array are `out[0].struct_size` bytes apart,
/// a size the caller sets, as for any structure; the library fills no more of an element than that size holds.
/// @param page The snapshot.
/// @param out The array to fill.
/// @param capacity The number of elements `out` holds, at least `QVN_TELETEXT_CELLS`.
/// @return `QVN_STATUS_OK`, or `QVN_STATUS_INVALID_ARGUMENT` for a null argument, a capacity below `QVN_TELETEXT_CELLS` or a `struct_size` smaller than the first version.
[[nodiscard]] QVN_API qvn_status qvn_teletext_page_cells(const qvn_teletext_page* page, qvn_teletext_cell* out, uint64_t capacity);

/// @brief Destroys a snapshot of a page.
/// @param page The snapshot, or null.
QVN_API void qvn_teletext_page_destroy(qvn_teletext_page* page);

/// @brief Follows the teletext of a channel: the pages it stores, or the subtitles of one page.
/// @param session The session.
/// @param channel The number the line-up gives the channel.
/// @param feed A `QVN_TELETEXT_FEED_*` value.
/// @param cue_address The address of the page that carries the subtitles, read only when `feed` is `QVN_TELETEXT_FEED_CUES`.
/// @param callback Receives the events; it and `user` must stay valid until the subscription is destroyed.
/// @param user The pointer handed to `callback`.
/// @param out Receives the subscription, or null on failure.
/// @return `QVN_STATUS_OK`, `QVN_STATUS_INVALID_ARGUMENT` for a null callback, a feed this version does not name or an address out of range,
/// or the statuses of `qvn_session_teletext_index`.
[[nodiscard]] QVN_API qvn_status qvn_session_teletext_subscribe(qvn_session* session, uint32_t channel, uint32_t feed, uint32_t cue_address, qvn_teletext_function callback, void* user, qvn_teletext_subscription** out);

/// @brief Gets the logo the archive holds for a service.
/// @param session The session.
/// @param original_network The identifier of the original network, from 0 to 65535.
/// @param transport_stream The identifier of the transport stream, from 0 to 65535.
/// @param service The identifier of the service, from 0 to 65535.
/// @param out Receives the snapshot, or null on failure.
/// @return `QVN_STATUS_OK`, `QVN_STATUS_LOGO_ABSENT`, `QVN_STATUS_INVALID_ARGUMENT` for an identifier above 65535, `QVN_STATUS_TUNER_FAILED` when the storage failed, or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_session_logo_get(const qvn_session* session, uint32_t original_network, uint32_t transport_stream, uint32_t service, qvn_logo** out);

/// @brief Describes a logo snapshot.
/// @param logo The snapshot.
/// @param out The structure to fill; its `struct_size` is set by the caller.
/// @return `QVN_STATUS_OK` or `QVN_STATUS_INVALID_ARGUMENT`.
[[nodiscard]] QVN_API qvn_status qvn_logo_get_info(const qvn_logo* logo, qvn_logo_info* out);

/// @brief Destroys a logo snapshot; the image and the texts it gave are no longer valid.
/// @param logo The snapshot, or null.
QVN_API void qvn_logo_destroy(qvn_logo* logo);

/// @brief Sets the logo of a service, replacing the one the archive holds.
/// @details The format is read from the first bytes of the image. A session without a data folder keeps its logos in memory until it closes.
/// @param session The session.
/// @param original_network The identifier of the original network, from 0 to 65535.
/// @param transport_stream The identifier of the transport stream, from 0 to 65535.
/// @param service The identifier of the service, from 0 to 65535.
/// @param image The image, `size` bytes.
/// @param size The size of the image, from 1 to `QVN_LOGO_MAX_BYTES`.
/// @param format Receives a `QVN_LOGO_*` value, or null when the caller wants none.
/// @return `QVN_STATUS_OK`, `QVN_STATUS_LOGO_TOO_LARGE` for an empty image or one over the limit, `QVN_STATUS_LOGO_UNSUPPORTED` for any other format,
/// `QVN_STATUS_LOGO_STORE_FULL` for an archive that holds `QVN_LOGO_MOST` logos for other services, `QVN_STATUS_TUNER_FAILED` when the storage failed, or `QVN_STATUS_INVALID_ARGUMENT`.
[[nodiscard]] QVN_API qvn_status qvn_session_logo_set(qvn_session* session, uint32_t original_network, uint32_t transport_stream, uint32_t service, const uint8_t* image, uint64_t size, uint32_t* format);

/// @brief Removes the logo of a service.
/// @param session The session.
/// @param original_network The identifier of the original network, from 0 to 65535.
/// @param transport_stream The identifier of the transport stream, from 0 to 65535.
/// @param service The identifier of the service, from 0 to 65535.
/// @return `QVN_STATUS_OK`, `QVN_STATUS_LOGO_ABSENT`, `QVN_STATUS_TUNER_FAILED` when the storage failed, or `QVN_STATUS_INVALID_ARGUMENT`.
[[nodiscard]] QVN_API qvn_status qvn_session_logo_remove(qvn_session* session, uint32_t original_network, uint32_t transport_stream, uint32_t service);

/// @brief Ends the delivery of a subscription and gives the channel up once nobody else uses it.
/// @details Called from the callback of the subscription, it takes effect when the callback returns; from another thread it waits for the
/// delivery in progress. After it returns the callback is not called again.
/// @param subscription The subscription, or null.
QVN_API void qvn_teletext_subscription_destroy(qvn_teletext_subscription* subscription);

/// @brief Lists the tuners of the machine as the system has them now, and the ones it had and has lost.
/// @details The order is stable for the life of the session: a device the system stops listing keeps its position with
/// `QVN_DEVICE_REMOVED` and takes it again when it is connected again.
/// @param session The session.
/// @param out Receives the snapshot, or null on failure.
/// @return `QVN_STATUS_OK`, the tuner error that stopped the enumeration, or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_session_devices(const qvn_session* session, qvn_devices** out);

/// @brief Counts the devices of a snapshot.
/// @param devices The snapshot, or null.
/// @return The count; zero for null.
QVN_API uint64_t qvn_devices_count(const qvn_devices* devices);

/// @brief Gets one device of a snapshot.
/// @param devices The snapshot.
/// @param index The position, from zero.
/// @param out The structure to fill; its `struct_size` is set by the caller.
/// @return `QVN_STATUS_OK`, or `QVN_STATUS_INVALID_ARGUMENT` for a null argument, a position the snapshot does not have or a
/// structure smaller than the first version.
[[nodiscard]] QVN_API qvn_status qvn_devices_get(const qvn_devices* devices, uint64_t index, qvn_device* out);

/// @brief Gets one reception system of a device, such as `DVB-T` or `DVB-T2`.
/// @param devices The snapshot.
/// @param device The position of the device, from zero.
/// @param system The position of the system, from zero, below `qvn_device::system_count`.
/// @return The name, borrowed from the snapshot, or null for a null snapshot or a position it does not have.
QVN_API const char* qvn_devices_system(const qvn_devices* devices, uint64_t device, uint64_t system);

/// @brief Destroys a snapshot of devices; the texts it gave are no longer valid.
/// @param devices The snapshot, or null.
QVN_API void qvn_devices_destroy(qvn_devices* devices);

/// @brief Reads what a tuner can do, without tuning it or writing one of its properties.
/// @param session The session.
/// @param ordinal The position of the device in the list `qvn_session_devices` gives.
/// @param out Receives the passport as the JSON document of version 1 that `GET /api/v1/devices/<n>/capabilities` serves, or null on failure.
/// @return `QVN_STATUS_OK`, `QVN_STATUS_UNKNOWN_DEVICE` for a position the list does not have, `QVN_STATUS_TUNER_GONE` for a device
/// that is removed, `QVN_STATUS_PASSPORT_UNAVAILABLE` where the platform has no probe, the tuner error that stopped the read, or a
/// failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_session_passport(const qvn_session* session, uint64_t ordinal, qvn_text** out);

/// @brief Tells what holds each tuner and what has passed through it.
/// @param session The session.
/// @param out Receives the snapshot, or null on failure.
/// @return `QVN_STATUS_OK` or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_session_tuners(const qvn_session* session, qvn_tuners** out);

/// @brief Counts the tuners of a snapshot, in index order.
/// @param tuners The snapshot, or null.
/// @return The count; zero for null.
QVN_API uint64_t qvn_tuners_count(const qvn_tuners* tuners);

/// @brief Gets one tuner of a snapshot.
/// @param tuners The snapshot.
/// @param index The position, which is the index of the tuner.
/// @param out The structure to fill; its `struct_size` is set by the caller.
/// @return `QVN_STATUS_OK`, or `QVN_STATUS_INVALID_ARGUMENT` for a null argument, a position the snapshot does not have or a
/// structure smaller than the first version.
[[nodiscard]] QVN_API qvn_status qvn_tuners_get(const qvn_tuners* tuners, uint64_t index, qvn_tuner* out);

/// @brief Destroys a snapshot of tuners.
/// @param tuners The snapshot, or null.
QVN_API void qvn_tuners_destroy(qvn_tuners* tuners);

/// @brief Tunes a free tuner to a carrier so that its signal can be read while an antenna is pointed.
/// @details The probe holds a whole tuner and gives it up at once when a viewer, a recording lease, a scan or a refresh of the
/// guide asks for it, and by itself five minutes after the last read of the signal. `qvn_signal_reading::probe` is set for it.
/// @param session The session.
/// @param carrier The carrier, in the form the option `--carrier` of the host takes.
/// @param tuner Receives the zero-based index of the tuner the probe holds; may be null.
/// @return `QVN_STATUS_OK`, `QVN_STATUS_INVALID_CARRIER` for a text `qvn_carrier_parse` refuses, `QVN_STATUS_TUNER_BUSY`, the tuner
/// error that stopped the tuning, or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_session_start_probe(qvn_session* session, const char* carrier, uint64_t* tuner);

/// @brief Gives up the probe, without waiting for the tuner; does nothing when none is running.
/// @param session The session.
/// @return `QVN_STATUS_OK` or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_session_stop_probe(qvn_session* session);

/// @brief Holds the tuner of a channel for a recording; a recording takes a tuner from a scan or a viewer.
/// @param session The session.
/// @param channel The number the line-up gives the channel.
/// @param out Receives the lease, or null on failure. A lease that nothing opens expires after sixty seconds.
/// @return `QVN_STATUS_OK`, `QVN_STATUS_RECORDING_DISABLED`, `QVN_STATUS_UNKNOWN_CHANNEL`, `QVN_STATUS_TUNER_BUSY`, a tuner error, or
/// a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_session_take_recording(qvn_session* session, uint32_t channel, qvn_lease** out);

/// @brief Opens the stream of a recording that is held.
/// @param session The session the lease was taken from.
/// @param lease The lease.
/// @param options What the stream is opened with, or null for all components.
/// @param out Receives the stream, or null on failure.
/// @return `QVN_STATUS_OK`, `QVN_STATUS_LEASE_UNKNOWN` when the lease expired, was released or belongs to another session,
/// `QVN_STATUS_INVALID_COMPONENT_SELECTION`, a tuner error, or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_session_open_recording(qvn_session* session, const qvn_lease* lease, const qvn_open_options* options, qvn_stream** out);

/// @brief Fills an options structure with the defaults: all components.
/// @param options The structure; it is written whole, and `struct_size` and `selector_size` are set.
/// @return `QVN_STATUS_OK`, or `QVN_STATUS_INVALID_ARGUMENT` for a null pointer.
[[nodiscard]] QVN_API qvn_status qvn_open_options_init(qvn_open_options* options);

/// @brief Opens a channel for one viewer with the components the options pick; viewers of one multiplex with different selections share one tuner.
/// @param session The session.
/// @param number The number the line-up gives the channel.
/// @param options What the stream is opened with, or null for all components.
/// @param out Receives the stream, or null on failure.
/// @return What `qvn_session_open_channel` returns, and `QVN_STATUS_INVALID_COMPONENT_SELECTION`, or `QVN_STATUS_INVALID_ARGUMENT` for a
/// structure smaller than the first version or a selector size smaller than the first version.
[[nodiscard]] QVN_API qvn_status qvn_session_open_channel_ex(qvn_session* session, uint32_t number, const qvn_open_options* options, qvn_stream** out);

/// @brief Lists the components a stream delivers now: those of the programme map of the service that the selection keeps.
/// @details The packet identifier of the programme clock is always delivered; when its component is not kept it is not listed.
/// The list is empty until the tables of the multiplex have named the service, and changes when the programme map changes.
/// @param stream The stream.
/// @param out Receives the snapshot, or null on failure.
/// @return `QVN_STATUS_OK` or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_stream_components(const qvn_stream* stream, qvn_components** out);

/// @brief Counts the components of a snapshot.
/// @param components The snapshot, or null.
/// @return The count; zero for null.
QVN_API uint64_t qvn_components_count(const qvn_components* components);

/// @brief Gets one component of a snapshot.
/// @param components The snapshot.
/// @param index The position, from zero.
/// @param out The structure to fill; its `struct_size` is set by the caller. `language` is borrowed from the snapshot.
/// @return `QVN_STATUS_OK`, or `QVN_STATUS_INVALID_ARGUMENT` for a null argument, a position the snapshot does not have or a
/// structure smaller than the first version.
[[nodiscard]] QVN_API qvn_status qvn_components_get(const qvn_components* components, uint64_t index, qvn_component* out);

/// @brief Destroys a snapshot of components; the texts it gave are no longer valid.
/// @param components The snapshot, or null.
QVN_API void qvn_components_destroy(qvn_components* components);

/// @brief Gets the channel, the tuner and the identifier of a lease.
/// @param lease The lease.
/// @param out The structure to fill; its `struct_size` is set by the caller. `id` is borrowed from the lease.
/// @return `QVN_STATUS_OK`, or `QVN_STATUS_INVALID_ARGUMENT` for a null argument or a structure smaller than the first version.
[[nodiscard]] QVN_API qvn_status qvn_lease_get(const qvn_lease* lease, qvn_lease_info* out);

/// @brief Gives the tuner back now.
/// @param lease The lease.
/// @return `QVN_STATUS_OK`, also when the lease was already released, expired or void, the tuner error that stopped the release, or
/// a failure of this boundary. After it the lease holds nothing and is still destroyed.
[[nodiscard]] QVN_API qvn_status qvn_lease_release(qvn_lease* lease);

/// @brief Gives the tuner back if the lease still holds it, and destroys the lease. A lease outlives its session, void.
/// @param lease The lease, or null.
QVN_API void qvn_lease_destroy(qvn_lease* lease);

/// @brief Lists the recording leases that are held, in the order they were taken.
/// @param session The session.
/// @param out Receives the snapshot, or null on failure.
/// @return `QVN_STATUS_OK`, `QVN_STATUS_RECORDING_DISABLED` or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_session_recording_leases(const qvn_session* session, qvn_leases** out);

/// @brief Counts the leases of a snapshot.
/// @param leases The snapshot, or null.
/// @return The count; zero for null.
QVN_API uint64_t qvn_leases_count(const qvn_leases* leases);

/// @brief Gets one lease of a snapshot.
/// @param leases The snapshot.
/// @param index The position, from zero.
/// @param out The structure to fill; its `struct_size` is set by the caller. `id` is borrowed from the snapshot.
/// @return `QVN_STATUS_OK`, or `QVN_STATUS_INVALID_ARGUMENT` for a null argument, a position the snapshot does not have or a
/// structure smaller than the first version.
[[nodiscard]] QVN_API qvn_status qvn_leases_get(const qvn_leases* leases, uint64_t index, qvn_lease_info* out);

/// @brief Destroys a snapshot of leases; the identifiers it gave are no longer valid. The leases themselves are untouched.
/// @param leases The snapshot, or null.
QVN_API void qvn_leases_destroy(qvn_leases* leases);

/// @brief Tells how a session stands, without asking a tuner.
/// @param session The session.
/// @param out The structure to fill; its `struct_size` is set by the caller.
/// @return `QVN_STATUS_OK`, or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_session_health(const qvn_session* session, qvn_health* out);

/// @brief Connects callbacks to the events of a session.
/// @details A session serves at most 64 subscriptions at once, those of the C++ and HTTP interfaces included.
/// @param session The session.
/// @param callbacks The functions to call; a null function asks for none of its kind, and at least one of the six functions of a kind must
/// be set, since `on_lagged` and `on_ended` alone ask for no event. The structure is copied before the function returns.
/// @param out Receives the subscription, or null on failure.
/// @return `QVN_STATUS_OK`; `QVN_STATUS_INVALID_ARGUMENT` for a null pointer or a structure smaller than the first version, which names no
/// subscription at all; `QVN_STATUS_INVALID_OPTION` when no function of a kind is set, which is a value of the structure out of range;
/// `QVN_STATUS_EVENTS_BUSY`; or a failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_session_subscribe(qvn_session* session, const qvn_event_callbacks* callbacks, qvn_subscription** out);

/// @brief Disconnects the callbacks and destroys the subscription.
/// @details Called from another thread than the delivery thread it returns after the call under way has returned; called from a
/// callback it returns at once and no call follows the one under way.
/// @param subscription The subscription, or null.
QVN_API void qvn_subscription_destroy(qvn_subscription* subscription);

/// @brief Fills a server options structure with the defaults.
/// @param options The structure; it is written whole, and `struct_size` is set.
/// @return `QVN_STATUS_OK`, or `QVN_STATUS_INVALID_ARGUMENT` for a null pointer.
[[nodiscard]] QVN_API qvn_status qvn_server_options_init(qvn_server_options* options);

/// @brief Starts the HDHomeRun, native HTTP and SAT>IP frontends of a session.
/// @details The server holds the state of the session, so the session may be destroyed before it and the frontends keep answering.
/// @param session The session the frontends serve.
/// @param options What the frontends are made from, started with `qvn_server_options_init`.
/// @param out Receives the server, or null on failure.
/// @return `QVN_STATUS_OK`, `QVN_STATUS_INVALID_OPTION` for an option out of range or repeated, `QVN_STATUS_LISTEN_FAILED`, or a
/// failure of this boundary.
[[nodiscard]] QVN_API qvn_status qvn_server_start(qvn_session* session, const qvn_server_options* options, qvn_server** out);

/// @brief Gets the ports the frontends listen on, which are the ones found when the options asked for zero.
/// @param server The server.
/// @param port Receives the port of the HDHomeRun frontend; may be null.
/// @param api_port Receives the port of the native interface; may be null.
/// @return `QVN_STATUS_OK`, or `QVN_STATUS_INVALID_ARGUMENT` for a null server.
[[nodiscard]] QVN_API qvn_status qvn_server_ports(const qvn_server* server, uint32_t* port, uint32_t* api_port);

/// @brief Stops every frontend, waits for the requests under way and destroys the server.
/// @param server The server, or null.
QVN_API void qvn_server_stop(qvn_server* server);

#ifdef __cplusplus
}
#endif

#endif
