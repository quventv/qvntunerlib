#pragma once

#include <string_view>

namespace qvn::session {

/// @brief Reports a precondition of a public function that its caller did not meet.
/// @details The preconditions of the public interface are the ones the headers state, as a session or a stream that was
/// moved from is not used. A violation ends the program unless a test replaces the handler.
class PreconditionFailure final {
public:
    /// @brief Receives the text of the condition that did not hold; it may throw, which a test uses.
    using Handler = void (*)(std::string_view condition);

    /// @brief Replaces the handler that runs when a precondition fails.
    /// @param handler The new handler; null restores the one that writes the condition to the standard error and aborts.
    /// @return The handler that was in place.
    Handler replace(Handler handler) const noexcept;

    /// @brief Runs the handler, then ends the program if the handler returned.
    /// @param condition The text of the condition.
    [[noreturn]] void report(std::string_view condition) const;
};

} // namespace qvn::session

/// @brief Checks a precondition of a public function; it holds in every build.
#define QVN_EXPECTS(condition) ((condition) ? static_cast<void>(0) : ::qvn::session::PreconditionFailure().report(#condition))
