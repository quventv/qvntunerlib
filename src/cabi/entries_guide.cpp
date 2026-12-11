#include <chrono>
#include <memory>
#include <utility>

#include "cabi/arguments.hpp"
#include "cabi/boundary.hpp"
#include "cabi/hand_over.hpp"
#include "cabi/handles.hpp"
#include "cabi/publication.hpp"
#include "cabi/records.hpp"
#include "cabi/statuses.hpp"
#include "qvntuner/qvntuner.h"

using qvn::cabi::Arguments;
using qvn::cabi::Boundary;
using qvn::cabi::HandOver;
using qvn::cabi::Publication;
using qvn::cabi::Records;
using qvn::cabi::Statuses;

qvn_status qvn_session_guide_xmltv(const qvn_session* session, qvn_text** out)
{
    if (!Arguments().all(session, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *out = nullptr;
    return Boundary(session->log.get()).run("guide writing", [&]() -> qvn_status {
        auto document = session->session.guide_xmltv();
        if (!document) { return Statuses().of(document.error()); }
        HandOver().give(out, std::make_unique<qvn_text>(std::move(*document)));
        return QVN_STATUS_OK;
    });
}

qvn_status qvn_session_guide_now(const qvn_session* session, qvn_guide** out)
{
    if (!Arguments().all(session, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *out = nullptr;
    return Boundary(session->log.get()).run("guide reading", [&]() -> qvn_status {
        auto entries = session->session.guide_now();
        if (!entries) { return Statuses().of(entries.error()); }
        HandOver().give(out, std::make_unique<qvn_guide>(std::move(*entries)));
        return QVN_STATUS_OK;
    });
}

qvn_status qvn_session_guide_window(const qvn_session* session, uint32_t channel, int64_t from, int64_t to, qvn_guide_events** out)
{
    if (!Arguments().all(session, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *out = nullptr;
    return Boundary(session->log.get()).run("guide window reading", [&]() -> qvn_status {
        const auto events = session->session.guide_window(channel, std::chrono::sys_seconds(std::chrono::seconds(from)), std::chrono::sys_seconds(std::chrono::seconds(to)));
        if (!events) { return Statuses().of(events.error()); }
        HandOver().give(out, std::make_unique<qvn_guide_events>(std::move(*events)));
        return QVN_STATUS_OK;
    });
}

qvn_status qvn_session_clock_check(const qvn_session* session, qvn_clock_comparison* out)
{
    if (!Arguments().all(session, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary(session->log.get()).run("clock comparison", [&]() -> qvn_status {
        return Publication().into(out, Records().of(session->session.clock_check()));
    });
}

qvn_status qvn_session_start_guide_refresh(qvn_session* session)
{
    if (!Arguments().all(session)) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary(session->log.get()).run("guide refresh start", [&]() -> qvn_status {
        return Statuses().of(session->session.start_guide_refresh());
    });
}

qvn_status qvn_session_stop_guide_refresh(qvn_session* session)
{
    if (!Arguments().all(session)) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary(session->log.get()).run("guide refresh stop", [&]() -> qvn_status {
        session->session.stop_guide_refresh();
        return QVN_STATUS_OK;
    });
}

qvn_status qvn_session_guide_refresh_status(const qvn_session* session, qvn_guide_refresh_status* out)
{
    if (!Arguments().all(session, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary(session->log.get()).run("guide refresh status read", [&]() -> qvn_status {
        return Publication().into(out, Records().of(session->session.guide_refresh_status()));
    });
}