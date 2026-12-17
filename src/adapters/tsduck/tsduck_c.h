#pragma once

#include "../native_bridge_wire.h"

#if defined(_WIN32)
#define QVN_TD_CALL __cdecl
#if defined(QVN_TD_EXPORT)
#define QVN_TD_API __declspec(dllexport)
#else
#define QVN_TD_API
#endif
#else
#define QVN_TD_CALL
#define QVN_TD_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Version two of the TSDuck C ABI. Text and arrays are borrowed during a call only; inputs are bounded to 1 MiB of text and 128 MiB of whole 188-byte packets.
 * @details Calls on distinct handles may overlap. Calls on one handle must be serialized.
 * The tuner is created, used and destroyed on one thread. Stream stop and destruction may run
 * on a thread different from start after start returns, and join the reading thread.
 * A callback must not call operations on its own handle. */
enum : int32_t { QVN_TD_ABI_VERSION = 2, QVN_TD_ABI_MINOR = 8 };
/** @brief The statuses of the calls: success, then one for each refusal of the tuner and one for an invalid request. */
enum : int32_t { QVN_TD_OK = 0, QVN_TD_BUSY = 1, QVN_TD_NO_SIGNAL = 2, QVN_TD_GONE = 3, QVN_TD_FAILED = 4, QVN_TD_PLP_REQUIRED = 5, QVN_TD_PLP_UNSUPPORTED = 6, QVN_TD_INVALID_REQUEST = 7, QVN_TD_CANCELLED = 8, QVN_TD_NO_SERVICE_TABLE = 9 };
// The layout of the cancel status is fixed.
static_assert(QVN_TD_CANCELLED == 8);
/** @brief Source kinds. */
enum : int32_t { QVN_TD_SOURCE_DEVICE = 0, QVN_TD_SOURCE_RECORDING = 1 };
/** @brief Satellite polarisation. */
enum : int32_t { QVN_TD_HORIZONTAL = QVN_NATIVE_HORIZONTAL, QVN_TD_VERTICAL = QVN_NATIVE_VERTICAL, QVN_TD_LEFT = QVN_NATIVE_LEFT, QVN_TD_RIGHT = QVN_NATIVE_RIGHT };
/** @brief Notices emitted without instance identifiers; stream end and failure describe reception termination. */
enum : int32_t { QVN_TD_NOTICE_BDA_UNKNOWN = 1, QVN_TD_NOTICE_BDA_UNCALIBRATED = 2, QVN_TD_NOTICE_BDA_MALFORMED = 3, QVN_TD_NOTICE_QUALITY_AVAILABLE = 4, QVN_TD_NOTICE_QUALITY_UNAVAILABLE = 5, QVN_TD_NOTICE_STREAM_ENDED = 6, QVN_TD_NOTICE_STREAM_FAILED = 7, QVN_TD_NOTICE_STREAM_CANCELLED = 8 };
/** @brief Delivery identifiers; a PLP of -1 means no selection. */
enum : int32_t { QVN_TD_TERRESTRIAL = QVN_NATIVE_TERRESTRIAL, QVN_TD_CABLE = QVN_NATIVE_CABLE, QVN_TD_SATELLITE = QVN_NATIVE_SATELLITE, QVN_TD_ATSC = QVN_NATIVE_ATSC };
/** @brief Measure units; absent means that the driver supplies no value. */
enum : int32_t { QVN_TD_ABSENT = QVN_NATIVE_ABSENT, QVN_TD_COUNTER = QVN_NATIVE_COUNTER, QVN_TD_PERCENT = QVN_NATIVE_PERCENT, QVN_TD_MILLIDECIBEL = QVN_NATIVE_MILLIDECIBEL };

/** @brief A tuner of a device or of a recording, read and tuned one call at a time. */
typedef struct qvn_td_tuner qvn_td_tuner;
/** @brief A multiplex that is received on a thread of its own. */
typedef struct qvn_td_stream qvn_td_stream;
/** @brief The filter that keeps the packets of one service. */
typedef struct qvn_td_filter qvn_td_filter;
/** @brief The reader that decodes the events of the packets it is given. */
typedef struct qvn_td_event_reader qvn_td_event_reader;

