#include <array>
#include <set>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "application/logo_archive.hpp"
#include "session/error_mapping.hpp"

using namespace qvn;
using qvntuner::Error;
using session::ErrorMapping;

namespace {

/// @brief Every public error.
constexpr std::array every_error{Error::invalid_option, Error::unknown_backend, Error::backend_unavailable, Error::unknown_plan,
    Error::invalid_plan_table, Error::unknown_channel, Error::tuner_busy, Error::no_signal, Error::tuner_gone, Error::tuner_failed,
    Error::plp_required, Error::plp_unsupported, Error::cancelled, Error::scan_already_running, Error::scan_generation_exhausted,
    Error::scan_persistence_refused, Error::scan_worker_unavailable, Error::recording_disabled, Error::lease_unknown,
    Error::lease_channel_mismatch, Error::unknown_device, Error::passport_unavailable, Error::listen_failed, Error::guide_refresh_running,
    Error::guide_refresh_empty_lineup, Error::guide_refresh_worker_unavailable,
    Error::events_busy, Error::invalid_component_selection, Error::teletext_absent, Error::teletext_session_limit, Error::teletext_opening,
    Error::teletext_busy, Error::teletext_page_unknown, Error::invalid_carrier, Error::invalid_channel_identity, Error::invalid_guide_window,
    Error::logo_absent, Error::logo_too_large, Error::logo_unsupported, Error::logo_store_full, Error::no_service_table};

/// @brief The code of a value that is no error.
constexpr std::string_view unknown_code = "error.unknown";

} // namespace

TEST_CASE("Every public error has a code of its own and the list of them is whole", "[session][error]")
{
    std::set<std::string_view> codes;
    for (const Error error : every_error) {
        INFO(static_cast<int>(error));
        CHECK(qvntuner::code_of(error) != unknown_code);
        CHECK(codes.insert(qvntuner::code_of(error)).second);
    }
    // An enumerator missing from the list fails here.
    CHECK(qvntuner::code_of(static_cast<Error>(every_error.size())) == unknown_code);
    CHECK(qvntuner::code_of(static_cast<Error>(-1)) == unknown_code);
}

TEST_CASE("A code the public interface writes is a code the interfaces already wrote", "[session][error]")
{
    CHECK(qvntuner::code_of(Error::tuner_busy) == "tuner.busy");
    CHECK(qvntuner::code_of(Error::scan_already_running) == "scan.already_running");
    CHECK(qvntuner::code_of(Error::unknown_plan) == "band_plan.unknown_plan");
    CHECK(qvntuner::code_of(Error::unknown_channel) == "channel.unknown");
}

TEST_CASE("A refusal to make a backend keeps its code through the mapping", "[session][error]")
{
    using session::BackendRefusal;
    constexpr std::array all{BackendRefusal::unknown, BackendRefusal::not_made};
    for (const BackendRefusal refusal : all) {
        INFO(session::code_of(refusal));
        CHECK(qvntuner::code_of(ErrorMapping().of(refusal)) == session::code_of(refusal));
    }
    CHECK(ErrorMapping().of(BackendRefusal::unknown) == Error::unknown_backend);
    CHECK(ErrorMapping().of(BackendRefusal::not_made) == Error::backend_unavailable);
}

TEST_CASE("A failure of a tuner keeps its code through the mapping", "[session][error]")
{
    using application::TunerError;
    constexpr std::array all{TunerError::busy, TunerError::no_signal, TunerError::gone, TunerError::failed, TunerError::plp_required,
        TunerError::plp_unsupported, TunerError::no_service_table, TunerError::cancelled};
    for (const TunerError error : all) {
        INFO(application::code_of(error));
        CHECK(qvntuner::code_of(ErrorMapping().of(error)) == application::code_of(error));
    }
    CHECK(application::code_of(static_cast<TunerError>(all.size())) == "tuner.unknown");
}

