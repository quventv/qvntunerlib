#include "session/fault_boundary.hpp"

#include <spdlog/spdlog.h>

#include "application/handled_exception.hpp"

namespace qvn::session {

void FaultBoundary::note_unhandled(std::string_view site) const noexcept
{
    try {
        SPDLOG_LOGGER_ERROR(log_, "The {} threw: {}.", site, application::HandledException().text());
    } catch (...) {
        // A diagnostic that cannot be written never changes the outcome of the operation.
    }
}

} // namespace qvn::session