/** @brief UTF-8 bytes, not necessarily terminated. */
typedef qvn_native_text qvn_td_text;
/** @brief Carrier parameters; polarisation 0 horizontal, 1 vertical, 2 left, 3 right. */
typedef qvn_native_carrier qvn_td_carrier;
/** @brief A service and its optional LCN (-1 when absent). */
typedef struct { uint16_t network, transport, service; int32_t lcn; qvn_td_text name; } qvn_td_service;
/** @brief A guide event; starts is Unix seconds, lasts is duration in seconds. */
typedef struct { uint16_t network, transport, service, event; int64_t starts, lasts; qvn_td_text title, description; } qvn_td_event;
/** @brief A signed signal value with its unit. */
typedef qvn_native_measure qvn_td_measure;
/** @brief A signal reading; locked is zero or one, quality is distinct from strength and SNR. */
typedef qvn_native_signal qvn_td_signal;

/** @brief Component kinds of a service. */
enum : int32_t { QVN_TD_COMPONENT_VIDEO = 0, QVN_TD_COMPONENT_AUDIO = 1, QVN_TD_COMPONENT_SUBTITLE = 2, QVN_TD_COMPONENT_TELETEXT = 3, QVN_TD_COMPONENT_DATA = 4 };
/** @brief Video codecs, then audio codecs; each numbering is scoped to its component kind. */
enum : int32_t { QVN_TD_VIDEO_MPEG2 = 0, QVN_TD_VIDEO_H264 = 1, QVN_TD_VIDEO_HEVC = 2, QVN_TD_VIDEO_VVC = 3, QVN_TD_VIDEO_UNRECOGNISED = 4 };
enum : int32_t { QVN_TD_AUDIO_MPEG = 0, QVN_TD_AUDIO_AAC = 1, QVN_TD_AUDIO_AC3 = 2, QVN_TD_AUDIO_EAC3 = 3, QVN_TD_AUDIO_AC4 = 4, QVN_TD_AUDIO_DTS = 5, QVN_TD_AUDIO_UNRECOGNISED = 6 };
/** @brief Audio purposes, subtitle styles and teletext purposes; each numbering is scoped to its component kind. */
enum : int32_t { QVN_TD_AUDIO_UNSPECIFIED = 0, QVN_TD_AUDIO_CLEAN_EFFECTS = 1, QVN_TD_AUDIO_HEARING_IMPAIRED = 2, QVN_TD_AUDIO_VISUAL_COMMENTARY = 3 };
enum : int32_t { QVN_TD_SUBTITLE_NORMAL = 0, QVN_TD_SUBTITLE_HARD_OF_HEARING = 1 };
enum : int32_t { QVN_TD_TELETEXT_INITIAL = 0, QVN_TD_TELETEXT_SUBTITLES = 1, QVN_TD_TELETEXT_INFORMATION = 2, QVN_TD_TELETEXT_SCHEDULE = 3, QVN_TD_TELETEXT_HEARING_IMPAIRED_SUBTITLES = 4 };
/** @brief What a service broadcasts. */
enum : int32_t { QVN_TD_SERVICE_TELEVISION = 0, QVN_TD_SERVICE_RADIO = 1, QVN_TD_SERVICE_DATA = 2, QVN_TD_SERVICE_UNCLASSIFIED = 3 };
/** @brief Bits of the flags of a service description. */
enum : uint32_t { QVN_TD_SERVICE_HAS_TYPE = 1u << 0, QVN_TD_SERVICE_SCRAMBLED_KNOWN = 1u << 1, QVN_TD_SERVICE_SCRAMBLED = 1u << 2,
    QVN_TD_SERVICE_HD_KNOWN = 1u << 3, QVN_TD_SERVICE_HD = 1u << 4, QVN_TD_SERVICE_PROGRAMME_READ = 1u << 5 };
/** @brief Bits of the flags of a device topology. */
enum : uint32_t { QVN_TD_TOPOLOGY_SIGNAL_STATISTICS = 1u << 0, QVN_TD_TOPOLOGY_VENDOR_EXTENSION = 1u << 1, QVN_TD_TOPOLOGY_SHARED_DEMODULATOR = 1u << 2,
    QVN_TD_TOPOLOGY_MULTIPLE_PLP = 1u << 3, QVN_TD_TOPOLOGY_READ_WITHOUT_GRAPH = 1u << 4, QVN_TD_TOPOLOGY_IDENTIFIED = 1u << 5 };

/** @brief One elementary stream. Fields a kind does not use are zero or empty.
 * @details The codec is the video or audio codec of its kind, or the stream type of a data component. The purpose is the
 * audio purpose, subtitle style or teletext purpose of its kind. The page is the teletext page number a viewer types or
 * the composition page of a subtitle. */
