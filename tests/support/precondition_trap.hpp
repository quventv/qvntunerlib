#pragma once

#include <stdexcept>
#include <string>
#include <string_view>

#include "domain/contract.hpp"

namespace qvn::testing {

/// @brief Is thrown by a precondition that does not hold while a trap is set.
class PreconditionViolation final : public std::logic_error {
public:
    using std::logic_error::logic_error;
};

/// @brief Makes the precondition of a public function throw instead of ending the process, for the length of a case.
/// @details The trap sees a violation only in a function that may throw. A violation in a `noexcept` function ends the
/// process even with the trap set, since a throw leaving a `noexcept` function calls `std::terminate`; a case that proves a
/// precondition therefore picks a function that is not `noexcept`, which the functions that carry a precondition are, for
/// that reason, except `Session::stop_scan`, whose violation no case provokes.
class PreconditionTrap final {
public:
    PreconditionTrap() : previous_(domain::ContractViolation().replace(&throw_violation)) {}
    ~PreconditionTrap() { static_cast<void>(domain::ContractViolation().replace(previous_)); }
    PreconditionTrap(const PreconditionTrap&) = delete;
    PreconditionTrap& operator=(const PreconditionTrap&) = delete;

private:
    static void throw_violation(std::string_view condition) { throw PreconditionViolation(std::string(condition)); }

    domain::ContractViolation::Handler previous_;
};

} // namespace qvn::testing