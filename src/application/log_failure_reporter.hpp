#pragma once

namespace qvn::application {

/// @brief Records diagnostics that could not be delivered without throwing.
class LogFailureReporter {
public:
    virtual ~LogFailureReporter() = default;

    /// @brief Records a failure without allocating or logging its contents.
    virtual void record() noexcept = 0;

protected:
    LogFailureReporter() = default;
};

} // namespace qvn::application
