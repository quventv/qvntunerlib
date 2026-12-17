#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/present.hpp"
#include "../support/recording_diagnostics.hpp"
#include "application/teletext/lineup_teletext_pids.hpp"
#include "application/teletext/teletext_report_log.hpp"

using namespace qvn;
using namespace qvn::application;
using namespace qvn::application::teletext;

namespace {

/// @brief Serves a line-up it was given.
class FixedLineup final : public LineupSource {
public:
    /// @brief Makes the line-up.
    /// @param services The services.
    explicit FixedLineup(std::vector<NumberedService> services) : services_(std::move(services)) {}

    /// @inheritdoc
    [[nodiscard]] std::vector<NumberedService> services() const override { return services_; }

    /// @inheritdoc
    [[nodiscard]] LineupOrigin origin() const override { return LineupOrigin::scanned; }

private:
    /// @brief The services.
    std::vector<NumberedService> services_;
};

/// @brief Makes a numbered service.
/// @param number The channel number.
/// @param components The streams its programme map lists, or none.
/// @return The service.
NumberedService numbered(std::uint32_t number, std::optional<std::vector<std::shared_ptr<const domain::ServiceComponent>>> components)
{
    ScannedService service{1, 2, domain::ServiceId(static_cast<std::uint16_t>(number)), std::nullopt, "service"};
    service.details.components = std::move(components);
    return NumberedService{std::move(service), number};
}

} // namespace

TEST_CASE("The teletext of a channel is the first teletext stream its programme map lists", "[teletext][lineup]")
{
    using Components = std::vector<std::shared_ptr<const domain::ServiceComponent>>;
    const FixedLineup lineup({
        numbered(7, Components{std::make_shared<const domain::DataComponent>(0x100, 6), std::make_shared<const domain::TeletextComponent>(0x120, "deu", domain::TeletextPurpose::initial, 100),
                               std::make_shared<const domain::TeletextComponent>(0x130, "deu", domain::TeletextPurpose::subtitles, 777)}),
        numbered(8, Components{}),
        numbered(9, std::nullopt),
        numbered(10, Components{std::make_shared<const domain::DataComponent>(0x100, 6)}),
    });
    const LineupTeletextPids pids(lineup);

    CHECK(qvn::testing::present(pids.pid_of(7)) == 0x120U);
    CHECK_FALSE(pids.pid_of(8).has_value());
    CHECK_FALSE(pids.pid_of(9).has_value());
    CHECK_FALSE(pids.pid_of(10).has_value());
    CHECK_FALSE(pids.pid_of(11).has_value());
    CHECK_FALSE(pids.pid_of(0).has_value());
    CHECK(pids.lists(7));
    CHECK(pids.lists(8));
    CHECK(pids.lists(9));
    CHECK(pids.lists(10));
    CHECK_FALSE(pids.lists(11));
    CHECK_FALSE(pids.lists(0));
}

TEST_CASE("A channel is described when the line-up holds its components, however few, and not when it holds none or lacks the channel", "[teletext][lineup]")
{
    using Components = std::vector<std::shared_ptr<const domain::ServiceComponent>>;
    const FixedLineup lineup({
        numbered(7, Components{std::make_shared<const domain::DataComponent>(0x100, 6)}),
        numbered(8, Components{}),
        numbered(9, std::nullopt),
    });
    const LineupTeletextPids pids(lineup);

    CHECK(pids.described(7));
    CHECK(pids.described(8));
    CHECK_FALSE(pids.described(9));
    CHECK_FALSE(pids.described(11));
}

TEST_CASE("An empty line-up has the teletext of no channel", "[teletext][lineup]")
{
    const FixedLineup lineup({});

    CHECK_FALSE(LineupTeletextPids(lineup).pid_of(1).has_value());
    CHECK_FALSE(LineupTeletextPids(lineup).lists(1));
}

TEST_CASE("The report of an ended session is one debug line with what the decoder counted", "[teletext][report]")
{
    qvn::testing::RecordingDiagnostics diagnostics;
    TeletextReportLog log(diagnostics);
    TeletextSessionReport report{12, TeletextSessionEnd::stopped, {}};
    report.stats.read.transport_packets = 40;
    report.stats.read.malformed_transport_packets = 2;
    report.stats.skipped_bytes = 5;

    log.ended(report);

    CHECK(diagnostics.count(DiagnosticLevel::debug, "teletext.report") == 1U);
    CHECK(diagnostics.count(DiagnosticLevel::warning) == 0U);
    const auto text = diagnostics.last_message("teletext.report");
    CHECK(text.find("channel 12") != std::string::npos);
    CHECK(text.find("40 transport packets") != std::string::npos);
    CHECK(text.find("2 malformed") != std::string::npos);
    CHECK(text.find("5 bytes skipped") != std::string::npos);
}