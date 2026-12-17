#include <array>
#include <fstream>
#include <string>
#include <string_view>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>
#include <spdlog/common.h>

#include "adapters/failure_log_level.hpp"
#include "adapters/native_diagnostic_text.hpp"
#include "adapters/tsduck/tsduck_failure.hpp"
#include "adapters/tsduck/tsduck_failure_text.hpp"

using qvn::adapters::FailureText;
using qvn::adapters::tuner_error_from_report;
using qvn::application::TunerError;

TEST_CASE("Every error sentence of the TSDuck tuners is read as the failure the case file names", "[tsduck][failure]")
{
    std::ifstream file(QVN_CONTRACT_DIR "/tsduckReports.json");
    const auto cases = nlohmann::json::parse(file);
    const auto& reports = cases.at("reports");
    REQUIRE(reports.size() > 40);

    for (const auto& each : reports) {
        const auto example = each.at("example").get<std::string>();
        INFO(example);
        CHECK(qvn::application::code_of(tuner_error_from_report(example)) == each.at("code").get<std::string>());
    }
}

TEST_CASE("A locator rejecting the requested pipe is distinct from a busy or missing tuner", "[tsduck][failure]")
{
    CHECK(tuner_error_from_report("IDVBTLocator2::put_PhysicalLayerPipeId failed") == TunerError::plp_unsupported);
    CHECK(tuner_error_from_report("error setting PhysicalLayerPipeId") == TunerError::plp_unsupported);
    CHECK(tuner_error_from_report("cannot start DirectShow graph") == TunerError::busy);
    CHECK(tuner_error_from_report("Device or resource busy") == TunerError::busy);
    CHECK(tuner_error_from_report("receive timeout on device") == TunerError::no_signal);
    CHECK(tuner_error_from_report("no input DVB signal after 8000 ms") == TunerError::no_signal);
    CHECK(tuner_error_from_report("no such device") == TunerError::gone);
    CHECK(tuner_error_from_report("unclassified") == TunerError::failed);
    CHECK(tuner_error_from_report("") == TunerError::failed);
}

TEST_CASE("Only a device that is not found has left; whatever else is not found is a failure", "[tsduck][failure]")
{
    static_assert(tuner_error_from_report("device \"WinTV-soloHD DVBT Tuner\" not found") == TunerError::gone);
    static_assert(tuner_error_from_report("device /dev/dvb/adapter0 not found") == TunerError::gone);
    static_assert(tuner_error_from_report("device index 3 not found") == TunerError::gone);

    static_assert(tuner_error_from_report("service id 0x0001 (1) not found in PAT") == TunerError::failed);
    static_assert(tuner_error_from_report("service \"Rai 1\" not found in SDT") == TunerError::failed);
    static_assert(tuner_error_from_report("receiver filter \"capture\" not found") == TunerError::failed);
    static_assert(tuner_error_from_report("Model for TSDuck HF Band XML files not found") == TunerError::failed);
    static_assert(tuner_error_from_report("not found") == TunerError::failed);
    // Reversed, the words name no lost device.
    static_assert(tuner_error_from_report("PMT not found on device 2") == TunerError::failed);
    SUCCEED();
}

TEST_CASE("The texts the pinned TSDuck writes are read as the failure they stand for", "[tsduck][failure]")
{
    /// @brief A text TSDuck writes and the failure it stands for.
    struct Written {
        /// @brief The text.
        std::string_view text;
        /// @brief The failure.
        TunerError error;
    };
    // Texts of the pinned TSDuck.
    constexpr std::array pinned{
        Written{"cannot start DirectShow graph: The device is in use.", TunerError::busy},
        Written{"no input DVB signal after 8 seconds", TunerError::no_signal},
        Written{"no input signal lock after 8000 milliseconds", TunerError::no_signal},
        Written{"receive timeout on /dev/dvb/adapter0/frontend0", TunerError::no_signal},
        Written{"receive timeout on WinTV-soloHD DVBT Tuner", TunerError::no_signal},
        Written{"receive timeout on", TunerError::no_signal},
        Written{"cannot start DirectShow graph", TunerError::busy},
        Written{"unknown tuner \":0\"", TunerError::gone},
        Written{"unknown tuner \"/dev/dvb/adapter0\"", TunerError::gone},
    };

    for (const auto& each : pinned) {
        INFO(each.text);
        CHECK(tuner_error_from_report(each.text) == each.error);
    }
}

TEST_CASE("The text of a stream failure names its failure with or without what the receiver said", "[tsduck][failure]")
{
    constexpr std::array all{TunerError::busy, TunerError::no_signal, TunerError::gone, TunerError::failed, TunerError::plp_required,
        TunerError::plp_unsupported, TunerError::no_service_table, TunerError::cancelled};
    const FailureText text;

    for (const auto reason : all) {
        INFO(qvn::application::code_of(reason));
        CHECK(text.reason_of(text.write(reason, {})) == reason);
        CHECK(text.reason_of(text.write(reason, "receive timeout on /dev/dvb/adapter0/frontend0")) == reason);
        // A detail never changes the failure the text names.
        CHECK(text.reason_of(text.write(reason, "tuner.busy: device busy")) == reason);
        CHECK(text.reason_of(text.write(reason, ": ")) == reason);
    }
    CHECK(text.write(TunerError::no_signal, {}) == "tuner.no_signal");
    CHECK(text.write(TunerError::busy, "in use") == "tuner.busy: in use");
}

TEST_CASE("A stream failure worded with a detail is logged at the level of its cause", "[tsduck][failure][diagnostic]")
{
    /// @brief A failure and the level it is logged at.
    struct Ended {
        /// @brief The failure.
        TunerError reason;
        /// @brief The level.
        spdlog::level::level_enum level;
    };
    constexpr std::array ended{
        Ended{TunerError::no_signal, spdlog::level::warn},
        Ended{TunerError::gone, spdlog::level::warn},
        Ended{TunerError::failed, spdlog::level::err},
    };
    const FailureText text;

    for (const auto& each : ended) {
        const auto written = text.write(each.reason, "receive timeout on /dev/dvb/adapter0/frontend0");
        const auto kept = qvn::adapters::NativeDiagnosticText().safe(written);
        INFO(written);
        CHECK(kept == qvn::application::code_of(each.reason));
        const auto read = text.reason_of(kept);
        REQUIRE(read.has_value());
        CHECK(qvn::adapters::FailureLogLevel().of(*read) == each.level);
    }
}

TEST_CASE("A text that does not begin with a code of a failure names none", "[tsduck][failure]")
{
    const FailureText text;

    CHECK_FALSE(text.reason_of("").has_value());
    CHECK_FALSE(text.reason_of(": tuner.busy").has_value());
    CHECK_FALSE(text.reason_of("tuner.invalid_request").has_value());
    CHECK_FALSE(text.reason_of("tuner.busy ").has_value());
    CHECK_FALSE(text.reason_of(" tuner.busy: in use").has_value());
    CHECK_FALSE(text.reason_of("The tuner.busy: in use").has_value());
    CHECK_FALSE(text.reason_of("tuner.busyness: in use").has_value());
}