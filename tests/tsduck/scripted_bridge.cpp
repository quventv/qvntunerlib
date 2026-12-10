// A bridge of the current ABI whose tuner acts out the script its device name carries.
#include "adapters/tsduck/tsduck_c.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <new>
#include <string_view>

namespace {

/// @brief What one scripted tuner answers to each call.
struct Script {
    std::string_view name;
    int32_t tune;
    int32_t services;
    int32_t carriers;
    unsigned actual_carriers;
    bool null_service;
};

constexpr std::array scripts{
    Script{"locked", QVN_TD_OK, QVN_TD_OK, QVN_TD_OK, 1, false},
    Script{"silent", QVN_TD_NO_SIGNAL, QVN_TD_NO_SIGNAL, QVN_TD_OK, 0, false},
    Script{"busy", QVN_TD_BUSY, QVN_TD_BUSY, QVN_TD_OK, 0, false},
    Script{"gone", QVN_TD_GONE, QVN_TD_GONE, QVN_TD_OK, 0, false},
    Script{"cancelled", QVN_TD_CANCELLED, QVN_TD_CANCELLED, QVN_TD_OK, 0, false},
    Script{"beyond-the-abi", 99, 99, QVN_TD_OK, 0, false},
    Script{"unread-carriers", QVN_TD_OK, QVN_TD_OK, QVN_TD_FAILED, 1, false},
    Script{"two-actual-carriers", QVN_TD_OK, QVN_TD_OK, QVN_TD_OK, 2, false},
    Script{"null-service", QVN_TD_OK, QVN_TD_OK, QVN_TD_OK, 1, true},
};

constexpr std::string_view diagnostic = "scripted bridge";
constexpr uint64_t neighbour_hertz = 8'000'000;

[[nodiscard]] qvn_td_text text_of(std::string_view text) noexcept { return {text.data(), text.size()}; }

} // namespace

struct qvn_td_tuner {
    const Script* script;
    qvn_td_carrier tuned;
};

extern "C" {

uint32_t QVN_TD_CALL qvn_td_version(void) { return QVN_TD_ABI_VERSION; }
uint32_t QVN_TD_CALL qvn_td_minor_version(void) { return QVN_TD_ABI_MINOR; }
qvn_native_text QVN_TD_CALL qvn_td_source_commit(void) { return text_of("dev"); }
int32_t QVN_TD_CALL qvn_td_set_notice_cb(void*, qvn_td_notice_cb) { return QVN_TD_OK; }

qvn_td_tuner* QVN_TD_CALL qvn_td_tuner_create(qvn_td_text source, uint32_t, int32_t)
{
    const std::string_view name(source.data, static_cast<std::size_t>(source.size));
    const auto found = std::ranges::find(scripts, name, &Script::name);
    return found == scripts.end() ? nullptr : new (std::nothrow) qvn_td_tuner{&*found, {}};
}

void QVN_TD_CALL qvn_td_tuner_destroy(qvn_td_tuner* tuner) { delete tuner; }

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

int32_t QVN_TD_CALL qvn_td_tune(qvn_td_tuner* tuner, const qvn_td_carrier* carrier)
{
    return qvn_td_tune_observed(tuner, carrier, nullptr, nullptr);
}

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

int32_t QVN_TD_CALL qvn_td_actual_carrier(qvn_td_tuner* tuner, void* context, qvn_td_carrier_cb found)
{
    if (!tuner || !found) { return QVN_TD_INVALID_REQUEST; }
    if (tuner->script->carriers != QVN_TD_OK) { return tuner->script->carriers; }
    for (unsigned at = 0; at < tuner->script->actual_carriers; ++at) { found(context, &tuner->tuned); }
    return QVN_TD_OK;
}

int32_t QVN_TD_CALL qvn_td_discoveries(qvn_td_tuner* tuner, void* context, qvn_td_carrier_cb found)
{
    if (!tuner || !found) { return QVN_TD_INVALID_REQUEST; }
    if (tuner->script->carriers != QVN_TD_OK) { return tuner->script->carriers; }
    auto neighbour = tuner->tuned;
    neighbour.hz += neighbour_hertz;
    found(context, &neighbour);
    return QVN_TD_OK;
}

qvn_td_text QVN_TD_CALL qvn_td_last_failure(qvn_td_tuner*) { return text_of(diagnostic); }

uint64_t QVN_TD_CALL qvn_td_last_error(const qvn_td_tuner*, const qvn_td_stream*, const qvn_td_filter*, const qvn_td_event_reader*,
    char* destination, uint64_t capacity)
{
    if (!destination || capacity == 0) { return diagnostic.size(); }
    const auto count = (std::min)(capacity, static_cast<uint64_t>(diagnostic.size()));
    std::memcpy(destination, diagnostic.data(), static_cast<std::size_t>(count));
    return count;
}

int32_t QVN_TD_CALL qvn_td_inventory(int32_t, void* context, qvn_td_device_cb found)
{
    if (!found) { return QVN_TD_INVALID_REQUEST; }
    const std::array systems{text_of("DVB-T"), text_of("DVB-T2")};
    found(context, text_of("Scripted tuner"), text_of(""), systems.data(), systems.size(), 0x2040, 0x8268);
    found(context, text_of("Scripted tuner without identifiers"), text_of(""), nullptr, 0, -1, -1);
    return QVN_TD_OK;
}

// Reception and decoding belong to the cases that drive the real bridge.
qvn_td_stream* QVN_TD_CALL qvn_td_stream_create(qvn_td_text, uint32_t, int32_t, void*, qvn_td_packets_cb, qvn_td_event_cb, qvn_td_signal_cb,
    qvn_td_end_cb)
{
    return nullptr;
}
void QVN_TD_CALL qvn_td_stream_destroy(qvn_td_stream*) {}
int32_t QVN_TD_CALL qvn_td_stream_start(qvn_td_stream*, const qvn_td_carrier*) { return QVN_TD_FAILED; }
void QVN_TD_CALL qvn_td_stream_stop(qvn_td_stream*) {}
qvn_td_filter* QVN_TD_CALL qvn_td_filter_create(uint16_t) { return nullptr; }
void QVN_TD_CALL qvn_td_filter_destroy(qvn_td_filter*) {}
int32_t QVN_TD_CALL qvn_td_filter_read(qvn_td_filter*, const uint8_t*, uint64_t, void*, qvn_td_packets_cb) { return QVN_TD_FAILED; }
qvn_td_event_reader* QVN_TD_CALL qvn_td_event_reader_create(void*, qvn_td_event_cb) { return nullptr; }
int32_t QVN_TD_CALL qvn_td_event_reader_read(qvn_td_event_reader*, const uint8_t*, uint64_t) { return QVN_TD_FAILED; }
void QVN_TD_CALL qvn_td_event_reader_destroy(qvn_td_event_reader*) {}
int32_t QVN_TD_CALL qvn_td_services_read(const uint8_t*, uint64_t, void*, qvn_td_services_cb) { return QVN_TD_FAILED; }

} // extern "C"
