/// @file Measures what the count of waiting reads costs a read of the fan-out that finds its bytes waiting.
/// @details Nothing runs it: build with `-DQVN_BENCHMARKS=ON` and run `qvn_bench_fan_out`, in a Release build, with nothing else busy.
/// It writes the median of seven runs in nanoseconds for one read, for the real class and for two stand-ins of the same read that differ
/// only in how the count is kept: with atomic additions, as the class did, and with plain ones under the lock the read already holds.
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <mutex>
#include <vector>

#include "application/packet_fan_out.hpp"

namespace {

/// @brief How many runs the median is taken over.
constexpr std::size_t runs = 7;
/// @brief How many reads one run makes.
constexpr std::size_t reads_per_run = 2'000'000;

/// @brief Counts with atomic additions, as the fan-out did.
struct AtomicCount {
    /// @brief The count.
    std::atomic<unsigned> value{0};
    /// @brief Adds one.
    void up() { value.fetch_add(1); }
    /// @brief Takes one away.
    void down() { value.fetch_sub(1); }
};

/// @brief Counts with plain additions, which the lock of the read guards.
struct PlainCount {
    /// @brief The count.
    unsigned value = 0;
    /// @brief Adds one.
    void up() { ++value; }
    /// @brief Takes one away.
    void down() { --value; }
};

/// @brief The read of the fan-out with the count of waiting reads kept by `Count`.
/// @tparam Count The way the count is kept.
template <typename Count>
struct StandIn {
    /// @brief Takes what is pending.
    /// @param bytes Receives the bytes.
    /// @return The number of bytes read.
    std::size_t read(std::vector<std::uint8_t>& bytes)
    {
        std::unique_lock lock(mutex);
        count.up();
        arrived.wait_for(lock, std::chrono::milliseconds::zero(), [this] { return !pending.empty(); });
        count.down();
        bytes.clear();
        bytes.swap(pending);
        return bytes.size();
    }

    /// @brief Guards the pending bytes and the count.
    std::mutex mutex;
    /// @brief Signals pending bytes.
    std::condition_variable arrived;
    /// @brief The count of waiting reads.
    Count count;
    /// @brief The bytes a read takes.
    std::vector<std::uint8_t> pending;
};

/// @brief Times one run of a body that makes `reads_per_run` reads.
/// @tparam Body The callable that makes the reads.
/// @param body The body.
/// @return The nanoseconds of one read.
template <typename Body>
double nanoseconds_per_read(Body&& body)
{
    const auto begun = std::chrono::steady_clock::now();
    body();
    const auto spent = std::chrono::steady_clock::now() - begun;
    return static_cast<double>(std::chrono::duration_cast<std::chrono::nanoseconds>(spent).count()) / static_cast<double>(reads_per_run);
}

/// @brief Gives the median of the runs of a body.
/// @tparam Body The callable that makes the reads.
/// @param body The body.
/// @return The median nanoseconds of one read.
template <typename Body>
double median_of(Body&& body)
{
    std::array<double, runs> times{};
    for (double& each : times) { each = nanoseconds_per_read(body); }
    std::ranges::sort(times);
    return times[runs / 2];
}

/// @brief Makes the reads of a stand-in over a packet that waits each time.
/// @tparam Count The way the stand-in keeps its count.
/// @param sink Takes the bytes read, so that the reads are kept.
/// @return The median nanoseconds of one read.
template <typename Count>
double stand_in_median(std::size_t& sink)
{
    const std::vector<std::uint8_t> packet(188 * 8, 0x47);
    return median_of([&] {
        StandIn<Count> reader;
        std::vector<std::uint8_t> bytes;
        for (std::size_t at = 0; at < reads_per_run; ++at) {
            reader.pending = packet;
            sink += reader.read(bytes);
        }
    });
}

/// @brief Makes the reads of the real class over a packet published before each.
/// @param sink Takes the bytes read, so that the reads are kept.
/// @return The median nanoseconds of one read, with its publish.
double real_median(std::size_t& sink)
{
    const std::vector<std::uint8_t> packet(188 * 8, 0x47);
    return median_of([&] {
        qvn::application::PacketFanOut fan_out(std::size_t{1} << 20);
        const auto reader = fan_out.subscribe();
        std::vector<std::uint8_t> bytes;
        for (std::size_t at = 0; at < reads_per_run; ++at) {
            fan_out.publish(packet);
            static_cast<void>(reader->read_into(bytes, std::chrono::milliseconds::zero()));
            sink += bytes.size();
        }
    });
}

} // namespace

int main()
{
    std::size_t sink = 0;
    std::cout << "stand-in, atomic count: " << stand_in_median<AtomicCount>(sink) << " ns a read\n";
    std::cout << "stand-in, plain count:  " << stand_in_median<PlainCount>(sink) << " ns a read\n";
    std::cout << "PacketFanOut:           " << real_median(sink) << " ns a read, with its publish\n";
    // The sum keeps the reads from being removed.
    return sink == 0 ? 1 : 0;
}