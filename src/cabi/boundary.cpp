#include "cabi/boundary.hpp"

#include <format>

namespace qvn::cabi {

void Boundary::note(std::string_view site, std::string_view kind) const noexcept
{
    if (sink_ == nullptr) { return; }
    try {
        sink_->write(qvntuner::LogSink::Level::error, std::format("The {} of the C interface threw {}.", site, kind));
    } catch (...) {
        // A failed line has nowhere to be reported.
        return;
    }
}

} // namespace qvn::cabi