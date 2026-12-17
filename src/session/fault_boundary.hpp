#pragma once

#include <concepts>
#include <expected>
#include <string_view>
#include <type_traits>
#include <utility>

#include "application/diagnostics.hpp"
#include "qvntuner/error.hpp"

namespace qvn::session {

/// @brief Names the results that carry a public error, which a boundary can answer with when an operation throws.
template <typename Result>
concept ErrorResult = requires { typename Result::error_type; } && std::same_as<typename Result::error_type, qvntuner::Error>;

/// @brief Says that an operation threw; the cause went to the log.
struct Faulted {};

/// @brief Keeps what an internal role throws from leaving the public interface.
/// @details The public interface promises that only `std::bad_alloc` can leave a function. Every function that calls a
/// role that can throw runs the call through a boundary, which logs the cause and answers in one of three forms: with an
/// error of the interface (`refusing`), with a value that stands for a fault (`falling_back`), or with `Faulted` for a caller
/// that has to act on the fault itself (`attempting`). The boundary holds the diagnostics port by reference: it is made for
/// one call, or lives in an object that owns the port, and is never kept longer than the port.
class FaultBoundary final {
public:
    /// @brief Makes the boundary of a session.
    /// @param diagnostics The port that receives the cause of a fault; it outlives the boundary.
    explicit FaultBoundary(application::Diagnostics& diagnostics) noexcept : diagnostics_(diagnostics) {}

    /// @brief Runs an operation whose result carries a public error.
    /// @tparam Operation A callable with no arguments that returns an `std::expected` of the public error.
    /// @param site What the operation does, for the log; it names no file and no person.
    /// @param fault The error that stands for an operation that threw.
    /// @param operation The operation.
    /// @return What the operation returned, or the fault when it threw.
    template <std::invocable Operation>
        requires ErrorResult<std::invoke_result_t<Operation>>
    [[nodiscard]] std::invoke_result_t<Operation> refusing(std::string_view site, qvntuner::Error fault, Operation&& operation) const
    {
        try {
            return std::forward<Operation>(operation)();
        } catch (...) {
            note_unhandled(site);
            return std::unexpected(fault);
        }
    }

    /// @brief Runs an operation that has a harmless answer when it throws.
    /// @tparam Operation A callable with no arguments.
    /// @param site What the operation does, for the log.
    /// @param fallback What to answer when the operation threw.
    /// @param operation The operation.
    /// @return What the operation returned, or the fallback when it threw.
    template <std::invocable Operation>
    [[nodiscard]] std::invoke_result_t<Operation> falling_back(std::string_view site, std::invoke_result_t<Operation> fallback, Operation&& operation) const
    {
        try {
            return std::forward<Operation>(operation)();
        } catch (...) {
            note_unhandled(site);
            return fallback;
        }
    }

    /// @brief Runs an operation and says, in the type of the answer, whether it threw.
    /// @tparam Operation A callable with no arguments.
    /// @param site What the operation does, for the log.
    /// @param operation The operation.
    /// @return What the operation returned, or `Faulted` when it threw.
    template <std::invocable Operation>
    [[nodiscard]] std::expected<std::invoke_result_t<Operation>, Faulted> attempting(std::string_view site, Operation&& operation) const
    {
        try {
            if constexpr (std::is_void_v<std::invoke_result_t<Operation>>) {
                std::forward<Operation>(operation)();
                return {};
            } else {
                return std::forward<Operation>(operation)();
            }
        } catch (...) {
            note_unhandled(site);
            return std::unexpected(Faulted{});
        }
    }

    /// @brief Writes the cause of the exception being handled as an error line.
    /// @param site What the operation did, for the line.
    /// @details Called inside a handler only: the handled exception supplies the cause.
    void note_unhandled(std::string_view site) const noexcept;

private:
    /// @brief The port that receives the cause of a fault.
    application::Diagnostics& diagnostics_;
};

} // namespace qvn::session
