#include "cabi/statuses.hpp"

namespace qvn::cabi {

namespace {

using qvntuner::Error;

/// @brief Gives the status of an error: its value plus one, which leaves zero for success.
/// @param error The error.
/// @return The status.
constexpr qvn_status after(Error error) noexcept
{
    return static_cast<qvn_status>(error) + 1;
}

static_assert(QVN_STATUS_INVALID_OPTION == after(Error::invalid_option));
static_assert(QVN_STATUS_UNKNOWN_BACKEND == after(Error::unknown_backend));
static_assert(QVN_STATUS_BACKEND_UNAVAILABLE == after(Error::backend_unavailable));
static_assert(QVN_STATUS_UNKNOWN_PLAN == after(Error::unknown_plan));
static_assert(QVN_STATUS_INVALID_PLAN_TABLE == after(Error::invalid_plan_table));
static_assert(QVN_STATUS_UNKNOWN_CHANNEL == after(Error::unknown_channel));
static_assert(QVN_STATUS_TUNER_BUSY == after(Error::tuner_busy));
static_assert(QVN_STATUS_NO_SIGNAL == after(Error::no_signal));
static_assert(QVN_STATUS_TUNER_GONE == after(Error::tuner_gone));
static_assert(QVN_STATUS_TUNER_FAILED == after(Error::tuner_failed));
static_assert(QVN_STATUS_PLP_REQUIRED == after(Error::plp_required));
static_assert(QVN_STATUS_PLP_UNSUPPORTED == after(Error::plp_unsupported));
static_assert(QVN_STATUS_CANCELLED == after(Error::cancelled));
static_assert(QVN_STATUS_SCAN_ALREADY_RUNNING == after(Error::scan_already_running));
static_assert(QVN_STATUS_SCAN_GENERATION_EXHAUSTED == after(Error::scan_generation_exhausted));
static_assert(QVN_STATUS_SCAN_PERSISTENCE_REFUSED == after(Error::scan_persistence_refused));
static_assert(QVN_STATUS_SCAN_WORKER_UNAVAILABLE == after(Error::scan_worker_unavailable));
static_assert(QVN_STATUS_RECORDING_DISABLED == after(Error::recording_disabled));
static_assert(QVN_STATUS_LEASE_UNKNOWN == after(Error::lease_unknown));
static_assert(QVN_STATUS_LEASE_CHANNEL_MISMATCH == after(Error::lease_channel_mismatch));
static_assert(QVN_STATUS_UNKNOWN_DEVICE == after(Error::unknown_device));
static_assert(QVN_STATUS_PASSPORT_UNAVAILABLE == after(Error::passport_unavailable));
static_assert(QVN_STATUS_LISTEN_FAILED == after(Error::listen_failed));
static_assert(QVN_STATUS_GUIDE_REFRESH_RUNNING == after(Error::guide_refresh_running));
static_assert(QVN_STATUS_GUIDE_REFRESH_EMPTY_LINEUP == after(Error::guide_refresh_empty_lineup));
static_assert(QVN_STATUS_GUIDE_REFRESH_WORKER_UNAVAILABLE == after(Error::guide_refresh_worker_unavailable));
static_assert(QVN_STATUS_EVENTS_BUSY == after(Error::events_busy));
static_assert(QVN_STATUS_INVALID_COMPONENT_SELECTION == after(Error::invalid_component_selection));
static_assert(QVN_STATUS_NO_SERVICE_TABLE == after(Error::no_service_table));
static_assert(QVN_STATUS_TELETEXT_ABSENT == after(Error::teletext_absent));
static_assert(QVN_STATUS_TELETEXT_SESSION_LIMIT == after(Error::teletext_session_limit));
static_assert(QVN_STATUS_TELETEXT_OPENING == after(Error::teletext_opening));
static_assert(QVN_STATUS_TELETEXT_BUSY == after(Error::teletext_busy));
static_assert(QVN_STATUS_TELETEXT_PAGE_UNKNOWN == after(Error::teletext_page_unknown));
static_assert(QVN_STATUS_INVALID_CARRIER == after(Error::invalid_carrier));
static_assert(QVN_STATUS_INVALID_CHANNEL_IDENTITY == after(Error::invalid_channel_identity));
static_assert(QVN_STATUS_INVALID_GUIDE_WINDOW == after(Error::invalid_guide_window));
static_assert(QVN_STATUS_LOGO_ABSENT == after(Error::logo_absent));
static_assert(QVN_STATUS_LOGO_TOO_LARGE == after(Error::logo_too_large));
static_assert(QVN_STATUS_LOGO_UNSUPPORTED == after(Error::logo_unsupported));
static_assert(QVN_STATUS_LOGO_STORE_FULL == after(Error::logo_store_full));

} // namespace

qvn_status Statuses::of(Error error) const noexcept
{
    return after(error);
}

qvn_status Statuses::of(const std::expected<void, Error>& result) const noexcept
{
    return result ? QVN_STATUS_OK : of(result.error());
}

const char* Statuses::code_of(qvn_status status) const noexcept
{
    if (status == QVN_STATUS_OK) { return "ok"; }
    if (status == QVN_STATUS_OUT_OF_MEMORY) { return "memory.exhausted"; }
    if (status == QVN_STATUS_INTERNAL_FAULT) { return "boundary.fault"; }
    if (status == QVN_STATUS_INVALID_ARGUMENT) { return "argument.invalid"; }
    if (status < 0) { return "error.unknown"; }
    return qvntuner::code_of(static_cast<Error>(status - 1)).data();
}

} // namespace qvn::cabi