typedef struct { uint32_t size; uint16_t pid; uint8_t kind, codec, purpose, reserved; uint16_t page, ancillary_page; uint16_t reserved_end;
    qvn_td_text language; } qvn_td_component;
/** @brief What a service is and carries; sent after the service list, one per service.
 * @details The size is the byte count of the structure as the bridge built it; read no field beyond it. Components are
 * an array of component_count elements, each component_size bytes apart; the array, the texts and the components are borrowed
 * during the call. The programme-read flag says whether the programme map was read: without it the array is empty and the
 * components are unknown, with it an empty array is a service that lists no stream. */
typedef struct { uint32_t size, flags; uint16_t network, transport, service; uint8_t service_type, kind; qvn_td_text provider;
    const qvn_td_component* components; uint64_t component_count; uint16_t reserved, reserved_end; uint32_t component_size; } qvn_td_service_details;
/** @brief One component descriptor of an event: stream content, component type and tag with the language. */
typedef struct { uint8_t stream_content, component_type, component_tag, reserved; char language[4]; } qvn_td_event_component;
/** @brief One parental rating of an event: the country code and the rating byte as broadcast. */
typedef struct { char country[4]; uint8_t rating, reserved[3]; } qvn_td_rating;
/** @brief What an event carries beyond its title and short description.
 * @details Content is content_count pairs of bytes: the content nibbles and the user byte. Ratings and components are arrays
 * of rating_size and component_size byte elements. Everything is borrowed during the call. */
typedef struct { uint32_t size, flags; uint16_t network, transport, service, event; qvn_td_text extended_description;
    const uint8_t* content; uint64_t content_count; const qvn_td_rating* ratings; uint64_t rating_count;
    const qvn_td_event_component* components; uint64_t component_count; uint32_t rating_size, component_size;
    uint8_t running_status, reserved[7]; qvn_td_text series_crid, episode_crid; } qvn_td_event_details;
/** @brief The instant a multiplex announces in its time and date table or its time offset table.
 * @details The utc is Unix seconds in universal time; the flags are zero. */
typedef struct { uint32_t size, flags; int64_t utc; } qvn_td_network_time;
/** @brief Topology of one tuner device, read without writing any property.
 * @details The caller sets size to the byte count of its structure; the bridge writes no byte beyond it and sets it to
 * the count written. The driver texts are valid until the next call of the reading on the same thread. */
typedef struct { uint32_t size, flags; uint16_t vendor, product, demodulator_nodes, tuner_group; qvn_td_text driver_name, driver_version; } qvn_td_device_topology;
// The layout of the service is fixed.
static_assert(sizeof(qvn_td_service) == 32 && offsetof(qvn_td_service, network) == 0 && offsetof(qvn_td_service, transport) == 2 &&
    offsetof(qvn_td_service, service) == 4 && offsetof(qvn_td_service, lcn) == 8 && offsetof(qvn_td_service, name) == 16);
// The layout of the event is fixed.
static_assert(sizeof(qvn_td_event) == 56 && offsetof(qvn_td_event, network) == 0 && offsetof(qvn_td_event, transport) == 2 &&
    offsetof(qvn_td_event, service) == 4 && offsetof(qvn_td_event, event) == 6 && offsetof(qvn_td_event, starts) == 8 &&
    offsetof(qvn_td_event, lasts) == 16 && offsetof(qvn_td_event, title) == 24 && offsetof(qvn_td_event, description) == 40);

// The layout of the component is fixed.
static_assert(sizeof(qvn_td_component) == 32 && offsetof(qvn_td_component, pid) == 4 && offsetof(qvn_td_component, kind) == 6 &&
    offsetof(qvn_td_component, codec) == 7 && offsetof(qvn_td_component, purpose) == 8 && offsetof(qvn_td_component, page) == 10 &&
    offsetof(qvn_td_component, ancillary_page) == 12 && offsetof(qvn_td_component, language) == 16);
// The layout of the service details is fixed.
static_assert(sizeof(qvn_td_service_details) == 56 && offsetof(qvn_td_service_details, flags) == 4 && offsetof(qvn_td_service_details, network) == 8 &&
    offsetof(qvn_td_service_details, service) == 12 && offsetof(qvn_td_service_details, service_type) == 14 && offsetof(qvn_td_service_details, kind) == 15 &&
    offsetof(qvn_td_service_details, provider) == 16 && offsetof(qvn_td_service_details, components) == 32 &&
    offsetof(qvn_td_service_details, component_count) == 40 && offsetof(qvn_td_service_details, reserved) == 48 &&
    offsetof(qvn_td_service_details, component_size) == 52);
