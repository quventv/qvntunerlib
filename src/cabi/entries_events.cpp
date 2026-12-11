#include <cstring>
#include <memory>
#include <utility>

#include "cabi/arguments.hpp"
#include "cabi/boundary.hpp"
#include "cabi/callback_sink.hpp"
#include "cabi/first_version.hpp"
#include "cabi/hand_over.hpp"
#include "cabi/handles.hpp"
#include "cabi/statuses.hpp"
#include "qvntuner/qvntuner.h"

using qvn::cabi::Arguments;
using qvn::cabi::Boundary;
using qvn::cabi::CallbackSink;
using qvn::cabi::HandOver;
using qvn::cabi::Statuses;

qvn_status qvn_session_subscribe(qvn_session* session, const qvn_event_callbacks* callbacks, qvn_subscription** out)
{
    if (!Arguments().all(session, callbacks, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *out = nullptr;
    if (callbacks->struct_size < qvn::cabi::FirstVersion<qvn_event_callbacks>::size) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary(session->log.get()).run("events subscription", [&]() -> qvn_status {
        auto sink = std::make_shared<CallbackSink>(*callbacks);
        auto connected = session->session.subscribe(sink, sink->kinds());
        if (!connected) { return Statuses().of(connected.error()); }
        HandOver().give(out, std::make_unique<qvn_subscription>(std::move(sink), std::move(*connected), session->log));
        return QVN_STATUS_OK;
    });
}

void qvn_subscription_destroy(qvn_subscription* subscription)
{
    delete subscription;
}