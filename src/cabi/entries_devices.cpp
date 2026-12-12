#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>

#include "cabi/arguments.hpp"
#include "cabi/boundary.hpp"
#include "cabi/hand_over.hpp"
#include "cabi/handles.hpp"
#include "cabi/open_options_reader.hpp"
#include "cabi/publication.hpp"
#include "cabi/records.hpp"
#include "cabi/statuses.hpp"
#include "qvntuner/qvntuner.h"
#include "qvntuner/scan_request.hpp"

using qvn::cabi::Arguments;
using qvn::cabi::Boundary;
using qvn::cabi::HandOver;
using qvn::cabi::Publication;
using qvn::cabi::Records;
using qvn::cabi::Statuses;

namespace {

/// @brief Reads the options a caller opened a stream with, opens it and hands it over.
/// @param session The session whose sink the stream keeps.
/// @param options What the stream is opened with, or null.
/// @param out Receives the stream.
/// @param open Opens the stream from the options of the C++ interface.
/// @return `QVN_STATUS_OK`, the refusal of the options, or the status of the opening.
template <typename Open>
qvn_status open_stream(qvn_session& session, const qvn_open_options* options, qvn_stream** out, Open&& open)
{
    const auto read = qvn::cabi::OpenOptionsReader().read(options);
    if (!read) { return read.error(); }
    auto opened = std::forward<Open>(open)(*read);
    if (!opened) { return Statuses().of(opened.error()); }
    HandOver().give(out, std::make_unique<qvn_stream>(std::move(*opened), session.log));
    return QVN_STATUS_OK;
}

} // namespace

qvn_status qvn_session_devices(const qvn_session* session, qvn_devices** out)
{
    if (!Arguments().all(session, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *out = nullptr;
    return Boundary(session->log.get()).run("device listing", [&]() -> qvn_status {
        auto listed = session->session.devices();
        if (!listed) { return Statuses().of(listed.error()); }
        HandOver().give(out, std::make_unique<qvn_devices>(std::move(*listed)));
        return QVN_STATUS_OK;
    });
}

qvn_status qvn_session_passport(const qvn_session* session, uint64_t ordinal, qvn_text** out)
{
    if (!Arguments().all(session, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *out = nullptr;
    return Boundary(session->log.get()).run("passport read", [&]() -> qvn_status {
        auto document = session->session.passport_document(static_cast<std::size_t>(ordinal));
        if (!document) { return Statuses().of(document.error()); }
        HandOver().give(out, std::make_unique<qvn_text>(std::move(*document)));
        return QVN_STATUS_OK;
    });
}

qvn_status qvn_session_tuners(const qvn_session* session, qvn_tuners** out)
{
    if (!Arguments().all(session, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *out = nullptr;
    return Boundary(session->log.get()).run("tuner listing", [&]() -> qvn_status {
        HandOver().give(out, std::make_unique<qvn_tuners>(session->session.tuners()));
        return QVN_STATUS_OK;
    });
}

qvn_status qvn_session_start_probe(qvn_session* session, const char* carrier, uint64_t* tuner)
{
    if (!Arguments().all(session, carrier)) { return QVN_STATUS_INVALID_ARGUMENT; }
    if (tuner != nullptr) { *tuner = 0; }
    return Boundary(session->log.get()).run("signal probe start", [&]() -> qvn_status {
        const auto spec = qvntuner::CarrierSpec::parse(carrier);
        if (!spec) { return Statuses().of(spec.error()); }
        const auto started = session->session.start_probe(*spec);
        if (!started) { return Statuses().of(started.error()); }
        if (tuner != nullptr) { *tuner = *started; }
        return QVN_STATUS_OK;
    });
}

qvn_status qvn_session_stop_probe(qvn_session* session)
{
    if (!Arguments().all(session)) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary(session->log.get()).run("signal probe stop", [&]() -> qvn_status {
        session->session.stop_probe();
        return QVN_STATUS_OK;
    });
}

qvn_status qvn_session_take_recording(qvn_session* session, uint32_t channel, qvn_lease** out)
{
    if (!Arguments().all(session, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *out = nullptr;
    return Boundary(session->log.get()).run("recording take", [&]() -> qvn_status {
        auto taken = session->session.take_recording(channel);
        if (!taken) { return Statuses().of(taken.error()); }
        HandOver().give(out, std::make_unique<qvn_lease>(std::move(*taken), session->log));
        return QVN_STATUS_OK;
    });
}

qvn_status qvn_session_open_recording(qvn_session* session, const qvn_lease* lease, const qvn_open_options* options, qvn_stream** out)
{
    if (!Arguments().all(session, lease, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *out = nullptr;
    return Boundary(session->log.get()).run("recording opening", [&]() -> qvn_status {
        return open_stream(*session, options, out, [&](const qvntuner::OpenOptions& read) { return session->session.open_recording(lease->lease, read); });
    });
}

qvn_status qvn_lease_get(const qvn_lease* lease, qvn_lease_info* out)
{
    if (!Arguments().all(lease, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Publication().into(out, Records().of(lease->lease));
}

qvn_status qvn_lease_release(qvn_lease* lease)
{
    if (!Arguments().all(lease)) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary(lease->log.get()).run("recording release", [&]() -> qvn_status { return Statuses().of(lease->lease.release()); });
}

void qvn_lease_destroy(qvn_lease* lease)
{
    delete lease;
}

qvn_status qvn_session_recording_leases(const qvn_session* session, qvn_leases** out)
{
    if (!Arguments().all(session, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *out = nullptr;
    return Boundary(session->log.get()).run("recording listing", [&]() -> qvn_status {
        auto listed = session->session.recording_leases();
        if (!listed) { return Statuses().of(listed.error()); }
        HandOver().give(out, std::make_unique<qvn_leases>(std::move(*listed)));
        return QVN_STATUS_OK;
    });
}

qvn_status qvn_session_health(const qvn_session* session, qvn_health* out)
{
    if (!Arguments().all(session, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary(session->log.get()).run("health read", [&]() -> qvn_status { return Publication().into(out, Records().of(session->session.health())); });
}

qvn_status qvn_open_options_init(qvn_open_options* options)
{
    if (!Arguments().all(options)) { return QVN_STATUS_INVALID_ARGUMENT; }
    qvn_open_options initial{};
    initial.struct_size = sizeof(qvn_open_options);
    initial.selector_size = sizeof(qvn_component_selector);
    *options = initial;
    return QVN_STATUS_OK;
}

qvn_status qvn_session_open_channel_ex(qvn_session* session, uint32_t number, const qvn_open_options* options, qvn_stream** out)
{
    if (!Arguments().all(session, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *out = nullptr;
    return Boundary(session->log.get()).run("channel opening", [&]() -> qvn_status {
        return open_stream(*session, options, out, [&](const qvntuner::OpenOptions& read) { return session->session.open_channel(number, read); });
    });
}