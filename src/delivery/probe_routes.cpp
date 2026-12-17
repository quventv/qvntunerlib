#include "delivery/probe_routes.hpp"

#include <format>
#include <string>
#include <utility>

#include <nlohmann/json.hpp>

#include "application/carrier_grammar.hpp"
#include "delivery/json_reply.hpp"
#include "domain/contract.hpp"

namespace qvn::delivery {

namespace {

/// @brief The path of the probe, for both verbs.
constexpr std::string_view probe_path = "/api/v1/signal/probe";

/// @brief Reads the text carrier of a body.
/// @param body The body of the request.
/// @return The text, or nothing when the body is no object with a text `carrier`.
[[nodiscard]] std::optional<std::string> carrier_of(const std::string& body)
{
    const auto parsed = nlohmann::json::parse(body, nullptr, false);
    if (!parsed.is_object()) { return std::nullopt; }
    const auto found = parsed.find("carrier");
    if (found == parsed.end() || !found->is_string()) { return std::nullopt; }
    return found->get<std::string>();
}

} // namespace

ProbeRoutes::ProbeRoutes(application::ProbeControl& probe, std::shared_ptr<application::Diagnostics> diagnostics)
    : probe_(probe), diagnostics_(std::move(diagnostics))
{
    QVN_EXPECTS(diagnostics_ != nullptr);
}

void ProbeRoutes::mount(httplib::Server& server, const BearerToken& token)
{
    server.Post(std::string(probe_path), [this, &token](const httplib::Request& request, httplib::Response& response) { start(request, response, token); });
    server.Delete(std::string(probe_path), [this, &token](const httplib::Request& request, httplib::Response& response) { stop(request, response, token); });
}

std::optional<std::string_view> ProbeRoutes::log_route(const httplib::Request& request) const
{
    return request.path == probe_path ? std::optional<std::string_view>(probe_path) : std::nullopt;
}

void ProbeRoutes::start(const httplib::Request& request, httplib::Response& response, const BearerToken& token) const
{
    if (!TokenGate(token).admits(request, response, "probe.disabled")) {
        diagnostics_->warning("probe.unauthorized", "A request to start the probe without the token was refused.");
        return;
    }
    const JsonReply reply(response);
    reply.uncached();
    const auto text = carrier_of(request.body);
    if (!text) {
        diagnostics_->debug("probe.invalid", "A request to start the probe held no carrier text.");
        reply.refuse(httplib::StatusCode::BadRequest_400, "probe.invalid");
        return;
    }
    const auto carrier = application::CarrierGrammar::parse(*text);
    if (!carrier) {
        diagnostics_->debug("probe.carrier", "A request to start the probe held a carrier outside the grammar: {}.", application::code_of(carrier.error()));
        reply.refuse(httplib::StatusCode::BadRequest_400, "scan.invalid_carrier");
        return;
    }
    const auto started = probe_.start(carrier->multiplex());
    if (!started) {
        switch (started.error()) {
        case application::ProbeRefusal::tuner_busy: reply.refuse(httplib::StatusCode::Conflict_409, "tuner.busy"); return;
        case application::ProbeRefusal::thread_unavailable: reply.refuse(httplib::StatusCode::ServiceUnavailable_503, "tuner.failed"); return;
        }
        std::unreachable();
    }
    response.status = httplib::StatusCode::Accepted_202;
    reply.document(std::format(R"({{"tuner":{}}})", *started));
}

void ProbeRoutes::stop(const httplib::Request& request, httplib::Response& response, const BearerToken& token) const
{
    if (!TokenGate(token).admits(request, response, "probe.disabled")) {
        diagnostics_->warning("probe.unauthorized", "A request to stop the probe without the token was refused.");
        return;
    }
    probe_.stop();
    response.status = httplib::StatusCode::NoContent_204;
}

} // namespace qvn::delivery
