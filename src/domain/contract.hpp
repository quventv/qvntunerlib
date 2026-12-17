#pragma once

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <string_view>

namespace qvn::domain {

/// @brief Handles the violation of a precondition for the whole process.
/// @details A violated precondition has no caller to answer to, so the handler is one for the process: it lives in a
/// variable the first use creates and stays there until the process ends.
/// Its default writes the condition to the standard error and ends the process. A test replaces it with one that throws;
/// the throw is seen from a function that may throw, and from a `noexcept` one it ends the process all the same, so the
/// functions that carry a precondition and are checked by a test are not `noexcept`.
class ContractViolation final {
public:
    /// @brief Receives the text of the condition that did not hold.
    using Handler = void (*)(std::string_view condition);

    /// @brief Replaces the handler of the process.
    /// @param handler The new handler; null puts back the default.
    /// @return The handler that was in place.
    Handler replace(Handler handler) const noexcept { return slot().exchange(handler != nullptr ? handler : &end_process); }

    /// @brief Runs the handler of the process, then ends the process if the handler returned.
    /// @param condition The text of the condition.
    [[noreturn]] void report(std::string_view condition) const
    {
        slot().load()(condition);
        std::abort();
    }

private:
    /// @brief The default handler: writes the condition to the standard error and ends the process.
    /// @param condition The text of the condition.
    static void end_process(std::string_view condition)
    {
        const std::string text(condition);
        std::fprintf(stderr, "A precondition does not hold: %s\n", text.c_str());
        std::abort();
    }

    /// @brief Gets the place that holds the handler of the process, made on first use.
    /// @return The slot.
    static std::atomic<Handler>& slot() noexcept
    {
        static std::atomic<Handler> handler{&end_process};
        return handler;
    }
};

} // namespace qvn::domain

/// @brief Checks a precondition of a function; it holds in every build.
/// @details A violation is reported to `qvn::domain::ContractViolation`.
///
/// A function with a precondition is not `noexcept`: the contract is narrow, a violation must be observable by a handler that
/// throws, and a throw leaving a `noexcept` function ends the process. `noexcept` stays where the contract is wide, as in
/// destructors and moves. Every member of the public interface that carries a precondition has a case that violates it.
#define QVN_EXPECTS(condition) ((condition) ? static_cast<void>(0) : ::qvn::domain::ContractViolation().report(#condition))

namespace qvn::domain {

/// @brief Checks that a shared handle a component depends on holds an object.
/// @tparam T The type held.
/// @param handle The handle.
/// @return The handle.
/// @pre The handle is not null.
template <typename T>
[[nodiscard]] std::shared_ptr<T> present(std::shared_ptr<T> handle)
{
    QVN_EXPECTS(handle != nullptr);
    return handle;
}

} // namespace qvn::domain
