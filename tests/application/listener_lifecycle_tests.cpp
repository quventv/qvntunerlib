#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/precondition_trap.hpp"
#include "application/listener_lifecycle.hpp"
#include "recording_diagnostics.hpp"

using namespace qvn;
using application::DiagnosticLevel;
using application::FrontendError;

namespace {

/// @brief Binds as the case says and counts what the lifecycle asked of it.
class ScriptedListener final : public application::ListenerLifecycle {
public:
    /// @brief Binds a port as the case says.
    using Bind = std::function<std::expected<std::uint16_t, FrontendError>(const std::string&, std::uint16_t)>;

    /// @brief Makes the listener.
    /// @param diagnostics The port the lifecycle writes to.
    /// @param bind What a bind answers.
    ScriptedListener(std::shared_ptr<application::Diagnostics> diagnostics, Bind bind)
        : ListenerLifecycle(std::move(diagnostics)), bind_(std::move(bind)) {}

    /// @brief Counts the binds the lifecycle asked for.
    /// @return The count.
    [[nodiscard]] unsigned binds() const noexcept { return binds_; }

    /// @brief Counts the shutdowns the lifecycle asked for.
    /// @return The count.
    [[nodiscard]] unsigned shutdowns() const noexcept { return shutdowns_; }

protected:
    /// @inheritdoc
    [[nodiscard]] std::string_view name() const override { return "probe"; }

private:
    /// @inheritdoc
    [[nodiscard]] std::expected<std::uint16_t, FrontendError> bind(const std::string& host, std::uint16_t port) override
    {
        ++binds_;
        return bind_(host, port);
    }

    /// @inheritdoc
    void shutdown() override { ++shutdowns_; }

    /// @brief What a bind answers.
    Bind bind_;
    /// @brief The binds asked for.
    unsigned binds_ = 0;
    /// @brief The shutdowns asked for.
    unsigned shutdowns_ = 0;
};

/// @brief Answers with the port of each start in turn, or refuses where the script holds none.
/// @param script The answers, in order.
/// @return The function that binds.
ScriptedListener::Bind answers(std::vector<std::expected<std::uint16_t, FrontendError>> script)
{
    return [script = std::move(script), next = std::size_t{0}](const std::string&, std::uint16_t) mutable {
        return next < script.size() ? script[next++] : std::expected<std::uint16_t, FrontendError>(std::unexpected(FrontendError::bind_failed));
    };
}

} // namespace

TEST_CASE("A listener that is refused its port names that port, stays stopped and binds again on the next start", "[application][listener]")
{
    const auto diagnostics = std::make_shared<testing::RecordingDiagnostics>();
    ScriptedListener listener(diagnostics, answers({std::unexpected(FrontendError::bind_failed), std::uint16_t{9000}}));

    const auto refused = listener.start("127.0.0.1", 8554);
    listener.stop();
    const auto started = listener.start("127.0.0.1", 8554);

    REQUIRE_FALSE(refused);
    CHECK(refused.error() == FrontendError::bind_failed);
    CHECK(diagnostics->count(DiagnosticLevel::error, "frontend.port_unavailable") == 1);
    CHECK(diagnostics->last_message("frontend.port_unavailable") == "The probe frontend could not bind its requested port 8554.");
    CHECK(diagnostics->count(DiagnosticLevel::info, "frontend.stopped") == 0);
    REQUIRE(started);
    CHECK(*started == 9000);
    CHECK(listener.binds() == 2);
    CHECK(listener.shutdowns() == 0);
    CHECK(diagnostics->last_message("frontend.serving") == "The probe frontend serves on port 9000.");
}

TEST_CASE("A bind that throws leaves the listener stopped, so stop closes nothing and the next start binds again", "[application][listener]")
{
    const auto diagnostics = std::make_shared<testing::RecordingDiagnostics>();
    bool fail = true;
    ScriptedListener listener(diagnostics, [&fail](const std::string&, std::uint16_t) -> std::expected<std::uint16_t, FrontendError> {
        if (fail) { throw std::runtime_error("transport"); }
        return std::uint16_t{7000};
    });

    CHECK_THROWS_AS(static_cast<void>(listener.start("127.0.0.1", 0)), std::runtime_error);
    listener.stop();
    fail = false;
    const auto started = listener.start("127.0.0.1", 0);

    CHECK(listener.shutdowns() == 0);
    CHECK(diagnostics->count(DiagnosticLevel::info, "frontend.serving") == 1);
    CHECK(diagnostics->count(DiagnosticLevel::info, "frontend.stopped") == 0);
    REQUIRE(started);
    CHECK(*started == 7000);
    CHECK(listener.binds() == 2);
}

TEST_CASE("A second start is refused without binding, and stop closes once however often it is asked", "[application][listener]")
{
    const auto diagnostics = std::make_shared<testing::RecordingDiagnostics>();
    ScriptedListener listener(diagnostics, answers({std::uint16_t{5000}, std::uint16_t{5001}}));

    REQUIRE(listener.start("127.0.0.1", 0));
    const auto again = listener.start("127.0.0.1", 0);
    listener.stop();
    listener.stop();
    const auto restarted = listener.start("127.0.0.1", 0);

    REQUIRE_FALSE(again);
    CHECK(again.error() == FrontendError::already_started);
    CHECK(diagnostics->count(DiagnosticLevel::warning, "frontend.start_refused") == 1);
    CHECK(diagnostics->last_message("frontend.start_refused") == "The probe frontend was asked to start while serving.");
    CHECK(listener.shutdowns() == 1);
    CHECK(diagnostics->count(DiagnosticLevel::info, "frontend.stopped") == 1);
    CHECK(diagnostics->last_message("frontend.stopped") == "The probe frontend stopped.");
    REQUIRE(restarted);
    CHECK(*restarted == 5001);
    CHECK(listener.binds() == 2);
}

TEST_CASE("A listener needs a diagnostics port, and each refusal keeps its stable code", "[application][listener]")
{
    const qvn::testing::PreconditionTrap trap;
    CHECK_THROWS_AS(ScriptedListener(nullptr, answers({})), qvn::testing::PreconditionViolation);
    CHECK(application::code_of(FrontendError::bind_failed) == "frontend.bind_failed");
    CHECK(application::code_of(FrontendError::already_started) == "frontend.already_started");
    CHECK(application::code_of(static_cast<FrontendError>(7)) == "frontend.unknown");
}
