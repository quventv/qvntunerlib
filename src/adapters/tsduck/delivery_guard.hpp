#pragma once

#include <exception>
#include <string_view>
#include <type_traits>
#include <utility>

namespace qvn::adapters {

/// @brief Runs a stream's native deliveries until the first one fails.
class DeliveryGuard final {
public:
    /// @brief Runs one delivery unless an earlier one failed or the guard was stopped.
    /// @tparam Action The delivery to contain.
    /// @tparam Abandon The receiver of the first failure.
    /// @param action The synchronous delivery.
    /// @param abandon Receives the borrowed cause of the first failure, once.
    template<typename Action, typename Abandon>
    void run(Action&& action, Abandon&& abandon) noexcept
    {
        static_assert(std::is_nothrow_invocable_v<Abandon, std::string_view>);
        if (stopped_) { return; }
        try { std::forward<Action>(action)(); }
        catch (const std::exception& error) {
            stop();
            std::forward<Abandon>(abandon)(std::string_view(error.what()));
        }
        catch (...) {
            stop();
            std::forward<Abandon>(abandon)(std::string_view("unknown failure"));
        }
    }

    /// @brief Refuses further deliveries.
    void stop() noexcept { stopped_ = true; }

    /// @brief Admits deliveries again.
    void reset() noexcept { stopped_ = false; }

private:
    bool stopped_ = false;
};

} // namespace qvn::adapters
