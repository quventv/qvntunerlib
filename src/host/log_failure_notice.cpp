#include "host/log_failure_notice.hpp"

#include <format>

#include "application/handled_exception.hpp"

namespace qvn::host {

void LogFailureNotice::operator()(const std::string& message) noexcept
{
    failures_->record();
    if (told_.test_and_set()) { return; }
    try {
        warning_ << std::format("[warning] The log could not write a line; this is the first of the failures that /health counts as logFailures: {}\n",
            application::LoggableMessage().of(message)) << std::flush;
    } catch (...) {
        failures_->record();
    }
}

} // namespace qvn::host