// The layout of the event element is fixed.
static_assert(sizeof(qvn_td_event_component) == 8 && sizeof(qvn_td_rating) == 8);
// The layout of the event details is fixed.
static_assert(sizeof(qvn_td_event_details) == 128 && offsetof(qvn_td_event_details, event) == 14 && offsetof(qvn_td_event_details, extended_description) == 16 &&
    offsetof(qvn_td_event_details, content) == 32 && offsetof(qvn_td_event_details, ratings) == 48 && offsetof(qvn_td_event_details, components) == 64 &&
    offsetof(qvn_td_event_details, rating_size) == 80 && offsetof(qvn_td_event_details, component_size) == 84 && offsetof(qvn_td_event_details, running_status) == 88 &&
    offsetof(qvn_td_event_details, series_crid) == 96 && offsetof(qvn_td_event_details, episode_crid) == 112);
// The layout of the network time is fixed.
static_assert(sizeof(qvn_td_network_time) == 16 && offsetof(qvn_td_network_time, utc) == 8);
// The layout of the device topology is fixed.
static_assert(sizeof(qvn_td_device_topology) == 48 && offsetof(qvn_td_device_topology, vendor) == 8 && offsetof(qvn_td_device_topology, tuner_group) == 14 &&
    offsetof(qvn_td_device_topology, driver_name) == 16 && offsetof(qvn_td_device_topology, driver_version) == 32);
/* Callbacks borrow their arguments only, never throw or reenter the DLL. */
/** @brief Receives one service of a read: the caller context and the service. */
typedef void (QVN_TD_CALL *qvn_td_services_cb)(void*, const qvn_td_service*);
/** @brief Receives one device: the caller context, its name and detail, its delivery systems with their count, and its USB vendor and product, -1 when absent. */
typedef void (QVN_TD_CALL *qvn_td_device_cb)(void*, qvn_td_text, qvn_td_text, const qvn_td_text*, uint64_t, int32_t, int32_t);
/** @brief Receives one carrier: the caller context and the carrier. */
typedef void (QVN_TD_CALL *qvn_td_carrier_cb)(void*, const qvn_td_carrier*);
/** @brief Receives one notice: the caller context and a QVN_TD_NOTICE_ code. */
typedef void (QVN_TD_CALL *qvn_td_notice_cb)(void*, int32_t);
/** @brief Receives whole transport packets: the caller context, the bytes and their count. */
typedef void (QVN_TD_CALL *qvn_td_packets_cb)(void*, const uint8_t*, uint64_t);
/** @brief Receives one announced event: the caller context and the event. */
typedef void (QVN_TD_CALL *qvn_td_event_cb)(void*, const qvn_td_event*);
/** @brief Receives one signal reading: the caller context and the reading. */
typedef void (QVN_TD_CALL *qvn_td_signal_cb)(void*, const qvn_td_signal*);
/** @brief Receives the end of a stream: the caller context. */
typedef void (QVN_TD_CALL *qvn_td_end_cb)(void*);
/** @brief Receives the description of one service: the caller context and the description. */
typedef void (QVN_TD_CALL *qvn_td_service_details_cb)(void*, const qvn_td_service_details*);
/** @brief Receives the details of one event, just before the event itself: the caller context and the details. */
typedef void (QVN_TD_CALL *qvn_td_event_details_cb)(void*, const qvn_td_event_details*);
/** @brief Receives one text: the caller context and the text. */
typedef void (QVN_TD_CALL *qvn_td_text_cb)(void*, qvn_td_text);
/** @brief Receives the instant a time table announced: the caller context and the instant. */
typedef void (QVN_TD_CALL *qvn_td_time_cb)(void*, const qvn_td_network_time*);

/** @brief Gets the ABI version. */
QVN_TD_API uint32_t QVN_TD_CALL qvn_td_version(void);
/** @brief Gets the additive ABI minor version. */
QVN_TD_API uint32_t QVN_TD_CALL qvn_td_minor_version(void);
/** @brief Borrows the compiled source revision for runtime provenance checks. */
QVN_TD_API qvn_native_text QVN_TD_CALL qvn_td_source_commit(void);
/** @brief Registers future notices; null clears the receiver.
 * @details Register before opening handles, clear after joining all receivers. Notices before
 * registration are lost; registration reports the SDK quality capability. The callback may run
 * on any thread; it must not throw or reenter operations other than copying its diagnostic.
 * Replacing or clearing drains in-flight notices before returning.
 * Calling from a notice callback returns QVN_TD_INVALID_REQUEST.
 */
