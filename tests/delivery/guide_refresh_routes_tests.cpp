#include <atomic>
#include <memory>
#include <stdexcept>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "../support/precondition_trap.hpp"
#include "application/silent_diagnostics.hpp"
#include "delivery/guide_refresh_routes.hpp"
#include "delivery/native_api_frontend.hpp"
#include "native_api_doubles.hpp"
#include "memory_logos.hpp"
#include "settable_lineup.hpp"

using namespace qvn;
using application::GuideRefreshOutcome;
using application::GuideRefreshStartError;

namespace {

constexpr const char* secret = "0123456789abcdef";

/// @brief Answers as a case sets it and counts what was asked.
class ScriptedRefresh final : public application::GuideRefreshControl {
public:
    std::expected<void, GuideRefreshStartError> start() override
    {
        ++starts;
        if (refusal) { return std::unexpected(*refusal); }
        return {};
    }
    void request_stop() noexcept override { ++stops; }
    [[nodiscard]] application::GuideRefreshStatus status() const override { return current; }

    std::atomic<unsigned> starts{0};
    std::atomic<unsigned> stops{0};
    std::optional<GuideRefreshStartError> refusal;
    application::GuideRefreshStatus current;
};

struct Served {
    explicit Served(std::string token = secret)
        : signal(1), api(guide, lineup, logos, scans, recordings, std::move(token), signal, devices, std::make_shared<qvn::application::SilentDiagnostics>(),
              delivery::NativeApiFrontend::default_signal_pace, {},
              delivery::NativeApiFrontend::RouteGroups{std::make_shared<delivery::GuideRefreshRoutes>(refresh, std::make_shared<qvn::application::SilentDiagnostics>())})
    {
        port = api.start("127.0.0.1", 0).value();
    }

    httplib::Result post(const std::string& sent = std::string("Bearer ") + secret)
    {
        return httplib::Client("127.0.0.1", port).Post("/api/v1/guide/refresh", httplib::Headers{{"Authorization", sent}}, "", "application/json");
    }
    httplib::Result remove(const std::string& sent = std::string("Bearer ") + secret)
    {
        return httplib::Client("127.0.0.1", port).Delete("/api/v1/guide/refresh", httplib::Headers{{"Authorization", sent}});
    }
    httplib::Result get() { return httplib::Client("127.0.0.1", port).Get("/api/v1/guide/refresh"); }

    ScriptedRefresh refresh;
    testing::SettableGuide guide;
    qvn::application::LogoArchive logos = qvn::testing::memory_logos();
    testing::SettableLineup lineup;
    testing::ScriptedScans scans;
    application::SignalBoard signal;
    testing::SettableDevices devices;
    application::DisabledRecordingLeases recordings;
    delivery::NativeApiFrontend api;
    std::uint16_t port = 0;
};

} // namespace

TEST_CASE("The refresh status is public and says where the refresh stands", "[delivery][guide][refresh]")
{
    Served served("");
    served.refresh.current = {.running = true, .total = 5, .visited = 2, .skipped = 1, .events = 340, .outcome = GuideRefreshOutcome::interrupted,
        .start_refusal = GuideRefreshStartError::already_running};

    const auto idle = Served().get();
    const auto described = served.get();

    REQUIRE(idle);
    CHECK(idle->status == 200);
    CHECK(idle->body == R"({"running":false,"total":0,"visited":0,"skipped":0,"events":0,"outcome":"none","refusal":null})");
    REQUIRE(described);
    CHECK(described->body == R"({"running":true,"total":5,"visited":2,"skipped":1,"events":340,"outcome":"interrupted","refusal":"guide.refresh_running"})");
}

TEST_CASE("A refresh starts with the token and answers 202 with its status", "[delivery][guide][refresh]")
{
    Served served;

    const auto started = served.post();

    REQUIRE(started);
    CHECK(started->status == 202);
    CHECK(started->body == R"({"running":false,"total":0,"visited":0,"skipped":0,"events":0,"outcome":"none","refusal":null})");
    CHECK(served.refresh.starts == 1);
}

TEST_CASE("A request that changes the refresh is refused without the token, and without any configured", "[delivery][guide][refresh]")
{
    Served served;
    Served disabled("");

    const auto wrong = served.post("Bearer 0123456789abcdeX");
    const auto none = served.remove("Basic abc");
    const auto closed = disabled.post();
    const auto closed_stop = disabled.remove();

    REQUIRE(wrong);
    CHECK(wrong->status == 401);
    CHECK(wrong->body == R"({"code":"token.invalid"})");
    REQUIRE(none);
    CHECK(none->status == 401);
    REQUIRE(closed);
    CHECK(closed->status == 403);
    CHECK(closed->body == R"({"code":"guide.refresh_disabled"})");
    REQUIRE(closed_stop);
    CHECK(closed_stop->status == 403);
    CHECK(served.refresh.starts == 0);
    CHECK(served.refresh.stops == 0);
    CHECK(disabled.refresh.starts == 0);
    CHECK(disabled.refresh.stops == 0);
}

TEST_CASE("A refused start names its reason and keeps the status the right code", "[delivery][guide][refresh]")
{
    struct Row {
        GuideRefreshStartError error;
        int status;
        const char* body;
    };
    for (const auto& row : {Row{GuideRefreshStartError::already_running, 409, R"({"code":"guide.refresh_running"})"},
             Row{GuideRefreshStartError::empty_lineup, 409, R"({"code":"guide.refresh_empty_lineup"})"},
             Row{GuideRefreshStartError::worker_unavailable, 503, R"({"code":"guide.refresh_worker_unavailable"})"}}) {
        Served served;
        served.refresh.refusal = row.error;

        const auto refused = served.post();

        REQUIRE(refused);
        CHECK(refused->status == row.status);
        CHECK(refused->body == row.body);
    }
}

TEST_CASE("A stop request with the token answers 204, including when nothing runs", "[delivery][guide][refresh]")
{
    Served served;

    const auto stopped = served.remove();

    REQUIRE(stopped);
    CHECK(stopped->status == 204);
    CHECK(served.refresh.stops == 1);
}

TEST_CASE("The refresh routes refuse a missing diagnostics port as a violated precondition", "[delivery][guide][refresh][precondition]")
{
    const qvn::testing::PreconditionTrap trap;
    ScriptedRefresh refresh;

    CHECK_THROWS_AS(delivery::GuideRefreshRoutes(refresh, nullptr), qvn::testing::PreconditionViolation);
}

TEST_CASE("The refresh routes are logged by one name", "[delivery][guide][refresh]")
{
    ScriptedRefresh refresh;
    const delivery::GuideRefreshRoutes routes(refresh, std::make_shared<qvn::application::SilentDiagnostics>());
    httplib::Request on;
    on.path = "/api/v1/guide/refresh";
    httplib::Request other;
    other.path = "/api/v1/guide/now";

    CHECK(routes.log_route(on) == "/api/v1/guide/refresh");
    CHECK_FALSE(routes.log_route(other).has_value());
}
