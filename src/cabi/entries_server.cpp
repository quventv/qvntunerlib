#include <memory>
#include <utility>

#include "cabi/arguments.hpp"
#include "cabi/boundary.hpp"
#include "cabi/hand_over.hpp"
#include "cabi/handles.hpp"
#include "cabi/server_options_reader.hpp"
#include "cabi/statuses.hpp"
#include "qvntuner/qvntuner.h"

using qvn::cabi::Arguments;
using qvn::cabi::Boundary;
using qvn::cabi::HandOver;
using qvn::cabi::ServerOptionsReader;
using qvn::cabi::Statuses;

qvn_status qvn_server_options_init(qvn_server_options* options)
{
    if (!Arguments().all(options)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *options = ServerOptionsReader().defaults();
    return QVN_STATUS_OK;
}

qvn_status qvn_server_start(qvn_session* session, const qvn_server_options* options, qvn_server** out)
{
    if (!Arguments().all(session, options, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *out = nullptr;
    return Boundary(session->log.get()).run("server start", [&]() -> qvn_status {
        const auto read = ServerOptionsReader().read(*options);
        if (!read) { return read.error(); }
        auto started = qvntuner::Server::start(session->session, *read);
        if (!started) { return Statuses().of(started.error()); }
        HandOver().give(out, std::make_unique<qvn_server>(std::move(*started), session->log));
        return QVN_STATUS_OK;
    });
}

qvn_status qvn_server_ports(const qvn_server* server, uint32_t* port, uint32_t* api_port)
{
    if (!Arguments().all(server)) { return QVN_STATUS_INVALID_ARGUMENT; }
    if (port != nullptr) { *port = server->server.port(); }
    if (api_port != nullptr) { *api_port = server->server.api_port(); }
    return QVN_STATUS_OK;
}

void qvn_server_stop(qvn_server* server)
{
    delete server;
}