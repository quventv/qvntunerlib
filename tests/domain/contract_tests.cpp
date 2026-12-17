#include <stdexcept>
#include <string>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "domain/contract.hpp"

namespace {

using qvn::domain::ContractViolation;

/// @brief The text of the last condition the handler heard.
std::string last_condition;

/// @brief Remembers a violated condition and throws.
/// @param condition The text of the condition.
/// @exception std::logic_error Always.
void remember_and_throw(std::string_view condition)
{
    last_condition = std::string(condition);
    throw std::logic_error("violation");
}

/// @brief Remembers a violated condition and returns.
/// @param condition The text of the condition.
void remember(std::string_view condition)
{
    last_condition = std::string(condition);
}

/// @brief Puts a handler in place for the length of a case and puts the previous one back.
class HandlerScope final {
public:
    /// @brief Puts a handler in place.
    /// @param handler The handler.
    explicit HandlerScope(ContractViolation::Handler handler) : previous_(ContractViolation().replace(handler)) { last_condition.clear(); }
    /// @brief Puts the previous handler back.
    ~HandlerScope() { static_cast<void>(ContractViolation().replace(previous_)); }
    HandlerScope(const HandlerScope&) = delete;
    HandlerScope& operator=(const HandlerScope&) = delete;

private:
    /// @brief The handler that was in place.
    ContractViolation::Handler previous_;
};

/// @brief Returns a value that must be positive.
/// @param value The value.
/// @return The value.
int positive(int value)
{
    QVN_EXPECTS(value > 0);
    return value;
}

} // namespace

TEST_CASE("A precondition that holds does not reach the handler", "[domain][contract]")
{
    const HandlerScope scope(&remember_and_throw);

    CHECK(positive(3) == 3);
    CHECK(last_condition.empty());
}

TEST_CASE("A precondition that does not hold reports its text to the handler of the process", "[domain][contract]")
{
    const HandlerScope scope(&remember_and_throw);

    CHECK_THROWS_AS(positive(0), std::logic_error);
    CHECK(last_condition == "value > 0");
}

TEST_CASE("The handler is replaced and put back, and null puts back the default", "[domain][contract]")
{
    const auto original = ContractViolation().replace(&remember_and_throw);
    CHECK(ContractViolation().replace(&remember) == &remember_and_throw);
    CHECK(ContractViolation().replace(nullptr) == &remember);
    CHECK(ContractViolation().replace(original) != &remember);
}