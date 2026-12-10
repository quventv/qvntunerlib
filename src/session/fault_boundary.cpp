#include "session/fault_boundary.hpp"

#include <string>

#include "application/handled_exception.hpp"

namespace qvn::session {

void FaultBoundary::note_unhandled(std::string_view site) const noexcept
{
    try {
        const std::string cause = application::HandledException().text();
        diagnostics_.error("session.fault", "The {} threw: {}.", site, cause);
    } catch (...) {
        diagnostics_.error("session.fault", "The {} threw and the cause could not be read.", site);
    }
}

} // namespace qvn::session
