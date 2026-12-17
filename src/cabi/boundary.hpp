#pragma once

#include <concepts>
#include <exception>
#include <new>
#include <string_view>
#include <type_traits>
#include <typeinfo>
#include <utility>

#include "qvntuner/qvntuner.h"
#include "qvntuner/session.hpp"

namespace qvn::cabi {

/// @brief Keeps every exception from crossing the C interface by answering it with a status.
/// @details Every function of the interface runs its work through a boundary. `std::bad_alloc` answers
/// `QVN_STATUS_OUT_OF_MEMORY`; anything else answers `QVN_STATUS_INTERNAL_FAULT` and writes one error line, with the name of the
/// operation and the type of the exception, to the sink of the session when there is one. The sink is borrowed for the call.
class Boundary final {
public:
    /// @brief Makes the boundary of one call.
    /// @param sink Receives the line of a fault, or null to write none; it outlives the boundary.
    explicit Boundary(qvntuner::LogSink* sink = nullptr) noexcept : sink_(sink) {}

    /// @brief Runs an operation that answers a status.
    /// @tparam Operation A callable with no arguments that returns a `qvn_status`.
    /// @param site What the operation does, for the log; it names no file and no person.
    /// @param operation The operation.
    /// @return What the operation returned, or the status of the exception it threw.
    template <std::invocable Operation>
        requires std::same_as<std::invoke_result_t<Operation>, qvn_status>
    [[nodiscard]] qvn_status run(std::string_view site, Operation&& operation) const noexcept
    {
        try {
            return std::forward<Operation>(operation)();
        } catch (const std::bad_alloc&) {
            return QVN_STATUS_OUT_OF_MEMORY;
        } catch (const std::exception& error) {
            note(site, typeid(error).name());
            return QVN_STATUS_INTERNAL_FAULT;
        } catch (...) {
            note(site, "a value that is not an exception");
            return QVN_STATUS_INTERNAL_FAULT;
        }
    }

private:
    /// @brief Writes the line of a fault to the sink, when there is one; a failure to write is ignored.
    /// @param site What the operation was doing.
    /// @param kind The type of the exception, or a phrase for a value that is no exception.
    void note(std::string_view site, std::string_view kind) const noexcept;

    /// @brief Receives the line of a fault, or null.
    qvntuner::LogSink* sink_;
};

} // namespace qvn::cabi
