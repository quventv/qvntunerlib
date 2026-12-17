#pragma once

#include <string_view>

#include "application/tuner.hpp"

namespace qvn::application {

/// @brief Receives the outcome of a reception stream.
class StreamDiagnostic {
public:
    virtual ~StreamDiagnostic() = default;

    /// @brief Reports a normal stream end.
    virtual void ended() noexcept = 0;

    /// @brief Reports an unexpected stream failure.
    /// @param reason The tuner failure.
    /// @param detail What the receiver said about the failure, which names devices and never a file of the user; empty when it said nothing.
    virtual void failed(TunerError reason, std::string_view detail) noexcept = 0;

protected:
    StreamDiagnostic() = default;
};

} // namespace qvn::application
