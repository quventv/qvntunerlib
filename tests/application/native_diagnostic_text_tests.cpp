#include <cstddef>
#include <cstdint>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "adapters/native_diagnostic_text.hpp"

using qvn::adapters::NativeDiagnosticText;

TEST_CASE("A device that is asked for a system it does not receive is named as such, not as a foreign diagnostic", "[adapters][diagnostic]")
{
    CHECK(NativeDiagnosticText().safe("tuner.unsupported_system") == "tuner.unsupported_system");
}

TEST_CASE("A text the bridge may not pass is replaced by a fixed code", "[adapters][diagnostic]")
{
    CHECK(NativeDiagnosticText().safe("DVB-C tuner cannot tune DVB-T at C:\\Users\\someone") == "bridge.foreign_diagnostic");
    CHECK(NativeDiagnosticText().safe("") == "bridge.foreign_diagnostic");
}

TEST_CASE("A known code is kept when the receiver adds what it said, which is dropped", "[adapters][diagnostic]")
{
    CHECK(NativeDiagnosticText().safe("tuner.no_signal: no input DVB signal after 8 seconds") == "tuner.no_signal");
    CHECK(NativeDiagnosticText().safe("tuner.gone: unknown tuner \"C:\\Users\\someone\"") == "tuner.gone");
    CHECK(NativeDiagnosticText().safe("tuner.failed: ") == "tuner.failed");
    CHECK(NativeDiagnosticText().safe("rtsp refused: tuner.no_signal") == "bridge.foreign_diagnostic");
    CHECK(NativeDiagnosticText().safe("tuner.no_signalling: x") == "bridge.foreign_diagnostic");
    CHECK(NativeDiagnosticText().safe(": tuner.busy") == "bridge.foreign_diagnostic");
}

TEST_CASE("A diagnostic copied through the bridge is read whole when it is a known code", "[adapters][diagnostic]")
{
    const std::string_view code = "tuner.unsupported_system";

    const auto read = NativeDiagnosticText().read([&](char* bytes, std::uint64_t capacity) {
        code.copy(bytes, static_cast<std::size_t>(capacity));
        return static_cast<std::uint64_t>(code.size());
    });

    CHECK(read == "tuner.unsupported_system");
}
