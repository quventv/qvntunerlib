#include <array>
#include <cstddef>
#include <expected>
#include <set>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "cabi/statuses.hpp"
#include "qvntuner/qvntuner.h"

using qvn::cabi::Statuses;
using qvntuner::Error;

namespace {

/// @brief An error and the status that stands for it.
struct Pair {
    /// @brief The error of the C++ interface.
    Error error;
    /// @brief The status of the C interface.
    qvn_status status;
};

/// @brief Every error with its status, in the order of the errors.
constexpr std::array<Pair, 41> table{{
    {Error::invalid_option, QVN_STATUS_INVALID_OPTION},
    {Error::unknown_backend, QVN_STATUS_UNKNOWN_BACKEND},
    {Error::backend_unavailable, QVN_STATUS_BACKEND_UNAVAILABLE},
    {Error::unknown_plan, QVN_STATUS_UNKNOWN_PLAN},
    {Error::invalid_plan_table, QVN_STATUS_INVALID_PLAN_TABLE},
    {Error::unknown_channel, QVN_STATUS_UNKNOWN_CHANNEL},
    {Error::tuner_busy, QVN_STATUS_TUNER_BUSY},
    {Error::no_signal, QVN_STATUS_NO_SIGNAL},
    {Error::tuner_gone, QVN_STATUS_TUNER_GONE},
    {Error::tuner_failed, QVN_STATUS_TUNER_FAILED},
    {Error::plp_required, QVN_STATUS_PLP_REQUIRED},
    {Error::plp_unsupported, QVN_STATUS_PLP_UNSUPPORTED},
    {Error::cancelled, QVN_STATUS_CANCELLED},
    {Error::scan_already_running, QVN_STATUS_SCAN_ALREADY_RUNNING},
    {Error::scan_generation_exhausted, QVN_STATUS_SCAN_GENERATION_EXHAUSTED},
    {Error::scan_persistence_refused, QVN_STATUS_SCAN_PERSISTENCE_REFUSED},
    {Error::scan_worker_unavailable, QVN_STATUS_SCAN_WORKER_UNAVAILABLE},
    {Error::recording_disabled, QVN_STATUS_RECORDING_DISABLED},
    {Error::lease_unknown, QVN_STATUS_LEASE_UNKNOWN},
    {Error::lease_channel_mismatch, QVN_STATUS_LEASE_CHANNEL_MISMATCH},
    {Error::unknown_device, QVN_STATUS_UNKNOWN_DEVICE},
    {Error::passport_unavailable, QVN_STATUS_PASSPORT_UNAVAILABLE},
    {Error::listen_failed, QVN_STATUS_LISTEN_FAILED},
    {Error::guide_refresh_running, QVN_STATUS_GUIDE_REFRESH_RUNNING},
    {Error::guide_refresh_empty_lineup, QVN_STATUS_GUIDE_REFRESH_EMPTY_LINEUP},
    {Error::guide_refresh_worker_unavailable, QVN_STATUS_GUIDE_REFRESH_WORKER_UNAVAILABLE},
    {Error::teletext_absent, QVN_STATUS_TELETEXT_ABSENT},
    {Error::teletext_session_limit, QVN_STATUS_TELETEXT_SESSION_LIMIT},
    {Error::teletext_opening, QVN_STATUS_TELETEXT_OPENING},
    {Error::teletext_busy, QVN_STATUS_TELETEXT_BUSY},
    {Error::teletext_page_unknown, QVN_STATUS_TELETEXT_PAGE_UNKNOWN},
    {Error::invalid_carrier, QVN_STATUS_INVALID_CARRIER},
    {Error::invalid_channel_identity, QVN_STATUS_INVALID_CHANNEL_IDENTITY},
    {Error::invalid_guide_window, QVN_STATUS_INVALID_GUIDE_WINDOW},
    {Error::logo_absent, QVN_STATUS_LOGO_ABSENT},
    {Error::logo_too_large, QVN_STATUS_LOGO_TOO_LARGE},
    {Error::logo_unsupported, QVN_STATUS_LOGO_UNSUPPORTED},
    {Error::logo_store_full, QVN_STATUS_LOGO_STORE_FULL},
    {Error::events_busy, QVN_STATUS_EVENTS_BUSY},
    {Error::invalid_component_selection, QVN_STATUS_INVALID_COMPONENT_SELECTION},
    {Error::no_service_table, QVN_STATUS_NO_SERVICE_TABLE},
}};

/// @brief Counts the errors of the C++ interface.
/// @return The count.
std::size_t errors_of_the_interface()
{
    std::size_t count = 0;
    while (qvntuner::code_of(static_cast<Error>(count)) != "error.unknown") { ++count; }
    return count;
}

} // namespace

TEST_CASE("The table of the header names every error of the C++ interface, so a new one stops this case", "[cabi][status]")
{
    CHECK(table.size() == errors_of_the_interface());
}

TEST_CASE("Each error has the status one above its value and the code the HTTP interface writes", "[cabi][status]")
{
    for (const auto& [error, status] : table) {
        INFO(qvntuner::code_of(error));
        CHECK(Statuses().of(error) == status);
        CHECK(status == static_cast<qvn_status>(error) + 1);
        CHECK(std::string(qvn_status_code(status)) == std::string(qvntuner::code_of(error)));
    }
}

TEST_CASE("Every status is distinct from the others and from the failures of the boundary", "[cabi][status]")
{
    std::set<qvn_status> seen{QVN_STATUS_OK, QVN_STATUS_OUT_OF_MEMORY, QVN_STATUS_INTERNAL_FAULT, QVN_STATUS_INVALID_ARGUMENT};
    for (const auto& pair : table) { CHECK(seen.insert(pair.status).second); }
    CHECK(seen.size() == table.size() + 4);
}

TEST_CASE("The failures of the boundary and success have their own codes", "[cabi][status]")
{
    CHECK(std::string(qvn_status_code(QVN_STATUS_OK)) == "ok");
    CHECK(std::string(qvn_status_code(QVN_STATUS_OUT_OF_MEMORY)) == "memory.exhausted");
    CHECK(std::string(qvn_status_code(QVN_STATUS_INTERNAL_FAULT)) == "boundary.fault");
    CHECK(std::string(qvn_status_code(QVN_STATUS_INVALID_ARGUMENT)) == "argument.invalid");
}

TEST_CASE("A status this version does not know has the unknown code", "[cabi][status]")
{
    for (const qvn_status status : {static_cast<qvn_status>(1000), static_cast<qvn_status>(-4), static_cast<qvn_status>(-1000)}) {
        INFO(status);
        CHECK(std::string(qvn_status_code(status)) == "error.unknown");
    }
}

TEST_CASE("The result of an operation is success or the status of its error", "[cabi][status]")
{
    const std::expected<void, Error> done;
    const std::expected<void, Error> refused = std::unexpected(Error::scan_already_running);

    CHECK(Statuses().of(done) == QVN_STATUS_OK);
    CHECK(Statuses().of(refused) == QVN_STATUS_SCAN_ALREADY_RUNNING);
}