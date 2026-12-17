#pragma once

#include <concepts>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "application/log_failure_reporter.hpp"

namespace qvn::adapters {

/// @brief Contains failures before a notice crosses the native callback boundary.
class NoticeDelivery final {
public:
    /// @brief Uses the host's optional diagnostic failure receiver.
    /// @param failures The receiver, borrowed during synchronous dispatch.
    explicit NoticeDelivery(application::LogFailureReporter* failures) noexcept : failures_(failures) {}

    /// @brief Contains anything escaping construction or delivery of the notice.
    /// @tparam Action The operation to contain.
    /// @param action The synchronous operation.
    template<typename Action>
        requires std::invocable<Action>
    void dispatch(Action&& action) const noexcept
    {
        try { std::forward<Action>(action)(); }
        catch (...) { record(); }
    }

    /// @brief Builds the whole text before logging and substitutes a safe constant on refusal.
    /// @tparam Build The text constructor.
    /// @tparam Write The synchronous recipient of borrowed text.
    /// @param build Constructs the diagnostic text.
    /// @param write Delivers the text without formatting it again.
    template<typename Build, typename Write>
        requires std::invocable<Build> && std::convertible_to<std::invoke_result_t<Build>, std::string> && std::invocable<Write, std::string_view>
    void write(Build&& build, Write&& write) const
    {
        std::string text;
        try { text = std::forward<Build>(build)(); }
        catch (...) {
            record();
            std::forward<Write>(write)(std::string_view("TSDuck notice formatting failed."));
            return;
        }
        std::forward<Write>(write)(std::string_view(text));
    }

private:
    /// @brief Counts a failure on the receiver, when there is one.
    void record() const noexcept { if (failures_) { failures_->record(); } }

    application::LogFailureReporter* failures_;
};

} // namespace qvn::adapters
