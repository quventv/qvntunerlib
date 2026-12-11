#include <chrono>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "cabi/arguments.hpp"
#include "cabi/boundary.hpp"
#include "cabi/hand_over.hpp"
#include "cabi/handles.hpp"
#include "cabi/records.hpp"
#include "cabi/statuses.hpp"
#include "cabi/value_codes.hpp"
#include "qvntuner/qvntuner.h"
#include "qvntuner/channel_identity.hpp"
#include "qvntuner/logo.hpp"
#include "qvntuner/scan_request.hpp"

using qvn::cabi::Arguments;
using qvn::cabi::Boundary;
using qvn::cabi::HandOver;
using qvn::cabi::Records;
using qvn::cabi::Statuses;
using qvn::cabi::ValueCodes;

void qvn_session_destroy(qvn_session* session)
{
    delete session;
}

qvn_status qvn_session_lineup_origin(const qvn_session* session, uint32_t* origin)
{
    if (!Arguments().all(session, origin)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *origin = QVN_LINEUP_EMPTY;
    return Boundary(session->log.get()).run("line-up origin read", [&]() -> qvn_status {
        *origin = qvn::cabi::ValueCodes().of(session->session.lineup_origin());
        return QVN_STATUS_OK;
    });
}

qvn_status qvn_session_channels(const qvn_session* session, qvn_channels** out)
{
    if (!Arguments().all(session, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *out = nullptr;
    return Boundary(session->log.get()).run("line-up read", [&]() -> qvn_status {
        auto snapshot = std::make_unique<qvn_channels>();
        snapshot->channels = session->session.channels();
        for (const auto& channel : snapshot->channels) { snapshot->components.push_back(Records().components_of(channel)); }
        HandOver().give(out, std::move(snapshot));
        return QVN_STATUS_OK;
    });
}

qvn_status qvn_session_plans(const qvn_session* session, qvn_strings** out)
{
    if (!Arguments().all(session, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *out = nullptr;
    return Boundary(session->log.get()).run("plan listing", [&]() -> qvn_status {
        HandOver().give(out, std::make_unique<qvn_strings>(session->session.plans()));
        return QVN_STATUS_OK;
    });
}

qvn_status qvn_channel_identity_parse(const char* text, uint32_t* original_network, uint32_t* transport_stream, uint32_t* service)
{
    if (!Arguments().all(text, original_network, transport_stream, service)) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary().run("channel identity", [&]() -> qvn_status {
        const auto parsed = qvntuner::parse_channel_identity(text);
        if (!parsed) { return Statuses().of(parsed.error()); }
        *original_network = parsed->original_network;
        *transport_stream = parsed->transport_stream;
        *service = parsed->service;
        return QVN_STATUS_OK;
    });
}

namespace {

/// @brief Reads the identity a C caller names.
/// @param original_network The network.
/// @param transport_stream The stream.
/// @param service The service.
/// @return The identity, or nothing when a number is above 65535.
std::optional<qvntuner::ChannelIdentity> identity_of(uint32_t original_network, uint32_t transport_stream, uint32_t service) noexcept
{
    constexpr uint32_t most = 0xFFFF;
    if (original_network > most || transport_stream > most || service > most) { return std::nullopt; }
    return qvntuner::ChannelIdentity{static_cast<uint16_t>(original_network), static_cast<uint16_t>(transport_stream), static_cast<uint16_t>(service)};
}

} // namespace

qvn_status qvn_session_find_channel(const qvn_session* session, uint32_t original_network, uint32_t transport_stream, uint32_t service, qvn_channels** out)
{
    if (!Arguments().all(session, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *out = nullptr;
    const auto identity = identity_of(original_network, transport_stream, service);
    if (!identity) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary(session->log.get()).run("channel lookup", [&]() -> qvn_status {
        const auto found = session->session.find_channel(*identity);
        if (!found) { return Statuses().of(found.error()); }
        auto snapshot = std::make_unique<qvn_channels>();
        snapshot->channels.push_back(*found);
        snapshot->components.push_back(Records().components_of(snapshot->channels.front()));
        HandOver().give(out, std::move(snapshot));
        return QVN_STATUS_OK;
    });
}



qvn_status qvn_session_logo_get(const qvn_session* session, uint32_t original_network, uint32_t transport_stream, uint32_t service, qvn_logo** out)
{
    if (!Arguments().all(session, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *out = nullptr;
    const auto identity = identity_of(original_network, transport_stream, service);
    if (!identity) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary(session->log.get()).run("logo reading", [&]() -> qvn_status {
        auto held = session->session.channel_logo(*identity);
        if (!held) { return Statuses().of(held.error()); }
        HandOver().give(out, std::make_unique<qvn_logo>(qvn_logo{std::move(*held)}));
        return QVN_STATUS_OK;
    });
}

qvn_status qvn_session_logo_set(qvn_session* session, uint32_t original_network, uint32_t transport_stream, uint32_t service, const uint8_t* image, uint64_t size, uint32_t* format)
{
    if (!Arguments().all(session)) { return QVN_STATUS_INVALID_ARGUMENT; }
    if (format != nullptr) { *format = 0; }
    const auto identity = identity_of(original_network, transport_stream, service);
    // A null image is an empty one; the archive refuses it as too small, as it refuses any other length it cannot hold.
    if (!identity || (image == nullptr && size != 0)) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary(session->log.get()).run("logo storing", [&]() -> qvn_status {
        // A length no memory could hold is refused before it becomes a span.
        if (size > qvntuner::max_logo_bytes) { return Statuses().of(qvntuner::Error::logo_too_large); }
        const auto stored = session->session.set_channel_logo(*identity, std::span(image, static_cast<std::size_t>(size)));
        if (!stored) { return Statuses().of(stored.error()); }
        if (format != nullptr) { *format = ValueCodes().of(stored->format); }
        return QVN_STATUS_OK;
    });
}

qvn_status qvn_session_logo_remove(qvn_session* session, uint32_t original_network, uint32_t transport_stream, uint32_t service)
{
    if (!Arguments().all(session)) { return QVN_STATUS_INVALID_ARGUMENT; }
    const auto identity = identity_of(original_network, transport_stream, service);
    if (!identity) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary(session->log.get()).run("logo removal", [&]() -> qvn_status { return Statuses().of(session->session.remove_channel_logo(*identity)); });
}

qvn_status qvn_session_plans_info(const qvn_session* session, qvn_plans** out)
{
    if (!Arguments().all(session, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *out = nullptr;
    return Boundary(session->log.get()).run("plan description", [&]() -> qvn_status {
        auto snapshot = std::make_unique<qvn_plans>();
        snapshot->items = session->session.plan_infos();
        HandOver().give(out, std::move(snapshot));
        return QVN_STATUS_OK;
    });
}

qvn_status qvn_session_start_scan(qvn_session* session, const char* plan)
{
    if (!Arguments().all(session)) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary(session->log.get()).run("scan start", [&]() -> qvn_status {
        const std::optional<std::string_view> named = plan == nullptr ? std::nullopt : std::optional<std::string_view>(plan);
        return Statuses().of(session->session.start_scan(named));
    });
}

qvn_status qvn_carrier_parse(const char* text, qvn_text** canonical, uint64_t* frequency_hz)
{
    if (!Arguments().all(text)) { return QVN_STATUS_INVALID_ARGUMENT; }
    if (canonical != nullptr) { *canonical = nullptr; }
    return Boundary().run("carrier check", [&]() -> qvn_status {
        const auto parsed = qvntuner::CarrierSpec::parse(text);
        if (!parsed) { return Statuses().of(parsed.error()); }
        if (frequency_hz != nullptr) { *frequency_hz = parsed->frequency_hz(); }
        if (canonical != nullptr) { HandOver().give(canonical, std::make_unique<qvn_text>(parsed->text())); }
        return QVN_STATUS_OK;
    });
}

qvn_status qvn_session_start_scan_carriers(qvn_session* session, const char* const* carriers, uint64_t count)
{
    if (!Arguments().all(session, carriers)) { return QVN_STATUS_INVALID_ARGUMENT; }
    if (count == 0 || count > qvntuner::ChosenCarriers::most) { return QVN_STATUS_INVALID_CARRIER; }
    return Boundary(session->log.get()).run("scan start", [&]() -> qvn_status {
        std::vector<qvntuner::CarrierSpec> specs;
        for (uint64_t at = 0; at < count; ++at) {
            if (carriers[at] == nullptr) { return QVN_STATUS_INVALID_ARGUMENT; }
            auto parsed = qvntuner::CarrierSpec::parse(carriers[at]);
            if (!parsed) { return Statuses().of(parsed.error()); }
            specs.push_back(std::move(*parsed));
        }
        auto chosen = qvntuner::ChosenCarriers::make(std::move(specs));
        if (!chosen) { return Statuses().of(chosen.error()); }
        return Statuses().of(session->session.start_scan(qvntuner::ScanRequest{std::move(*chosen)}));
    });
}

qvn_status qvn_session_stop_scan(qvn_session* session)
{
    if (!Arguments().all(session)) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary(session->log.get()).run("scan stop", [&]() -> qvn_status {
        session->session.stop_scan();
        return QVN_STATUS_OK;
    });
}

qvn_status qvn_session_scan_status(const qvn_session* session, qvn_scan_report** out)
{
    if (!Arguments().all(session, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *out = nullptr;
    return Boundary(session->log.get()).run("scan status read", [&]() -> qvn_status {
        HandOver().give(out, std::make_unique<qvn_scan_report>(session->session.scan_status()));
        return QVN_STATUS_OK;
    });
}

qvn_status qvn_session_open_channel(qvn_session* session, uint32_t number, qvn_stream** out)
{
    if (!Arguments().all(session, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *out = nullptr;
    return Boundary(session->log.get()).run("channel opening", [&]() -> qvn_status {
        auto opened = session->session.open_channel(number);
        if (!opened) { return Statuses().of(opened.error()); }
        HandOver().give(out, std::make_unique<qvn_stream>(std::move(*opened), session->log));
        return QVN_STATUS_OK;
    });
}

qvn_status qvn_session_open_channel_by_identity(qvn_session* session, uint32_t original_network, uint32_t transport_stream, uint32_t service,
    const qvn_open_options* options, qvn_stream** out)
{
    if (!Arguments().all(session, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *out = nullptr;
    constexpr uint32_t most = 0xFFFF;
    if (original_network > most || transport_stream > most || service > most) { return QVN_STATUS_INVALID_ARGUMENT; }
    uint32_t number = 0;
    const auto looked_up = Boundary(session->log.get()).run("channel lookup", [&]() -> qvn_status {
        const auto found = session->session.find_channel(qvntuner::ChannelIdentity{static_cast<uint16_t>(original_network), static_cast<uint16_t>(transport_stream), static_cast<uint16_t>(service)});
        if (!found) { return Statuses().of(found.error()); }
        number = found->number;
        return QVN_STATUS_OK;
    });
    // The channel may leave the line-up before it opens.
    return looked_up != QVN_STATUS_OK ? looked_up : qvn_session_open_channel_ex(session, number, options, out);
}

qvn_status qvn_session_signal(const qvn_session* session, qvn_signal** out)
{
    if (!Arguments().all(session, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *out = nullptr;
    return Boundary(session->log.get()).run("signal read", [&]() -> qvn_status {
        HandOver().give(out, std::make_unique<qvn_signal>(session->session.signal()));
        return QVN_STATUS_OK;
    });
}