[[nodiscard]] QVN_TD_API int32_t QVN_TD_CALL qvn_td_set_notice_cb(void*, qvn_td_notice_cb);
/** @brief Creates a tuner on the calling thread; null on failure. Source kind selects a device or recording. */
QVN_TD_API qvn_td_tuner* QVN_TD_CALL qvn_td_tuner_create(qvn_td_text source, uint32_t wait_ms, int32_t source_kind);
/** @brief Destroys a tuner on its creating thread, closing the device. */
QVN_TD_API void QVN_TD_CALL qvn_td_tuner_destroy(qvn_td_tuner*);
/** @brief Tunes the carrier; returns a status code. */
[[nodiscard]] QVN_TD_API int32_t QVN_TD_CALL qvn_td_tune(qvn_td_tuner*, const qvn_td_carrier*);
/** @brief Tunes with borrowed synchronous signal observations; callback may be null. */
[[nodiscard]] QVN_TD_API int32_t QVN_TD_CALL qvn_td_tune_observed(qvn_td_tuner*, const qvn_td_carrier*, void*, qvn_td_signal_cb);
/** @brief Lists the services of the tuned carrier, synchronously. */
[[nodiscard]] QVN_TD_API int32_t QVN_TD_CALL qvn_td_services(qvn_td_tuner*, void*, qvn_td_services_cb);
/** @brief Emits the current actual carrier, if known; no callback when absent. */
[[nodiscard]] QVN_TD_API int32_t QVN_TD_CALL qvn_td_actual_carrier(qvn_td_tuner*, void*, qvn_td_carrier_cb);
/** @brief Emits the carriers announced by the last services read. */
[[nodiscard]] QVN_TD_API int32_t QVN_TD_CALL qvn_td_discoveries(qvn_td_tuner*, void*, qvn_td_carrier_cb);
/** @brief Borrows diagnostic text until the next tune or service read. */
QVN_TD_API qvn_td_text QVN_TD_CALL qvn_td_last_failure(qvn_td_tuner*);
/** @brief Copies the bounded diagnostic of one handle; all null selects the caller-thread create error. */
QVN_TD_API uint64_t QVN_TD_CALL qvn_td_last_error(const qvn_td_tuner*, const qvn_td_stream*, const qvn_td_filter*, const qvn_td_event_reader*, char*, uint64_t);
/** @brief Enumerates devices synchronously; USB vendor and product are -1 when absent. */
[[nodiscard]] QVN_TD_API int32_t QVN_TD_CALL qvn_td_inventory(int32_t source_kind, void*, qvn_td_device_cb);
/** @brief Creates a stream; its callbacks run on the reading thread. */
QVN_TD_API qvn_td_stream* QVN_TD_CALL qvn_td_stream_create(qvn_td_text source, uint32_t wait_ms, int32_t source_kind,
    void*, qvn_td_packets_cb, qvn_td_event_cb, qvn_td_signal_cb, qvn_td_end_cb);
/** @brief Stops and destroys the stream; no more callbacks after return. */
QVN_TD_API void QVN_TD_CALL qvn_td_stream_destroy(qvn_td_stream*);
/** @brief Starts a stream, returning once tuning succeeds or fails. */
[[nodiscard]] QVN_TD_API int32_t QVN_TD_CALL qvn_td_stream_start(qvn_td_stream*, const qvn_td_carrier*);
/** @brief Stops and joins the stream; no more callbacks after return. */
QVN_TD_API void QVN_TD_CALL qvn_td_stream_stop(qvn_td_stream*);
/** @brief Creates a filter of one service, null on failure. */
QVN_TD_API qvn_td_filter* QVN_TD_CALL qvn_td_filter_create(uint16_t service);
/** @brief Destroys a filter. */
QVN_TD_API void QVN_TD_CALL qvn_td_filter_destroy(qvn_td_filter*);
/** @brief Filters whole packets and emits output synchronously. */
[[nodiscard]] QVN_TD_API int32_t QVN_TD_CALL qvn_td_filter_read(qvn_td_filter*, const uint8_t*, uint64_t, void*, qvn_td_packets_cb);
/** @brief Creates a stateful event reader, null on failure. */
QVN_TD_API qvn_td_event_reader* QVN_TD_CALL qvn_td_event_reader_create(void*, qvn_td_event_cb);
/** @brief Decodes events in whole packets synchronously. */
[[nodiscard]] QVN_TD_API int32_t QVN_TD_CALL qvn_td_event_reader_read(qvn_td_event_reader*, const uint8_t*, uint64_t);
/** @brief Destroys an event reader. */
QVN_TD_API void QVN_TD_CALL qvn_td_event_reader_destroy(qvn_td_event_reader*);
/** @brief Decodes services from a stretch of transport packets synchronously. */
[[nodiscard]] QVN_TD_API int32_t QVN_TD_CALL qvn_td_services_read(const uint8_t*, uint64_t, void*, qvn_td_services_cb);
/** @brief Emits the description of each service of the last service read, synchronously.
 * @details Each description follows the service of the same network, transport and service identifiers. A tuner that
 * never read services emits nothing. */
