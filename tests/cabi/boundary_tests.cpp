#include <mutex>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "cabi/boundary.hpp"

using qvn::cabi::Boundary;

namespace {

/// @brief Keeps the lines the boundary writes.
class CollectingSink final : public qvntuner::LogSink {
public:
    /// @inheritdoc
    void write(Level level, std::string_view message) noexcept override
    {
        const std::scoped_lock lock(mutex);
        lines.emplace_back(level, std::string(message));
    }

    /// @brief Guards the lines.
    std::mutex mutex;
    /// @brief The lines written, in order.
    std::vector<std::pair<Level, std::string>> lines;
};

} // namespace

TEST_CASE("An operation that answers is not touched", "[cabi][boundary]")
{
    CHECK(Boundary().run("probe", []() -> qvn_status { return QVN_STATUS_TUNER_BUSY; }) == QVN_STATUS_TUNER_BUSY);
    CHECK(Boundary().run("probe", []() -> qvn_status { return QVN_STATUS_OK; }) == QVN_STATUS_OK);
}

TEST_CASE("Running out of memory is a status of its own and writes no line", "[cabi][boundary]")
{
    CollectingSink sink;

    const auto status = Boundary(&sink).run("probe", []() -> qvn_status { throw std::bad_alloc(); });

    CHECK(status == QVN_STATUS_OUT_OF_MEMORY);
    CHECK(sink.lines.empty());
}

TEST_CASE("An exception becomes a fault, and the line names the operation and the type but not the message", "[cabi][boundary]")
{
    CollectingSink sink;

    const auto status = Boundary(&sink).run("scan start", []() -> qvn_status { throw std::runtime_error("private detail"); });

    CHECK(status == QVN_STATUS_INTERNAL_FAULT);
    REQUIRE(sink.lines.size() == 1);
    CHECK(sink.lines[0].first == qvntuner::LogSink::Level::error);
    CHECK(sink.lines[0].second.contains("scan start"));
    CHECK(sink.lines[0].second.contains("runtime_error"));
    CHECK_FALSE(sink.lines[0].second.contains("private detail"));
}

TEST_CASE("A value that is not an exception becomes a fault with its own line", "[cabi][boundary]")
{
    CollectingSink sink;

    const auto status = Boundary(&sink).run("guide reading", []() -> qvn_status { throw 42; });

    CHECK(status == QVN_STATUS_INTERNAL_FAULT);
    REQUIRE(sink.lines.size() == 1);
    CHECK(sink.lines[0].second.contains("guide reading"));
    CHECK(sink.lines[0].second.contains("not an exception"));
}

TEST_CASE("Without a sink a fault is still answered", "[cabi][boundary]")
{
    CHECK(Boundary().run("probe", []() -> qvn_status { throw std::logic_error("x"); }) == QVN_STATUS_INTERNAL_FAULT);
    CHECK(Boundary(nullptr).run("probe", []() -> qvn_status { throw 1; }) == QVN_STATUS_INTERNAL_FAULT);
}