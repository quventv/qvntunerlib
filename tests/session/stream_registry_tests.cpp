#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/discard.hpp"
#include "../support/eventually.hpp"
#include "domain/transport_packet.hpp"
#include "precondition_trap.hpp"
#include "recording_diagnostics.hpp"
#include "session/stream_registry.hpp"

using namespace std::chrono_literals;
using qvn::application::StreamEnd;
using qvn::session::OpenStream;
using qvn::session::StreamRegistry;

namespace {

/// @brief A stream that gives one byte a read and counts how many of its kind are alive.
class CountedStream final : public qvn::application::ChannelStream {
public:
    /// @brief Counts itself alive.
    /// @param alive The count.
    explicit CountedStream(int& alive) : alive_(alive) { ++alive_; }
    /// @brief Counts itself gone.
    ~CountedStream() override { --alive_; }

    /// @inheritdoc
    std::expected<std::vector<std::uint8_t>, StreamEnd> read(std::chrono::milliseconds) override { return std::vector<std::uint8_t>{7}; }

private:
    /// @brief The count of streams alive.
    int& alive_;
};

/// @brief A stream whose every read succeeds and gives no byte.
class EmptyStream final : public qvn::application::ChannelStream {
public:
    /// @inheritdoc
    std::expected<std::vector<std::uint8_t>, StreamEnd> read(std::chrono::milliseconds) override { return std::vector<std::uint8_t>{}; }
};

/// @brief Opens a counted stream.
/// @param alive The count of streams alive.
/// @return The open stream.
std::shared_ptr<OpenStream> held(int& alive)
{
    return std::make_shared<OpenStream>(std::make_unique<CountedStream>(alive), std::make_shared<qvn::testing::RecordingDiagnostics>());
}

/// @brief A stream that gives the packets it was given in one read, then waits until it is interrupted.
class ScriptedStream final : public qvn::application::ChannelStream {
public:
    /// @brief Takes the script.
    /// @param packets How many packets the first read gives.
    /// @param throws Whether a read throws.
    /// @param parked Counts the reads that are waiting; owned by the case.
    explicit ScriptedStream(std::size_t packets, bool throws = false, std::atomic<std::size_t>* parked = nullptr) : packets_(packets), throws_(throws), parked_(parked) {}

    /// @inheritdoc
    std::expected<std::vector<std::uint8_t>, StreamEnd> read(std::chrono::milliseconds wait) override
    {
        std::vector<std::uint8_t> bytes;
        const auto read = read_into(bytes, wait);
        if (!read) { return std::unexpected(read.error()); }
        return bytes;
    }

    /// @inheritdoc
    std::expected<void, StreamEnd> read_into(std::vector<std::uint8_t>& bytes, std::chrono::milliseconds wait) override
    {
        if (throws_) { throw std::runtime_error("the tuner went away"); }
        std::unique_lock lock(mutex_);
        if (parked_ != nullptr) { ++*parked_; }
        arrived_.wait_for(lock, wait, [this] { return packets_ != 0 || interrupted_; });
        if (interrupted_) { return std::unexpected(StreamEnd::source_ended); }
        if (packets_ == 0) { return std::unexpected(StreamEnd::idle); }
        bytes.assign(packets_ * 188, 0x47);
        for (std::size_t packet = 0; packet < packets_; ++packet) { bytes[packet * 188 + 1] = static_cast<std::uint8_t>(packet); }
        packets_ = 0;
        return {};
    }

    /// @inheritdoc
    void interrupt() noexcept override
    {
        {
            const std::scoped_lock lock(mutex_);
            interrupted_ = true;
        }
        arrived_.notify_all();
    }

private:
    /// @brief Guards the packets and the interruption.
    std::mutex mutex_;
    /// @brief Signals that packets arrived or the stream was interrupted.
    std::condition_variable arrived_;
    /// @brief How many packets the next read gives.
    std::size_t packets_;
    /// @brief Whether a read throws.
    bool throws_;
    /// @brief Counts the reads that are waiting.
    std::atomic<std::size_t>* parked_;
    /// @brief Whether the stream was interrupted.
    bool interrupted_ = false;
};

/// @brief Opens a scripted stream.
/// @param packets How many packets the first read gives.
/// @param throws Whether a read throws.
/// @return The open stream.
std::shared_ptr<OpenStream> scripted(std::size_t packets, bool throws = false)
{
    return std::make_shared<OpenStream>(std::make_unique<ScriptedStream>(packets, throws), std::make_shared<qvn::testing::RecordingDiagnostics>());
}

/// @brief A stream that answers its reads from a list and keeps the `read_into` the base class gives.
class AnsweringStream final : public qvn::application::ChannelStream {
public:
    /// @brief What a read answers.
    using Answer = std::expected<std::vector<std::uint8_t>, StreamEnd>;

    /// @brief Takes the answers.
    /// @param answers The answers, in order.
    explicit AnsweringStream(std::vector<Answer> answers) : answers_(std::move(answers)) {}