[[nodiscard]] QVN_TD_API int32_t QVN_TD_CALL qvn_td_describe_services(qvn_td_tuner*, void*, qvn_td_service_details_cb);
/** @brief Decodes the descriptions of services from a stretch of transport packets synchronously. */
[[nodiscard]] QVN_TD_API int32_t QVN_TD_CALL qvn_td_describe_services_read(const uint8_t*, uint64_t, void*, qvn_td_service_details_cb);
/** @brief Sets the receiver of event details for the next reads; a null callback clears it.
 * @details The details of an event arrive in one call just before the call of the event they belong to, and a receiver
 * keeps one set at a time: details followed by another event than their own, or by other details, are forgotten.
 * The receiver is replaced whole. A call that had already started may still reach the previous receiver after this
 * returns, at most one; no call that starts later does. */
[[nodiscard]] QVN_TD_API int32_t QVN_TD_CALL qvn_td_event_reader_set_details_cb(qvn_td_event_reader*, void*, qvn_td_event_details_cb);
/** @brief Sets the receiver of event details of a stream, called on its reading thread; a null callback clears it.
 * @details As for the reader: replaced whole, with at most one call in flight reaching the previous receiver afterwards. */
[[nodiscard]] QVN_TD_API int32_t QVN_TD_CALL qvn_td_stream_set_details_cb(qvn_td_stream*, void*, qvn_td_event_details_cb);
/** @brief Sets the receiver of the instants of time tables for the next reads; a null callback clears it.
 * @details Replaced whole, with at most one call in flight reaching the previous receiver afterwards. */
[[nodiscard]] QVN_TD_API int32_t QVN_TD_CALL qvn_td_event_reader_set_time_cb(qvn_td_event_reader*, void*, qvn_td_time_cb);
/** @brief Sets the receiver of the instants of time tables of a stream, called on its reading thread; a null callback clears it.
 * @details Replaced whole, with at most one call in flight reaching the previous receiver afterwards. */
[[nodiscard]] QVN_TD_API int32_t QVN_TD_CALL qvn_td_stream_set_time_cb(qvn_td_stream*, void*, qvn_td_time_cb);
/** @brief Reads the topology of the device at an ordinal of the inventory without writing a property.
 * @details The tuner types of the device arrive one per call of the callback, named as the inventory names its systems.
 * An ordinal of 256 or more answers QVN_TD_GONE without reading the inventory; any other ordinal asks it, and its failure is the answer,
 * as is QVN_TD_GONE for an ordinal beyond what it lists.
 * On Windows the structure also holds the demodulator nodes of the filter and QVN_TD_TOPOLOGY_SIGNAL_STATISTICS, the provider and the version
 * of the driver package as driver_name and driver_version, QVN_TD_TOPOLOGY_VENDOR_EXTENSION for a model with an extension of its own, and a
 * tuner_group, from 1, shared by the filters that stand on one receiver and zero for a filter on its own. QVN_TD_TOPOLOGY_SHARED_DEMODULATOR
 * and QVN_TD_TOPOLOGY_MULTIPLE_PLP are never set: nothing the bridge reads tells them, and a caller reads the group instead. */
[[nodiscard]] QVN_TD_API int32_t QVN_TD_CALL qvn_td_device_topology_read(uint64_t, qvn_td_device_topology*, void*, qvn_td_text_cb);

#ifdef __cplusplus
}
#endif
