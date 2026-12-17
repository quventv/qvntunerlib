#pragma once

#include <cstddef>
#include <string_view>

#include "qvntuner/qvntuner.h"
#include "qvntuner/session.hpp"

namespace qvn::cabi {

/// @brief Carries the lines of the library to the function of a C caller.
/// @details A line is copied to a buffer on the stack and cut at 511 bytes, so the relay allocates nothing.
class LogRelay final : public qvntuner::LogSink {
public:
    /// @brief The most bytes of a line the relay passes on, a zero byte apart.
    static constexpr std::size_t longest_line = 511;

    /// @brief Makes the relay.
    /// @param function The function of the caller; not null.
    /// @param user The pointer handed to the function.
    LogRelay(qvn_log_function function, void* user) noexcept : function_(function), user_(user) {}

    /// @brief Passes a line to the function of the caller.
    /// @param level The importance of the line.
    /// @param message The text.
    void write(Level level, std::string_view message) noexcept override;

private:
    /// @brief The function of the caller.
    qvn_log_function function_;
    /// @brief The pointer handed to the function.
    void* user_;
};

} // namespace qvn::cabi