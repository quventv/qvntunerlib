#include "session/error_mapping.hpp"

#include <utility>

namespace qvn::session {

using qvntuner::Error;

Error ErrorMapping::of(application::TunerError error) const noexcept
{
    using application::TunerError;
    switch (error) {
    case TunerError::busy: return Error::tuner_busy;
    case TunerError::no_signal: return Error::no_signal;
    case TunerError::gone: return Error::tuner_gone;
    case TunerError::failed: return Error::tuner_failed;
    case TunerError::plp_required: return Error::plp_required;
    case TunerError::plp_unsupported: return Error::plp_unsupported;
    case TunerError::cancelled: return Error::cancelled;
    case TunerError::no_service_table: return Error::no_service_table;
    }
    std::unreachable();
}

Error ErrorMapping::of(application::ChannelOpenError error) const noexcept
{
    using application::ChannelOpenError;
    switch (error) {
    case ChannelOpenError::unknown_channel: return Error::unknown_channel;
    case ChannelOpenError::tuner_busy: return Error::tuner_busy;
    case ChannelOpenError::no_signal: return Error::no_signal;
    case ChannelOpenError::failed: return Error::tuner_failed;
    case ChannelOpenError::lease_unknown: return Error::lease_unknown;
    case ChannelOpenError::lease_channel_mismatch: return Error::lease_channel_mismatch;
    case ChannelOpenError::recording_disabled: return Error::recording_disabled;
    case ChannelOpenError::plp_required: return Error::plp_required;
    case ChannelOpenError::plp_unsupported: return Error::plp_unsupported;
    case ChannelOpenError::cancelled: return Error::cancelled;
    case ChannelOpenError::tuner_gone: return Error::tuner_gone;
    }
    std::unreachable();
}

Error ErrorMapping::of(BackendRefusal refusal) const noexcept
{
    switch (refusal) {
    case BackendRefusal::unknown: return Error::unknown_backend;
    case BackendRefusal::not_made: return Error::backend_unavailable;
    }
    std::unreachable();
}

Error ErrorMapping::of(application::ScanStartError error) const noexcept
{
    using application::ScanStartError;
    switch (error) {
    case ScanStartError::already_running: return Error::scan_already_running;
    case ScanStartError::tuner_busy: return Error::tuner_busy;
    case ScanStartError::generation_exhausted: return Error::scan_generation_exhausted;
    case ScanStartError::persistence_refused: return Error::scan_persistence_refused;
    case ScanStartError::worker_unavailable: return Error::scan_worker_unavailable;
    }
    std::unreachable();
}

Error ErrorMapping::of(application::GuideRefreshStartError error) const noexcept
{
    using application::GuideRefreshStartError;
    switch (error) {
    case GuideRefreshStartError::already_running: return Error::guide_refresh_running;
    case GuideRefreshStartError::empty_lineup: return Error::guide_refresh_empty_lineup;
    case GuideRefreshStartError::worker_unavailable: return Error::guide_refresh_worker_unavailable;
    }
    std::unreachable();
}

Error ErrorMapping::of(application::LeaseError error) const noexcept
{
    using application::LeaseError;
    switch (error) {
    case LeaseError::tuner_busy: return Error::tuner_busy;
    }
    std::unreachable();
}

Error ErrorMapping::of(application::teletext::TeletextOpenError error) const noexcept
{
    using application::teletext::TeletextOpenError;
    switch (error) {
    case TeletextOpenError::absent: return Error::teletext_absent;
    case TeletextOpenError::session_limit: return Error::teletext_session_limit;
    case TeletextOpenError::unknown_channel: return Error::unknown_channel;
    case TeletextOpenError::tuner_busy: return Error::tuner_busy;
    case TeletextOpenError::no_signal: return Error::no_signal;
    case TeletextOpenError::plp_required: return Error::plp_required;
    case TeletextOpenError::plp_unsupported: return Error::plp_unsupported;
    case TeletextOpenError::cancelled: return Error::cancelled;
    case TeletextOpenError::failed: return Error::tuner_failed;
    case TeletextOpenError::opening: return Error::teletext_opening;
    }
    std::unreachable();
}

Error ErrorMapping::of(application::LogoError error) const noexcept
{
    using application::LogoError;
    switch (error) {
    case LogoError::absent: return Error::logo_absent;
    case LogoError::too_large: return Error::logo_too_large;
    case LogoError::unsupported: return Error::logo_unsupported;
    case LogoError::store_full: return Error::logo_store_full;
    case LogoError::storage: return Error::tuner_failed;
    }
    std::unreachable();
}

Error ErrorMapping::of(application::BandPlanError error) const noexcept
{
    using application::BandPlanError;
    switch (error) {
    case BandPlanError::unknown_plan: return Error::unknown_plan;
    case BandPlanError::syntax:
    case BandPlanError::range:
    case BandPlanError::unknown_kind:
    case BandPlanError::duplicate_name:
    case BandPlanError::empty:
    case BandPlanError::too_large:
        return Error::invalid_plan_table;
    }
    std::unreachable();
}

qvntuner::Error ErrorMapping::of(const application::LocateRefusal& refusal) const noexcept
{
    switch (refusal.kind) {
    case application::LocateRefusal::Kind::unknown_device: return qvntuner::Error::unknown_device;
    case application::LocateRefusal::Kind::gone: return qvntuner::Error::tuner_gone;
    case application::LocateRefusal::Kind::inventory_failed: return of(refusal.cause);
    }
    std::unreachable();
}

} // namespace qvn::session
