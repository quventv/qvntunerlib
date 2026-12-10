#include <memory>
#include <stdexcept>

#include <catch2/catch_test_macros.hpp>

#include "application/silent_diagnostics.hpp"
#include "delivery/service_routes.hpp"
#include "native_api_doubles.hpp"
#include "settable_lineup.hpp"

using namespace qvn;

namespace {

httplib::Request request_for(const char* path)
{
    httplib::Request request;
    request.path = path;
    return request;
}

} // namespace

TEST_CASE("The channel routes need a diagnostics port", "[delivery][routes]")
{
    const qvn::testing::SettableLineup lineup{};

    CHECK_THROWS_AS(delivery::ServiceRoutes(lineup, nullptr), std::invalid_argument);
}

TEST_CASE("The channel routes are logged by one name that carries no number", "[delivery][routes]")
{
    const qvn::testing::SettableLineup lineup{};
    const delivery::ServiceRoutes routes(lineup, std::make_shared<qvn::application::SilentDiagnostics>());

    CHECK(routes.log_route(request_for("/api/v1/channels/7")) == "/api/v1/channels/<number>");
    CHECK(routes.log_route(request_for("/api/v1/channels/anything at all")) == "/api/v1/channels/<number>");
    CHECK_FALSE(routes.log_route(request_for("/api/v1/lineup")).has_value());
    CHECK_FALSE(routes.log_route(request_for("/api/v1/channels")).has_value());
    CHECK_FALSE(routes.log_route(request_for("/api/v1/channels/")).has_value());
    CHECK_FALSE(routes.log_route(request_for("/api/v1/channels/7/teletext")).has_value());
    CHECK_FALSE(routes.log_route(request_for("/api/v1/channels/7/teletext/events")).has_value());
}
