#include <chrono>
#include <memory>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <spdlog/logger.h>

#include "session/stream_registry.hpp"

using namespace std::chrono_literals;
using qvn::application::StreamEnd;
using qvn::session::OpenStream;
using qvn::session::StreamRegistry;

namespace {

/// @brief A stream that gives one byte a read and counts how many of its kind are alive.
class CountedStream final : public qvn::application::ChannelStream {
public:
    explicit CountedStream(int& alive) : alive_(alive) { ++alive_; }
    ~CountedStream() override { --alive_; }

    std::expected<std::vector<std::uint8_t>, StreamEnd> read(std::chrono::milliseconds) override { return std::vector<std::uint8_t>{7}; }

private:
    int& alive_;
};

std::shared_ptr<OpenStream> held(int& alive)
{
    return std::make_shared<OpenStream>(std::make_unique<CountedStream>(alive), std::make_shared<spdlog::logger>("registry-test"));
}

} // namespace

TEST_CASE("Closing every stream of the registry closes the ones it holds and leaves a forgotten one open", "[session][registry]")
{
    int alive = 0;
    StreamRegistry registry;
    const auto kept = held(alive);
    const auto forgotten = held(alive);
    registry.add(kept);
    registry.add(forgotten);
    registry.forget(forgotten);

    registry.close_all();

    CHECK(alive == 1);
    CHECK(kept->read(1ms).error() == StreamEnd::source_ended);
    CHECK(forgotten->read(1ms).value() == std::vector<std::uint8_t>{7});
}

TEST_CASE("A stream that is destroyed leaves the registry, and closing afterwards touches nothing that was freed", "[session][registry]")
{
    int alive = 0;
    StreamRegistry registry;
    {
        const auto stream = held(alive);
        registry.add(stream);
        registry.forget(stream);
    }
    registry.add(held(alive));
    {
        const auto passing = held(alive);
        registry.add(passing);
    }

    CHECK(alive == 0);
    registry.close_all();
    registry.close_all();
    registry.forget(held(alive));
    CHECK(alive == 0);
}

TEST_CASE("A close is quick however long the wait of the reader", "[session][registry]")
{
    int alive = 0;
    const auto stream = held(alive);
    stream->close();

    const auto began = std::chrono::steady_clock::now();
    const auto read = stream->read(30s);

    CHECK(std::chrono::steady_clock::now() - began < 1s);
    CHECK(read.error() == StreamEnd::source_ended);
    CHECK(alive == 0);
}