    /// @inheritdoc
    Answer read(std::chrono::milliseconds) override
    {
        if (next_ == answers_.size()) { return std::unexpected(StreamEnd::source_ended); }
        return answers_[next_++];
    }

private:
    /// @brief The answers.
    std::vector<Answer> answers_;
    /// @brief The answer the next read gives.
    std::size_t next_ = 0;
};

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

TEST_CASE("A close returns a parked reader at once, however long its wait", "[session][registry]")
{
    std::atomic<std::size_t> parked{0};
    const auto stream = std::make_shared<OpenStream>(std::make_unique<ScriptedStream>(0, false, &parked), std::make_shared<qvn::testing::RecordingDiagnostics>());
    std::expected<std::vector<std::uint8_t>, StreamEnd> result;
    std::jthread reader([&] { result = stream->read(30s); });
    REQUIRE(qvn::testing::eventually([&] { return parked.load() > 0; }));

    stream->close();
    reader.join();

    REQUIRE_FALSE(result);
    CHECK(result.error() == StreamEnd::source_ended);
}

TEST_CASE("A read after the close gives the end of the source and does not wait", "[session][registry]")
{
    int alive = 0;
    const auto stream = held(alive);
    stream->close();

    const auto read = stream->read(30s);

    CHECK(read.error() == StreamEnd::source_ended);
    CHECK(alive == 0);
}

TEST_CASE("Bytes that do not fit the buffer of the caller come with the next read, in whole packets", "[session][registry]")
{
    const auto stream = scripted(3);
    std::vector<std::uint8_t> buffer(400);

    const auto first = stream->read(buffer, 1s);
    REQUIRE(first);
    CHECK(*first == 376);
    CHECK(buffer[1] == 0);
    CHECK(buffer[189] == 1);
    const auto second = stream->read(buffer, 1s);
    REQUIRE(second);
    CHECK(*second == 188);
    CHECK(buffer[1] == 2);
    const auto idle = stream->read(buffer, 1ms);
    REQUIRE_FALSE(idle);
    CHECK(idle.error() == StreamEnd::idle);
}

TEST_CASE("A buffer that holds a single packet gets one packet a read", "[session][registry]")
{
    const auto stream = scripted(2);
    std::vector<std::uint8_t> buffer(188);

    CHECK(stream->read(buffer, 1s).value() == 188);
    CHECK(buffer[1] == 0);
    CHECK(stream->read(buffer, 1s).value() == 188);
    CHECK(buffer[1] == 1);
}

TEST_CASE("A source that answers a read with no byte gives an idle read, again and again, and is not closed by it", "[session][registry]")
{
    const auto stream = std::make_shared<OpenStream>(std::make_unique<EmptyStream>(), std::make_shared<qvn::testing::RecordingDiagnostics>());
    std::vector<std::uint8_t> buffer(188);

    for (int round = 0; round < 3; ++round) {
        const auto read = stream->read(buffer, 1ms);
        REQUIRE_FALSE(read);
        CHECK(read.error() == StreamEnd::idle);
    }
    CHECK(stream->copied_bytes() == 0);
    const auto allocating = stream->read(1ms);
    REQUIRE_FALSE(allocating);
    CHECK(allocating.error() == StreamEnd::idle);
}

TEST_CASE("The allocating read gives what the buffered one kept back", "[session][registry]")
{
    const auto stream = scripted(3);
    std::vector<std::uint8_t> buffer(188);
    REQUIRE(stream->read(buffer, 1s));

    const auto rest = stream->read(1s);

    REQUIRE(rest);
    CHECK(rest->size() == 376);
    CHECK((*rest)[1] == 1);
}

TEST_CASE("A buffer smaller than a transport packet is a violation of the precondition", "[session][registry]")
{
    const qvn::testing::PreconditionTrap trap;
    const auto stream = scripted(1);
    std::vector<std::uint8_t> buffer(187);

    CHECK_THROWS_AS(qvn::testing::discard(stream->read(buffer, 1ms)), qvn::testing::PreconditionViolation);
}

TEST_CASE("A read after a read that threw does not touch the stream that was dropped", "[session][registry]")
{
    const auto stream = scripted(1, true);
    std::vector<std::uint8_t> buffer(188);

    const auto first = stream->read(buffer, 1s);
    const auto second = stream->read(buffer, 1s);

    REQUIRE_FALSE(first);
    CHECK(first.error() == StreamEnd::source_ended);
    REQUIRE_FALSE(second);
    CHECK(second.error() == StreamEnd::source_ended);
}

TEST_CASE("Each byte given out is copied once from the buffer of the stream to the buffer of the caller", "[session][registry]")
{
    const auto stream = scripted(3);
    std::vector<std::uint8_t> small(qvn::domain::transport_packet_size * 2);
    std::vector<std::uint8_t> large(qvn::domain::transport_packet_size * 64);

    const auto first = stream->read(small, 1s);
    const auto second = stream->read(large, 1s);

    REQUIRE(first);
    REQUIRE(second);
    CHECK(*first + *second == 188 * 3);
    CHECK(stream->copied_bytes() == *first + *second);
}

TEST_CASE("The allocating read gives at most the size of its own buffer", "[session][registry]")
{
    const auto stream = scripted(OpenStream::allocating_read_size / 188 + 4);

    const auto first = stream->read(1s);
    const auto second = stream->read(1s);

    REQUIRE(first);
    REQUIRE(second);
    CHECK(first->size() == OpenStream::allocating_read_size);
    CHECK(second->size() == 4 * 188);
}

TEST_CASE("A stream that gives data, then nothing, then other data gives each byte once", "[session][registry]")
{
    std::vector<AnsweringStream::Answer> answers;
    answers.emplace_back(std::vector<std::uint8_t>(188, 1));
    answers.emplace_back(std::unexpected(StreamEnd::idle));
    answers.emplace_back(std::vector<std::uint8_t>(188, 2));
    const auto stream = std::make_shared<OpenStream>(std::make_unique<AnsweringStream>(std::move(answers)), std::make_shared<qvn::testing::RecordingDiagnostics>());
    std::vector<std::uint8_t> buffer(188);

    const auto first = stream->read(buffer, 1s);
    const auto idle = stream->read(buffer, 1ms);
    const auto third = stream->read(buffer, 1s);

    REQUIRE(first);
    CHECK(*first == 188);
    REQUIRE_FALSE(idle);
    CHECK(idle.error() == StreamEnd::idle);
    REQUIRE(third);
    CHECK(*third == 188);
    CHECK(buffer.front() == 2);
}
