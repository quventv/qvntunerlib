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
/// @details The trap sees a violation only in a function that may throw, and the functions that carry a precondition may: a
/// function with a narrow contract is not `noexcept`, since a throw leaving a `noexcept` function ends the process.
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