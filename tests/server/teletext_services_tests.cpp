#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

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
    /// @brief Takes the services.
    /// @param services The services.
    explicit FixedLineup(std::vector<application::NumberedService> services) : services_(std::move(services)) {}
    /// @inheritdoc
    [[nodiscard]] std::vector<application::NumberedService> services() const override { return services_; }
    /// @inheritdoc
    [[nodiscard]] application::LineupOrigin origin() const override { return application::LineupOrigin::scanned; }

private:
    /// @brief The services.
    std::vector<application::NumberedService> services_;
};

/// @brief Makes a service that carries teletext.
/// @param number The assigned number.
/// @param pid The packet identifier of the teletext.
/// @return The service.
application::NumberedService with_teletext(std::uint32_t number, std::uint16_t pid)
{
    application::ScannedService service{1, 2, domain::ServiceId(static_cast<std::uint16_t>(number)), std::nullopt, "service"};
    service.details.components = std::vector<std::shared_ptr<const domain::ServiceComponent>>{
        std::make_shared<const domain::TeletextComponent>(pid, "deu", domain::TeletextPurpose::initial, 100)};
    return application::NumberedService{std::move(service), number};
}

/// @brief Makes a service that carries no teletext.
/// @param number The assigned number.
/// @return The service.
application::NumberedService without_teletext(std::uint32_t number)
{
    application::ScannedService service{1, 2, domain::ServiceId(static_cast<std::uint16_t>(number)), std::nullopt, "service"};
    service.details.components = std::vector<std::shared_ptr<const domain::ServiceComponent>>{};
    return application::NumberedService{std::move(service), number};
}

/// @brief The table of teletext sessions the session of the library owns, made as the session makes it, over scripted streams.
class TeletextTable final {
public:
    /// @brief Makes the table.
    /// @param streams The streams the sessions open.
    /// @param lineup The line-up the packet identifiers come from.
    TeletextTable(testing::ScriptedStreams& streams, const FixedLineup& lineup)
        : pids_(lineup), sessions_(streams, pids_, steady_, testing::limits(), reports_, diagnostics_) {}

    /// @brief What the services read: the table and a diagnostics port.
    /// @return The parts.
    [[nodiscard]] server::TeletextServices::Parts parts() { return {sessions_, std::make_shared<application::SilentDiagnostics>()}; }

private:
    /// @brief The clock of the sessions.
    application::SystemSteadyClock steady_;
    /// @brief The diagnostics of the table.
    application::SilentDiagnostics diagnostics_;
    /// @brief The packet identifiers of the line-up.
    application::teletext::LineupTeletextPids pids_;
    /// @brief The log of the reports.
    application::teletext::TeletextReportLog reports_{diagnostics_};
    /// @brief The sessions.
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