#include <cstddef>
#include <ios>
#include <memory>
#include <mutex>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <spdlog/logger.h>
#include <spdlog/sinks/base_sink.h>

#include "application/log_failure_counter.hpp"
#include "host/log_failure_notice.hpp"

using Catch::Matchers::ContainsSubstring;
using qvn::host::LogFailureNotice;

namespace {

/// @brief A sink that refuses every line with the text it was given.
class RefusingSink final : public spdlog::sinks::base_sink<std::mutex> {
public:
    /// @brief Takes the text every refusal carries.
    /// @param reason The text.
    explicit RefusingSink(std::string reason) : reason_(std::move(reason)) {}

private:
    /// @inheritdoc
    void sink_it_(const spdlog::details::log_msg&) override { throw std::runtime_error(reason_); }
    /// @inheritdoc
    void flush_() override {}

    /// @brief The text every refusal carries.
    std::string reason_;
};

/// @brief A logger over a sink that refuses, with the notice as its error handler, and the stream the notice writes to.
struct Fixture {
    /// @brief Makes the logger and the notice.
    /// @param reason The text the sink refuses with.
    explicit Fixture(std::string reason)
        : failures(std::make_shared<qvn::application::LogFailureCounter<>>()), notice(std::make_shared<LogFailureNotice>(failures, warning)),
          logger("fixture", std::make_shared<RefusingSink>(std::move(reason)))
    {
        logger.set_error_handler([notice = notice](const std::string& message) noexcept { (*notice)(message); });
    }

    /// @brief What the notice wrote.
    std::ostringstream warning;
    /// @brief The count of failures.
    std::shared_ptr<qvn::application::LogFailureCounter<>> failures;
    /// @brief The notice.
    std::shared_ptr<LogFailureNotice> notice;
    /// @brief The logger over the refusing sink.
    spdlog::logger logger;
};

/// @brief A buffer that refuses every character.
class ClosedBuffer final : public std::streambuf {
protected:
    /// @inheritdoc
    int_type overflow(int_type) override { throw std::runtime_error("closed"); }
    /// @inheritdoc
    std::streamsize xsputn(const char*, std::streamsize) override { throw std::runtime_error("closed"); }
};

/// @brief Counts the lines of a text.
/// @param text The text.
/// @return The number of line ends.
std::size_t lines_in(const std::string& text)
{
    std::size_t lines = 0;
    for (const char each : text) { lines += each == '\n' ? 1 : 0; }
    return lines;
}

} // namespace

TEST_CASE("Every failure of the logger is counted and the first is told once, without going through the logger", "[host][logging]")
{
    Fixture fixture("the sink was closed");

    fixture.logger.error("one");
    fixture.logger.error("two");
    fixture.logger.error("three");

    CHECK(fixture.failures->value() == 3);
    const auto text = fixture.warning.str();
    CHECK(lines_in(text) == 1);
    CHECK_THAT(text, ContainsSubstring("[warning]"));
    CHECK_THAT(text, ContainsSubstring("logFailures"));
    CHECK_THAT(text, ContainsSubstring("the sink was closed"));
}

TEST_CASE("A failure that names a folder is told as withheld", "[host][logging]")
{
    Fixture fixture(R"(cannot write C:\Users\someone\qvntuner.log)");

    fixture.logger.error("one");

    const auto text = fixture.warning.str();
    CHECK_THAT(text, ContainsSubstring("withheld"));
    CHECK_FALSE(text.find("someone") != std::string::npos);
}

TEST_CASE("A failure text longer than the limit is cut", "[host][logging]")
{
    Fixture fixture(std::string(1000, 'x'));

    fixture.logger.error("one");

    CHECK(fixture.warning.str().size() < 400);
}

TEST_CASE("Failures that arrive together from several threads are all counted and told once", "[host][logging]")
{
    Fixture fixture("busy");
    constexpr int failing_threads = 8;
    std::vector<std::jthread> threads;
    threads.reserve(failing_threads);
    for (int each = 0; each < failing_threads; ++each) {
        threads.emplace_back([&fixture] {
            for (int line = 0; line < 50; ++line) { fixture.logger.error("line"); }
        });
    }
    threads.clear();

    CHECK(fixture.failures->value() == 400);
    CHECK(lines_in(fixture.warning.str()) == 1);
}

TEST_CASE("A stream that cannot take the line is counted as one more failure and the notice says nothing more", "[host][logging]")
{
    ClosedBuffer closed;
    std::ostream stream(&closed);
    stream.exceptions(std::ios::badbit);
    const auto failures = std::make_shared<qvn::application::LogFailureCounter<>>();
    LogFailureNotice notice(failures, stream);

    notice("closed");
    notice("closed again");

    CHECK(failures->value() == 3);
}