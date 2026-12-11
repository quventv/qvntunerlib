#include <chrono>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>

#include "cabi/arguments.hpp"
#include "cabi/boundary.hpp"
#include "cabi/hand_over.hpp"
#include "cabi/handles.hpp"
#include "cabi/records.hpp"
#include "cabi/statuses.hpp"
#include "cabi/value_codes.hpp"
#include "qvntuner/qvntuner.h"

using qvn::cabi::Arguments;
using qvn::cabi::Boundary;
using qvn::cabi::HandOver;
using qvn::cabi::Records;
using qvn::cabi::Statuses;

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

qvn_status qvn_session_signal(const qvn_session* session, qvn_signal** out)
{
    if (!Arguments().all(session, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *out = nullptr;
    return Boundary(session->log.get()).run("signal read", [&]() -> qvn_status {
        HandOver().give(out, std::make_unique<qvn_signal>(session->session.signal()));
        return QVN_STATUS_OK;
    });
}