TEST_CASE("A refusal to open a channel keeps its code through the mapping", "[session][error]")
{
    using application::ChannelOpenError;
    constexpr std::array all{ChannelOpenError::unknown_channel, ChannelOpenError::tuner_busy, ChannelOpenError::no_signal,
        ChannelOpenError::failed, ChannelOpenError::lease_unknown, ChannelOpenError::lease_channel_mismatch,
        ChannelOpenError::recording_disabled, ChannelOpenError::plp_required, ChannelOpenError::plp_unsupported,
        ChannelOpenError::cancelled, ChannelOpenError::tuner_gone};
    for (const ChannelOpenError error : all) {
        INFO(application::code_of(error));
        CHECK(qvntuner::code_of(ErrorMapping().of(error)) == application::code_of(error));
    }
}

TEST_CASE("A refusal to start a scan keeps its code through the mapping", "[session][error]")
{
    using application::ScanStartError;
    constexpr std::array all{ScanStartError::already_running, ScanStartError::tuner_busy, ScanStartError::generation_exhausted,
        ScanStartError::persistence_refused, ScanStartError::worker_unavailable};
    for (const ScanStartError error : all) {
        INFO(application::code_of(error));
        CHECK(qvntuner::code_of(ErrorMapping().of(error)) == application::code_of(error));
    }
    CHECK(application::code_of(static_cast<ScanStartError>(all.size())) == "scan.unknown");
}

TEST_CASE("A refusal to lease a tuner keeps its code through the mapping", "[session][error]")
{
    using application::LeaseError;
    CHECK(qvntuner::code_of(ErrorMapping().of(LeaseError::tuner_busy)) == application::code_of(LeaseError::tuner_busy));
    CHECK(application::code_of(static_cast<LeaseError>(1)) == "tuner.unknown");
}

TEST_CASE("A plan table refusal is one error, and an unknown plan is another", "[session][error]")
{
    using application::BandPlanError;
    constexpr std::array table_refusals{BandPlanError::syntax, BandPlanError::range, BandPlanError::unknown_kind,
        BandPlanError::duplicate_name, BandPlanError::empty, BandPlanError::too_large};
    CHECK(ErrorMapping().of(BandPlanError::unknown_plan) == Error::unknown_plan);
    CHECK(qvntuner::code_of(ErrorMapping().of(BandPlanError::unknown_plan)) == application::code_of(BandPlanError::unknown_plan));
    for (const BandPlanError error : table_refusals) {
        INFO(application::code_of(error));
        CHECK(ErrorMapping().of(error) == Error::invalid_plan_table);
    }
    // With unknown_plan the list covers the enumeration.
    CHECK(application::code_of(static_cast<BandPlanError>(table_refusals.size() + 1)) == "band_plan.unknown");
}

TEST_CASE("A refusal to refresh the guide keeps its code through the mapping", "[session][error]")
{
    using application::GuideRefreshStartError;
    constexpr std::array all{GuideRefreshStartError::already_running, GuideRefreshStartError::empty_lineup, GuideRefreshStartError::worker_unavailable};
    for (const GuideRefreshStartError error : all) {
        INFO(application::code_of(error));
        CHECK(qvntuner::code_of(ErrorMapping().of(error)) == application::code_of(error));
    }
    CHECK(ErrorMapping().of(GuideRefreshStartError::already_running) == Error::guide_refresh_running);
    CHECK(ErrorMapping().of(GuideRefreshStartError::empty_lineup) == Error::guide_refresh_empty_lineup);
    CHECK(ErrorMapping().of(GuideRefreshStartError::worker_unavailable) == Error::guide_refresh_worker_unavailable);
}

TEST_CASE("Every refusal of the archive of logos is the error of the same code, and a storage fault is the one fault code", "[session][error][logo]")
{
    using application::LogoError;
    CHECK(ErrorMapping().of(LogoError::absent) == Error::logo_absent);
    CHECK(ErrorMapping().of(LogoError::too_large) == Error::logo_too_large);
    CHECK(ErrorMapping().of(LogoError::unsupported) == Error::logo_unsupported);
    CHECK(ErrorMapping().of(LogoError::store_full) == Error::logo_store_full);
    CHECK(ErrorMapping().of(LogoError::storage) == Error::tuner_failed);
    for (const auto error : {LogoError::absent, LogoError::too_large, LogoError::unsupported, LogoError::store_full}) {
        CHECK(qvntuner::code_of(ErrorMapping().of(error)) == application::code_of(error));
    }
    CHECK(application::code_of(LogoError::storage) == qvntuner::code_of(Error::tuner_failed));
}