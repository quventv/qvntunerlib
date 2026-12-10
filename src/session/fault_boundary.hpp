#pragma once

#include <concepts>
#include <expected>
#include <memory>
#include <string_view>
#include <type_traits>

#include <spdlog/logger.h>

#include "qvntuner/error.hpp"

namespace qvn::session {

/// @brief Names the results that carry a public error, which a boundary can answer with when an operation throws.
template <typename Result>
concept ErrorResult = requires { typename Result::error_type; } && std::same_as<typename Result::error_type, qvntuner::Error>;

/// @brief Keeps what an internal role throws from leaving the public interface.
/// @details The public interface promises that only `std::bad_alloc` can leave a function. Every function that calls a
/// role that can throw runs the call through a boundary, which logs the cause and answers with a typed result.
class FaultBoundary final {
public:
    /// @brief Makes the boundary of a session.
    /// @param log The logger of the session; it outlives the boundary.
    explicit FaultBoundary(const std::shared_ptr<spdlog::logger>& log) noexcept : log_(log) {}

    /// @brief Runs an operation whose result carries a public error.
    /// @tparam Operation A callable with no arguments that returns an `std::expected` of the public error.
    /// @param site What the operation does, for the log; it names no file and no person.
    /// @param fault The error that stands for an operation that threw.
    /// @param operation The operation.
    /// @return What the operation returned, or the fault when it threw.
    template <typename Operation>
        requires ErrorResult<std::invoke_result_t<Operation>>
    [[nodiscard]] std::invoke_result_t<Operation> refusing(std::string_view site, qvntuner::Error fault, Operation&& operation) const
    {
        try {
            return operation();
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
    template <typename Operation>
    [[nodiscard]] std::invoke_result_t<Operation> falling_back(std::string_view site, std::invoke_result_t<Operation> fallback, Operation&& operation) const
    {
        try {
            return operation();
        } catch (...) {
            note_unhandled(site);
            return fallback;
        }
    }

    /// @brief Logs the cause of the exception being handled; a log that cannot be written changes nothing.
    /// @param site What the operation did, for the log.
    /// @details Called inside a handler only: the handled exception supplies the cause.
    void note_unhandled(std::string_view site) const noexcept;

private:
    const std::shared_ptr<spdlog::logger>& log_;
};

} // namespace qvn::session
