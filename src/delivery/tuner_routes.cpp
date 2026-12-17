#include "delivery/tuner_routes.hpp"

#include <cstdint>
#include <format>
#include <string>
#include <utility>

#include "delivery/json_reply.hpp"
#include "delivery/json_text.hpp"
#include "domain/contract.hpp"

namespace qvn::delivery {

namespace {

/// @brief The path of the usage of the tuners.
constexpr std::string_view tuners_path = "/api/v1/tuners";

/// @brief Gets the name of what holds a tuner, as the document writes it.
/// @param use What holds the tuner.
/// @return The name.
[[nodiscard]] constexpr std::string_view code_of(application::TunerUseKind use) noexcept
{
    using Kind = application::TunerUseKind;
    switch (use) {
    case Kind::free: return "free";
    case Kind::viewing: return "viewing";
    case Kind::recording: return "recording";
    case Kind::scanning: return "scanning";
    case Kind::refreshing: return "refreshing";
    case Kind::probing: return "probing";
    }
    std::unreachable();
}

} // namespace

TunerRoutes::TunerRoutes(const application::TunerUsageSource& usage, std::shared_ptr<application::Diagnostics> diagnostics)
    : usage_(usage), diagnostics_(std::move(diagnostics))
{
    QVN_EXPECTS(diagnostics_ != nullptr);
}

void TunerRoutes::mount(httplib::Server& server, const BearerToken& token)
{
    server.Get(std::string(tuners_path), [this, &token](const httplib::Request& request, httplib::Response& response) { serve(request, response, token); });
}

std::optional<std::string_view> TunerRoutes::log_route(const httplib::Request& request) const
{
    return request.path == tuners_path ? std::optional<std::string_view>(tuners_path) : std::nullopt;
}

void TunerRoutes::serve(const httplib::Request& request, httplib::Response& response, const BearerToken& token) const
{
    if (!TokenGate(token).admits(request, response, "tuners.disabled")) {
        diagnostics_->warning("tuners.unauthorized", "A request for the tuners without the token was refused.");
        return;
    }
    JsonReply(response).uncached();
    JsonArray document;
    for (const application::TunerUsage& tuner : usage_.read()) {
        document.add(std::format(R"({{"index":{},"device":{},"state":"{}","channel":{},"viewers":{},"leases":{},"bytes":{},"continuityErrors":{},"flaggedPackets":{}}})", tuner.index,
            JsonText().number(tuner.device.transform([](std::size_t each) { return static_cast<std::int64_t>(each); })), code_of(tuner.use),
            JsonText().number(tuner.channel), tuner.viewers,
            tuner.leases, tuner.counts.bytes, tuner.counts.continuity_errors, tuner.counts.flagged_packets));
    }
    diagnostics_->trace("tuners.served", "The usage of the tuners was served.");
    JsonReply(response).document(std::move(document).close());
}

} // namespace qvn::delivery
