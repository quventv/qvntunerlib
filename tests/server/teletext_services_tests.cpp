#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../support/discard.hpp"
#include "../support/precondition_trap.hpp"
#include "application/silent_diagnostics.hpp"
#include "application/steady_clock.hpp"
#include "application/teletext/lineup_teletext_pids.hpp"
#include "application/teletext/teletext_report_log.hpp"
#include "application/teletext/teletext_sessions.hpp"
#include "application/teletext_session_fakes.hpp"
#include "delivery/native_api_doubles.hpp"
#include "delivery/served_routes.hpp"
#include "domain/service_component.hpp"
#include "server/teletext_services.hpp"

using namespace qvn;

namespace {

/// @brief Serves a line-up it was given.
class FixedLineup final : public application::LineupSource {
public:
    explicit FixedLineup(std::vector<application::NumberedService> services) : services_(std::move(services)) {}
    [[nodiscard]] std::vector<application::NumberedService> services() const override { return services_; }
    [[nodiscard]] application::LineupOrigin origin() const override { return application::LineupOrigin::scanned; }

private:
    std::vector<application::NumberedService> services_;
};

application::NumberedService with_teletext(std::uint32_t number, std::uint16_t pid)
{
    application::ScannedService service{1, 2, domain::ServiceId(static_cast<std::uint16_t>(number)), std::nullopt, "service"};
    service.details.components = std::vector<std::shared_ptr<const domain::ServiceComponent>>{
        std::make_shared<const domain::TeletextComponent>(pid, "deu", domain::TeletextPurpose::initial, 100)};
    return application::NumberedService{std::move(service), number};
}

application::NumberedService without_teletext(std::uint32_t number)
{
    application::ScannedService service{1, 2, domain::ServiceId(static_cast<std::uint16_t>(number)), std::nullopt, "service"};
    service.details.components = std::vector<std::shared_ptr<const domain::ServiceComponent>>{};
    return application::NumberedService{std::move(service), number};
}

/// @brief The table of teletext sessions the session of the library owns, made as the session makes it, over scripted streams.
class TeletextTable final {
public:
    TeletextTable(testing::ScriptedStreams& streams, const FixedLineup& lineup)
        : pids_(lineup), sessions_(streams, pids_, steady_, testing::limits(), reports_, diagnostics_) {}

    /// @brief What the services read: the table and a diagnostics port.
    [[nodiscard]] server::TeletextServices::Parts parts() { return {sessions_, std::make_shared<application::SilentDiagnostics>()}; }

private:
    application::SystemSteadyClock steady_;
    application::SilentDiagnostics diagnostics_;
    application::teletext::LineupTeletextPids pids_;
    application::teletext::TeletextReportLog reports_{diagnostics_};
    application::teletext::TeletextSessions sessions_;
};

} // namespace

TEST_CASE("The teletext services serve the channels of the line-up that carry teletext", "[server][teletext]")
{
    testing::ScriptedStreams streams;
    const FixedLineup lineup({with_teletext(7, testing::teletext_pid), without_teletext(8)});
    TeletextTable table(streams, lineup);
    server::TeletextServices services(table.parts());
    const auto groups = services.routes();
    REQUIRE(groups.size() == 1U);
    testing::Served served(*groups.front());

    const auto carried = served.get("/api/v1/channels/7/teletext");
    const auto bare = served.get("/api/v1/channels/8/teletext");
    const auto unknown = served.get("/api/v1/channels/9/teletext");
    const auto invalid = served.get("/api/v1/channels/abc/teletext");

    REQUIRE(carried);
    CHECK(carried->status == 200);
    REQUIRE(bare);
    CHECK(bare->status == 404);
    CHECK(bare->body == R"({"code":"teletext.absent"})");
    REQUIRE(unknown);
    CHECK(unknown->status == 404);
    REQUIRE(invalid);
    CHECK(invalid->status == 400);
    CHECK(invalid->body == R"({"code":"channel.invalid"})");
    CHECK(streams.opens == 1);
}

TEST_CASE("The routes of the teletext services are made once", "[server][teletext]")
{
    const qvn::testing::PreconditionTrap trap;
    testing::ScriptedStreams streams;
    const FixedLineup lineup({});
    TeletextTable table(streams, lineup);
    server::TeletextServices services(table.parts());

    const auto first = services.routes();

    CHECK(first.size() == 1U);
    CHECK_THROWS_AS(qvn::testing::discard(services.routes()), qvn::testing::PreconditionViolation);
}

TEST_CASE("The teletext services need a diagnostics port", "[server][teletext]")
{
    const qvn::testing::PreconditionTrap trap;
    testing::ScriptedStreams streams;
    const FixedLineup lineup({});
    TeletextTable table(streams, lineup);
    auto no_port = table.parts();
    no_port.diagnostics = nullptr;

    CHECK_THROWS_AS(server::TeletextServices(no_port), qvn::testing::PreconditionViolation);
}