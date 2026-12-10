#pragma once

#include <stdexcept>
#include <string>
#include <string_view>

#include "session/precondition.hpp"

namespace qvn::testing {

/// @brief Is thrown by a precondition that does not hold while a trap is set.
class PreconditionViolation final : public std::logic_error {
public:
    using std::logic_error::logic_error;
};

/// @brief Makes the precondition of a public function throw instead of ending the program, for the length of a case.
class PreconditionTrap final {
public:
    PreconditionTrap() : previous_(session::PreconditionFailure().replace(&throw_violation)) {}
    ~PreconditionTrap() { static_cast<void>(session::PreconditionFailure().replace(previous_)); }
    PreconditionTrap(const PreconditionTrap&) = delete;
    PreconditionTrap& operator=(const PreconditionTrap&) = delete;

private:
    static void throw_violation(std::string_view condition) { throw PreconditionViolation(std::string(condition)); }

    session::PreconditionFailure::Handler previous_;
};

} // namespace qvn::testing
