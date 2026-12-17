#include "delivery/deadline_stream.hpp"

#include <chrono>
#include <cstdint>
#include <expected>
#include <future>
#include <memory>
#include <stdexcept>
#include <vector>

#include <catch2/catch_test_macros.hpp>

using namespace std::chrono_literals;
using qvn::application::ChannelStream;
using qvn::application::StreamEnd;
using qvn::delivery::DeadlineStream;

namespace {

/// @brief A stream that gives one byte and tells when it is destroyed.
class Held final : public ChannelStream {
public:
    /// @brief Makes a stream.
    /// @param gone Is set when the stream is destroyed.
    explicit Held(std::promise<void>& gone) : gone_(gone) {}
    /// @brief Tells that the stream is gone.
    ~Held() override { gone_.set_value(); }
    /// @inheritdoc
    std::expected<std::vector<std::uint8_t>, StreamEnd> read(std::chrono::milliseconds) override
    {
        return std::vector<std::uint8_t>{0x47};
    }

private:
    /// @brief Is set when the stream is destroyed.
    std::promise<void>& gone_;
};

/// @brief Makes deadline streams over a held stream and tells when it is released.
struct Fixture {
    /// @brief Is set when the held stream is destroyed.
    std::promise<void> gone;
    /// @brief Becomes ready when the held stream is destroyed.
    std::future<void> released = gone.get_future();

    /// @brief Makes a deadline stream over a held stream.
    /// @param deadline How long a write may last.
    /// @return The stream.
    [[nodiscard]] std::unique_ptr<DeadlineStream> stream(std::chrono::milliseconds deadline)
    {
        return std::make_unique<DeadlineStream>(std::make_unique<Held>(gone), deadline);
    }

    /// @brief Tells whether the held stream was destroyed.
    /// @return `true` if it was; otherwise `false`.
    [[nodiscard]] bool is_released() { return released.wait_for(0ms) == std::future_status::ready; }
};

} // namespace

TEST_CASE("A write that outlasts the deadline releases the stream while it is still blocked", "[delivery][deadline]")
{
    Fixture fixture;
    const auto stream = fixture.stream(30ms);
    bool released_during_write = false;

    const bool written = stream->write([&] {
        released_during_write = fixture.released.wait_for(5s) == std::future_status::ready;
        return true;
    });

    CHECK(released_during_write);
    CHECK_FALSE(written);
    CHECK(stream->expired());
    CHECK_FALSE(stream->read(1ms).has_value());
    bool called = false;
    CHECK_FALSE(stream->write([&] { called = true; return true; }));
    CHECK_FALSE(called);
}

TEST_CASE("Writes inside the deadline and the pauses between them never release the stream", "[delivery][deadline]")
{
    Fixture fixture;
    // Long deadline; the proof is that none is armed.
    const auto stream = fixture.stream(10s);

    for (int index = 0; index < 50; ++index) {
        REQUIRE(stream->write([] { return true; }));
        REQUIRE_FALSE(stream->armed());
    }

    CHECK_FALSE(fixture.is_released());
    CHECK_FALSE(stream->expired());
    CHECK(stream->read(1ms).has_value());
    CHECK(stream->write([] { return true; }));
}

TEST_CASE("A refused or throwing write disarms the deadline and keeps the stream for its owner", "[delivery][deadline]")
{
    Fixture fixture;
    const auto stream = fixture.stream(10s);

    CHECK_FALSE(stream->write([] { return false; }));
    CHECK_FALSE(stream->armed());
    CHECK_THROWS_AS(static_cast<void>(stream->write([]() -> bool { throw std::runtime_error("peer"); })), std::runtime_error);
    CHECK_FALSE(stream->armed());
    CHECK_FALSE(fixture.is_released());

    stream->release();
    stream->release();
    CHECK(fixture.is_released());
    CHECK_FALSE(stream->expired());
}

TEST_CASE("A deadline is armed for a write in flight and for nothing else", "[delivery][deadline]")
{
    Fixture fixture;
    const auto stream = fixture.stream(10s);
    CHECK_FALSE(stream->armed());

    bool armed_during = false;
    REQUIRE(stream->write([&] { armed_during = stream->armed(); return true; }));

    CHECK(armed_during);
    CHECK_FALSE(stream->armed());
}

TEST_CASE("Dropping a stream with no write in flight releases it at once", "[delivery][deadline]")
{
    Fixture fixture;

    fixture.stream(1h).reset();

    CHECK(fixture.is_released());
}
