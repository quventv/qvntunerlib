/// @file
/// @brief A bridge whose tuner acts out its scripted name.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <new>
#include <string_view>

#include "adapters/tsduck/tsduck_c.h"

namespace {

/// @brief What the descriptions of services look like when a scripted tuner is asked for them.
enum class Descriptions { complete, failing, malformed, null_description, unmatched, too_small, unmapped };

/// @brief What one scripted tuner answers to each call.
struct Script {
    /// @brief The device name that selects the script.
    std::string_view name;
    /// @brief What a tune answers.
    int32_t tune;
    /// @brief What the read of the services answers.
    int32_t services;
    /// @brief What the read of the carriers answers.
    int32_t carriers;
    /// @brief How many times the actual carrier is announced.
    unsigned actual_carriers;
    /// @brief Whether the second service is handed over as null.
    bool null_service;
    /// @brief What the descriptions of the services look like.
    Descriptions descriptions;
};

/// @brief The scripts, found by the name of the device.
constexpr std::array scripts{
    Script{"locked", QVN_TD_OK, QVN_TD_OK, QVN_TD_OK, 1, false, Descriptions::complete},
    Script{"silent", QVN_TD_NO_SIGNAL, QVN_TD_NO_SIGNAL, QVN_TD_OK, 0, false, Descriptions::complete},
    Script{"busy", QVN_TD_BUSY, QVN_TD_BUSY, QVN_TD_OK, 0, false, Descriptions::complete},
    Script{"gone", QVN_TD_GONE, QVN_TD_GONE, QVN_TD_OK, 0, false, Descriptions::complete},
    Script{"cancelled", QVN_TD_CANCELLED, QVN_TD_CANCELLED, QVN_TD_OK, 0, false, Descriptions::complete},
    Script{"beyond-the-abi", 99, 99, QVN_TD_OK, 0, false, Descriptions::complete},
    Script{"untabled", QVN_TD_NO_SERVICE_TABLE, QVN_TD_NO_SERVICE_TABLE, QVN_TD_OK, 0, false, Descriptions::complete},
    Script{"unread-carriers", QVN_TD_OK, QVN_TD_OK, QVN_TD_FAILED, 1, false, Descriptions::complete},
    Script{"two-actual-carriers", QVN_TD_OK, QVN_TD_OK, QVN_TD_OK, 2, false, Descriptions::complete},
    Script{"null-service", QVN_TD_OK, QVN_TD_OK, QVN_TD_OK, 1, true, Descriptions::complete},
    Script{"unread-descriptions", QVN_TD_OK, QVN_TD_OK, QVN_TD_OK, 1, false, Descriptions::failing},
    Script{"malformed-descriptions", QVN_TD_OK, QVN_TD_OK, QVN_TD_OK, 1, false, Descriptions::malformed},
    Script{"null-description", QVN_TD_OK, QVN_TD_OK, QVN_TD_OK, 1, false, Descriptions::null_description},
    Script{"unmatched-descriptions", QVN_TD_OK, QVN_TD_OK, QVN_TD_OK, 1, false, Descriptions::unmatched},
    Script{"too-small-descriptions", QVN_TD_OK, QVN_TD_OK, QVN_TD_OK, 1, false, Descriptions::too_small},
    Script{"unmapped-descriptions", QVN_TD_OK, QVN_TD_OK, QVN_TD_OK, 1, false, Descriptions::unmapped},
};

/// @brief What the bridge says of its last failure.
constexpr std::string_view diagnostic = "scripted bridge";
/// @brief The distance of the carrier the network announces.
constexpr uint64_t neighbour_hertz = 8'000'000;

/// @brief Wraps a text for the interface.
/// @param text The text, which must outlive the wrapper.
/// @return The text as the interface carries it.
[[nodiscard]] qvn_td_text text_of(std::string_view text) noexcept { return {text.data(), text.size()}; }

} // namespace

/// @brief The tuner the bridge makes.
struct qvn_td_tuner {
    /// @brief What the tuner answers.
    const Script* script;
    /// @brief The carrier of the last tune.
    qvn_td_carrier tuned;
};

