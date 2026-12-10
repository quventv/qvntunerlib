#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <format>

#include "application/silent_diagnostics.hpp"

using qvn::application::DiagnosticLevel;
using qvn::application::SilentDiagnostics;

namespace {

/// @brief A value whose formatting is observable, so a case can tell that a line was never formatted.
struct Probe {
    inline static int formatted = 0;
};

} // namespace

template <>
struct std::formatter<Probe> {
    template <typename ParseContext>
    constexpr auto parse(ParseContext& context)
    {
        return context.begin();
    }

    template <typename Context>
    auto format(const Probe&, Context& context) const -> typename Context::iterator
    {
        ++Probe::formatted;
        return std::format_to(context.out(), "probe");
    }
};

TEST_CASE("The silent port takes no line at any level", "[diagnostics][silent]")
{
    const SilentDiagnostics port;

    for (const auto level : {DiagnosticLevel::trace, DiagnosticLevel::debug, DiagnosticLevel::info, DiagnosticLevel::warning, DiagnosticLevel::error}) {
        CHECK_FALSE(port.enabled(level));
    }
}

TEST_CASE("A line written to the silent port is never formatted and nothing is lost", "[diagnostics][silent]")
{
    SilentDiagnostics port;
    Probe::formatted = 0;

    port.trace("test.site", "A value {}.", Probe{});
    port.debug("test.site", "A value {}.", Probe{});
    port.info("test.site", "A value {}.", Probe{});
    port.warning("test.site", "A value {}.", Probe{});
    port.error("test.site", "A value {}.", Probe{});

    CHECK(Probe::formatted == 0);
    CHECK(port.lost() == 0);
}