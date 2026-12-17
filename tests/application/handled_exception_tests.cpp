#include <filesystem>
#include <new>
#include <stdexcept>
#include <string>
#include <system_error>

#include <catch2/catch_test_macros.hpp>

#include "application/handled_exception.hpp"

using qvn::application::HandledException;

namespace {

/// @brief Throws a value and reads the text of the exception handled.
/// @tparam Thrown The type of the value.
/// @param thrown The value.
/// @return The text.
template <typename Thrown>
std::string text_of(const Thrown& thrown)
{
    try {
        throw thrown;
    } catch (...) {
        return HandledException().text();
    }
}

} // namespace

TEST_CASE("The text of a handled exception is what it says", "[application][exception]")
{
    CHECK(text_of(std::runtime_error("driver left the bus")) == "driver left the bus");
    CHECK(text_of(std::logic_error("")) == "");
    CHECK(text_of(std::bad_alloc()) == std::bad_alloc().what());
}

TEST_CASE("A thrown value of no standard type reads as unknown", "[application][exception]")
{
    CHECK(text_of(7) == "unknown");
    CHECK(text_of(std::string("a text thrown as a value")) == "unknown");
}

TEST_CASE("A text that may name a folder is withheld whole", "[application][exception]")
{
    CHECK(text_of(std::runtime_error(R"(cannot open C:\Users\someone\lineup.json)")) == "withheld");
    CHECK(text_of(std::runtime_error("cannot open /home/someone/lineup.json")) == "withheld");
    CHECK(text_of(std::filesystem::filesystem_error("rename", std::filesystem::path("/var/lib/qvntuner/lineup.json"),
        std::make_error_code(std::errc::permission_denied))) == "withheld");
    CHECK(text_of(std::runtime_error("/")) == "withheld");
}

TEST_CASE("A message is kept to its limit and withheld when it may name a folder", "[application][exception]")
{
    using qvn::application::LoggableMessage;

    CHECK(LoggableMessage().of("closed") == "closed");
    CHECK(LoggableMessage().of(std::string(LoggableMessage::longest, 'x')) == std::string(LoggableMessage::longest, 'x'));
    CHECK(LoggableMessage().of(std::string(LoggableMessage::longest + 1, 'x')) == std::string(LoggableMessage::longest, 'x'));
    CHECK(LoggableMessage().of(R"(cannot open C:\Users\someone)") == "withheld");
    CHECK(LoggableMessage().of("cannot open /home/someone") == "withheld");
}

TEST_CASE("A message is cut before the character the limit falls in", "[application][exception]")
{
    using qvn::application::LoggableMessage;
    const std::string two_bytes = "\xC3\xA9";
    const std::string three_bytes = "\xE2\x82\xAC";

    CHECK(LoggableMessage().of(std::string(LoggableMessage::longest - 1, 'x') + two_bytes + "y") == std::string(LoggableMessage::longest - 1, 'x'));
    CHECK(LoggableMessage().of(std::string(LoggableMessage::longest - 1, 'x') + three_bytes) == std::string(LoggableMessage::longest - 1, 'x'));
    CHECK(LoggableMessage().of(std::string(LoggableMessage::longest - 2, 'x') + three_bytes) == std::string(LoggableMessage::longest - 2, 'x'));
    CHECK(LoggableMessage().of(std::string(LoggableMessage::longest - 2, 'x') + two_bytes + "y") == std::string(LoggableMessage::longest - 2, 'x') + two_bytes);
    CHECK(LoggableMessage().of(std::string(LoggableMessage::longest + 1, '\xA9')).empty());
}