extern "C" {

/// @brief Reports the major version of the interface.
uint32_t QVN_TD_CALL qvn_td_version(void) { return QVN_TD_ABI_VERSION; }
/// @brief Reports the minor version of the interface.
uint32_t QVN_TD_CALL qvn_td_minor_version(void) { return QVN_TD_ABI_MINOR; }
/// @brief Names the source the bridge stands for.
qvn_native_text QVN_TD_CALL qvn_td_source_commit(void) { return text_of("dev"); }
/// @brief Takes the notice callback and never calls it.
int32_t QVN_TD_CALL qvn_td_set_notice_cb(void*, qvn_td_notice_cb) { return QVN_TD_OK; }

/// @brief Makes the tuner whose script the name selects.
qvn_td_tuner* QVN_TD_CALL qvn_td_tuner_create(qvn_td_text source, uint32_t, int32_t)
{
    const std::string_view name(source.data, static_cast<std::size_t>(source.size));
    const auto found = std::ranges::find(scripts, name, &Script::name);
    return found == scripts.end() ? nullptr : new (std::nothrow) qvn_td_tuner{&*found, {}};
}

/// @brief Destroys a tuner.
void QVN_TD_CALL qvn_td_tuner_destroy(qvn_td_tuner* tuner) { delete tuner; }

/// @brief Answers a tune as its script says, reporting one reading.
int32_t QVN_TD_CALL qvn_td_tune_observed(qvn_td_tuner* tuner, const qvn_td_carrier* carrier, void* context, qvn_td_signal_cb observed)
{
    if (!tuner || !carrier) { return QVN_TD_INVALID_REQUEST; }
    tuner->tuned = *carrier;
    if (observed) {
        const qvn_td_measure absent{0, QVN_TD_ABSENT, QVN_NATIVE_SCALE_UNKNOWN};
        const qvn_td_signal reading{tuner->script->tune == QVN_TD_OK ? 1 : 0, absent, absent, {73, QVN_TD_PERCENT, QVN_NATIVE_SCALE_UNKNOWN}};
        observed(context, &reading);
    }
    return tuner->script->tune;
}

/// @brief Answers a tune as its script says.
int32_t QVN_TD_CALL qvn_td_tune(qvn_td_tuner* tuner, const qvn_td_carrier* carrier)
{
    return qvn_td_tune_observed(tuner, carrier, nullptr, nullptr);
}

/// @brief Hands over two services, the second one as null when the script says so.
int32_t QVN_TD_CALL qvn_td_services(qvn_td_tuner* tuner, void* context, qvn_td_services_cb found)
{
    if (!tuner || !found) { return QVN_TD_INVALID_REQUEST; }
    if (tuner->script->services != QVN_TD_OK) { return tuner->script->services; }
    const qvn_td_service numbered{1, 2, 101, 7, text_of("Scripted one")};
    const qvn_td_service unnumbered{1, 2, 102, -1, text_of("Scripted two")};
    found(context, &numbered);
    found(context, tuner->script->null_service ? nullptr : &unnumbered);
    return QVN_TD_OK;
}

/// @brief Hands over the descriptions the script names.
int32_t QVN_TD_CALL qvn_td_describe_services(qvn_td_tuner* tuner, void* context, qvn_td_service_details_cb found)
{
    if (!tuner || !found) { return QVN_TD_INVALID_REQUEST; }
    constexpr qvn_td_component video{sizeof(qvn_td_component), 0x100, QVN_TD_COMPONENT_VIDEO, QVN_TD_VIDEO_H264, 0, 0, 0, 0, 0, {nullptr, 0}};
    const qvn_td_component picture_and_sound[]{video,
        {sizeof(qvn_td_component), 0x101, QVN_TD_COMPONENT_AUDIO, QVN_TD_AUDIO_AAC, QVN_TD_AUDIO_VISUAL_COMMENTARY, 0, 0, 0, 0, text_of("ita")},
        {sizeof(qvn_td_component), 0x102, QVN_TD_COMPONENT_SUBTITLE, 0, QVN_TD_SUBTITLE_HARD_OF_HEARING, 0, 1, 2, 0, text_of("ita")},
        {sizeof(qvn_td_component), 0x103, QVN_TD_COMPONENT_TELETEXT, 0, QVN_TD_TELETEXT_SUBTITLES, 0, 777, 0, 0, text_of("eng")},
        {sizeof(qvn_td_component), 0x104, QVN_TD_COMPONENT_DATA, 0x0B, 0, 0, 0, 0, 0, {nullptr, 0}}};
    const qvn_td_component sound[]{{sizeof(qvn_td_component), 0x201, QVN_TD_COMPONENT_AUDIO, QVN_TD_AUDIO_MPEG, 0, 0, 0, 0, 0, {nullptr, 0}}};

    qvn_td_service_details television{sizeof(qvn_td_service_details),
        QVN_TD_SERVICE_HAS_TYPE | QVN_TD_SERVICE_SCRAMBLED_KNOWN | QVN_TD_SERVICE_HD_KNOWN | QVN_TD_SERVICE_HD | QVN_TD_SERVICE_PROGRAMME_READ,
        1, 2, 101, 0x19, QVN_TD_SERVICE_TELEVISION, text_of("Scripted provider"), picture_and_sound, std::size(picture_and_sound), 0, 0,
        sizeof(qvn_td_component)};
    qvn_td_service_details radio{sizeof(qvn_td_service_details), QVN_TD_SERVICE_HAS_TYPE | QVN_TD_SERVICE_SCRAMBLED_KNOWN | QVN_TD_SERVICE_SCRAMBLED |
        QVN_TD_SERVICE_PROGRAMME_READ, 1, 2, 102, 0x02, QVN_TD_SERVICE_RADIO, {nullptr, 0}, sound, std::size(sound), 0, 0, sizeof(qvn_td_component)};
    switch (tuner->script->descriptions) {
    case Descriptions::complete:
        break;
    case Descriptions::failing:
        return QVN_TD_FAILED;
    case Descriptions::malformed:
        television.kind = 99;
        break;
    case Descriptions::null_description:
        found(context, nullptr);
        return QVN_TD_OK;
    case Descriptions::unmatched:
        television.service = 999;
        radio.service = 998;
        break;
    case Descriptions::too_small:
        television.size = 8;
        break;
    case Descriptions::unmapped: {
        // Services the tables name, with no programme map read.
        qvn_td_service_details named_television{sizeof(qvn_td_service_details), QVN_TD_SERVICE_HAS_TYPE, 1, 2, 101, 0x19, QVN_TD_SERVICE_TELEVISION,
            {nullptr, 0}, nullptr, 0, 0, 0, sizeof(qvn_td_component)};
        qvn_td_service_details named_radio{sizeof(qvn_td_service_details), QVN_TD_SERVICE_HAS_TYPE, 1, 2, 102, 0x02, QVN_TD_SERVICE_RADIO,
            {nullptr, 0}, nullptr, 0, 0, 0, sizeof(qvn_td_component)};
        found(context, &named_television);
        found(context, &named_radio);
        return QVN_TD_OK;
    }
    }
    found(context, &television);
    found(context, &radio);
    return QVN_TD_OK;
}

/// @brief Announces the actual carrier as many times as the script says.
int32_t QVN_TD_CALL qvn_td_actual_carrier(qvn_td_tuner* tuner, void* context, qvn_td_carrier_cb found)
{
    if (!tuner || !found) { return QVN_TD_INVALID_REQUEST; }
    if (tuner->script->carriers != QVN_TD_OK) { return tuner->script->carriers; }
    for (unsigned at = 0; at < tuner->script->actual_carriers; ++at) { found(context, &tuner->tuned); }
    return QVN_TD_OK;
}

/// @brief Announces one carrier beside the tuned one.
int32_t QVN_TD_CALL qvn_td_discoveries(qvn_td_tuner* tuner, void* context, qvn_td_carrier_cb found)
{
    if (!tuner || !found) { return QVN_TD_INVALID_REQUEST; }
    if (tuner->script->carriers != QVN_TD_OK) { return tuner->script->carriers; }
    auto neighbour = tuner->tuned;
    neighbour.hz += neighbour_hertz;
    found(context, &neighbour);
    return QVN_TD_OK;
}

/// @brief Gives the diagnostic.
qvn_td_text QVN_TD_CALL qvn_td_last_failure(qvn_td_tuner*) { return text_of(diagnostic); }

/// @brief Copies the diagnostic.
uint64_t QVN_TD_CALL qvn_td_last_error(const qvn_td_tuner*, const qvn_td_stream*, const qvn_td_filter*, const qvn_td_event_reader*,
    char* destination, uint64_t capacity)
{
    if (!destination || capacity == 0) { return diagnostic.size(); }
    const auto count = (std::min)(capacity, static_cast<uint64_t>(diagnostic.size()));
    std::memcpy(destination, diagnostic.data(), static_cast<std::size_t>(count));
    return count;
}

/// @brief Lists two devices, one without identifiers.
int32_t QVN_TD_CALL qvn_td_inventory(int32_t, void* context, qvn_td_device_cb found)
{
    if (!found) { return QVN_TD_INVALID_REQUEST; }
    const std::array systems{text_of("DVB-T"), text_of("DVB-T2")};
    found(context, text_of("Scripted tuner"), text_of(""), systems.data(), systems.size(), 0x2040, 0x8268);
    found(context, text_of("Scripted tuner without identifiers"), text_of(""), nullptr, 0, -1, -1);
    return QVN_TD_OK;
}

/// @brief Refuses a stream, which belongs to the real-bridge cases.
qvn_td_stream* QVN_TD_CALL qvn_td_stream_create(qvn_td_text, uint32_t, int32_t, void*, qvn_td_packets_cb, qvn_td_event_cb, qvn_td_signal_cb,
    qvn_td_end_cb)
{
    return nullptr;
}
/// @brief Ignores a stream, which belongs to the real-bridge cases.
void QVN_TD_CALL qvn_td_stream_destroy(qvn_td_stream*) {}
/// @brief Refuses a start, which belongs to the real-bridge cases.
int32_t QVN_TD_CALL qvn_td_stream_start(qvn_td_stream*, const qvn_td_carrier*) { return QVN_TD_FAILED; }
/// @brief Ignores a stop, which belongs to the real-bridge cases.
void QVN_TD_CALL qvn_td_stream_stop(qvn_td_stream*) {}
/// @brief Refuses a filter, which belongs to the real-bridge cases.
qvn_td_filter* QVN_TD_CALL qvn_td_filter_create(uint16_t) { return nullptr; }
/// @brief Ignores a filter, which belongs to the real-bridge cases.
void QVN_TD_CALL qvn_td_filter_destroy(qvn_td_filter*) {}
/// @brief Refuses a read, which belongs to the real-bridge cases.
int32_t QVN_TD_CALL qvn_td_filter_read(qvn_td_filter*, const uint8_t*, uint64_t, void*, qvn_td_packets_cb) { return QVN_TD_FAILED; }
/// @brief Refuses an event reader, which belongs to the real-bridge cases.
qvn_td_event_reader* QVN_TD_CALL qvn_td_event_reader_create(void*, qvn_td_event_cb) { return nullptr; }
/// @brief Refuses a read, which belongs to the real-bridge cases.
int32_t QVN_TD_CALL qvn_td_event_reader_read(qvn_td_event_reader*, const uint8_t*, uint64_t) { return QVN_TD_FAILED; }
/// @brief Ignores an event reader, which belongs to the real-bridge cases.
void QVN_TD_CALL qvn_td_event_reader_destroy(qvn_td_event_reader*) {}
/// @brief Refuses a read of services, which belongs to the real-bridge cases.
int32_t QVN_TD_CALL qvn_td_services_read(const uint8_t*, uint64_t, void*, qvn_td_services_cb) { return QVN_TD_FAILED; }
/// @brief Refuses a read of descriptions, which belongs to the real-bridge cases.
int32_t QVN_TD_CALL qvn_td_describe_services_read(const uint8_t*, uint64_t, void*, qvn_td_service_details_cb) { return QVN_TD_FAILED; }
/// @brief Refuses a callback, which belongs to the real-bridge cases.
int32_t QVN_TD_CALL qvn_td_event_reader_set_details_cb(qvn_td_event_reader*, void*, qvn_td_event_details_cb) { return QVN_TD_FAILED; }
/// @brief Refuses a callback, which belongs to the real-bridge cases.
int32_t QVN_TD_CALL qvn_td_stream_set_details_cb(qvn_td_stream*, void*, qvn_td_event_details_cb) { return QVN_TD_FAILED; }
/// @brief Refuses a callback, which belongs to the real-bridge cases.
int32_t QVN_TD_CALL qvn_td_event_reader_set_time_cb(qvn_td_event_reader*, void*, qvn_td_time_cb) { return QVN_TD_FAILED; }
/// @brief Refuses a callback, which belongs to the real-bridge cases.
int32_t QVN_TD_CALL qvn_td_stream_set_time_cb(qvn_td_stream*, void*, qvn_td_time_cb) { return QVN_TD_FAILED; }
/// @brief Reports that no device is there.
int32_t QVN_TD_CALL qvn_td_device_topology_read(uint64_t, qvn_td_device_topology*, void*, qvn_td_text_cb) { return QVN_TD_GONE; }

} // extern "C"
