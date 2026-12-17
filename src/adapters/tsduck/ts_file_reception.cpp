#include "adapters/tsduck/ts_file_reception.hpp"

#include <algorithm>
#include <condition_variable>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <stdexcept>
#include <vector>

#include "adapters/tsduck/ts_file_tuner.hpp"
#include "adapters/tsduck/tsduck_event_reader.hpp"
#include "adapters/tsduck/tsduck_service_filter.hpp"
#include "application/handled_exception.hpp"
#include "application/silent_diagnostics.hpp"
#include "tsTSPacket.h"

namespace qvn::adapters {

namespace {

constexpr std::size_t packets_per_read = 512;
// A program clock counts 27 million ticks a second.
constexpr std::uint64_t clock_rate = 27'000'000;
constexpr std::size_t pace_sample = 20'000;
constexpr std::uint64_t maximum_replay_rate = 1'000'000'000;

/// @brief Measures the pace of a recording from its first packets and rewinds it.
/// @param file The open recording.
/// @return The bits per second the replay runs at.
std::uint64_t sampled_pace(std::ifstream& file)
{
    std::vector<std::uint8_t> sample(pace_sample * ts::PKT_SIZE);
    file.read(reinterpret_cast<char*>(sample.data()), static_cast<std::streamsize>(sample.size()));
    const std::uint64_t pace = RecordingPace().bits_per_second({sample.data(), static_cast<std::size_t>(file.gcount())});
    file.clear();
    file.seekg(0);
    return pace;
}

} // namespace

TsFileMultiplexStream::TsFileMultiplexStream(std::filesystem::path recording, application::PacketFanOut& packets,
    const application::ReceptionParts& parts, std::size_t tuner, std::shared_ptr<application::StreamDiagnostic> diagnostic)
    : TsFileMultiplexStream(std::move(recording), stream_output(packets, parts, tuner, std::move(diagnostic)))
{
}

TsFileMultiplexStream::TsFileMultiplexStream(std::filesystem::path recording, StreamOutput output)
    : recording_(std::move(recording)), output_(std::move(output))
{
}

TsFileMultiplexStream::~TsFileMultiplexStream()
{
    stop();
}

std::uint64_t RecordingPace::bits_per_second(std::span<const std::uint8_t> packets) const
{
    std::map<ts::PID, std::pair<std::uint64_t, std::size_t>> first;
    const auto complete = std::min(packets.size() / ts::PKT_SIZE, pace_sample);
    for (std::size_t index = 0; index < complete; ++index) {
        const auto at = index * ts::PKT_SIZE;
        ts::TSPacket packet;
        std::copy_n(packets.begin() + static_cast<std::ptrdiff_t>(at), ts::PKT_SIZE, packet.b);
        if (!packet.hasValidSync() || !packet.hasPCR()) {
            continue;
        }
        const std::uint64_t clock = packet.getPCR();
        const auto [seen, added] = first.try_emplace(packet.getPID(), clock, at);
        if (!added && clock > seen->second.first) {
            const std::uint64_t bits = (at - seen->second.second) * 8;
            const std::uint64_t pace = bits * clock_rate / (clock - seen->second.first);
            return pace == 0 || pace > maximum_replay_rate ? fallback_bits_per_second : pace;
        }
    }
    return fallback_bits_per_second;
}

std::expected<void, application::TunerError> TsFileMultiplexStream::start(const domain::Multiplex& multiplex)
{
    stop();
    // Only the lock is asked: no service read can warn.
    if (const auto locked = TsFileTuner(recording_, std::make_shared<application::SilentDiagnostics>()).tune(multiplex, nullptr); !locked) {
        return locked;
    }

    replaying_ = std::jthread([this](std::stop_token stop) { run(stop); });
    return {};
}

void TsFileMultiplexStream::run(std::stop_token stop)
{
    bool failed = false;
    std::string cause;
    try { replay(stop); } catch (...) {
        failed = true;
        cause = application::HandledException().text();
    }
    try { output_.end(); } catch (...) {
        failed = true;
        cause = application::HandledException().text();
    }
    if (!output_.diagnostic) { return; }
    if (failed || !stop.stop_requested()) { output_.diagnostic->failed(application::TunerError::failed, cause); }
    else { output_.diagnostic->ended(); }
}

void TsFileMultiplexStream::replay(const std::stop_token& stop)
{
    std::ifstream file(recording_, std::ios::binary);
    const std::uint64_t pace = sampled_pace(file);
    std::vector<std::uint8_t> buffer(packets_per_read * ts::PKT_SIZE);
    TsduckEventReader guide(output_.event, output_.time);
    output_.signal(application::SignalReading{true, std::nullopt, std::nullopt});
    auto due = std::chrono::steady_clock::now();
    std::mutex delay_mutex;
    std::condition_variable_any delay;
    std::unique_lock wait(delay_mutex);
    bool rewound_without_packets = false;
    while (!stop.stop_requested()) {
        file.read(reinterpret_cast<char*>(buffer.data()), static_cast<std::streamsize>(buffer.size()));
        const std::size_t whole = static_cast<std::size_t>(file.gcount()) / ts::PKT_SIZE * ts::PKT_SIZE;
        if (whole == 0) {
            // Rewind once; without a whole packet there is no progress.
            if (rewound_without_packets || file.bad()) { return; }
            rewound_without_packets = true;
            file.clear();
            if (!file.seekg(0)) { return; }
            continue;
        }
        rewound_without_packets = false;
        const std::span<const std::uint8_t> read(buffer.data(), whole);
        guide.read(read);
        output_.packets(read);
        due = std::max(due, std::chrono::steady_clock::now());
        due += std::chrono::microseconds(whole * 8 * 1'000'000 / pace);
        delay.wait_until(wait, stop, due, [] { return false; });
    }
}
void TsFileMultiplexStream::stop() noexcept
{
    if (replaying_.joinable()) {
        replaying_.request_stop();
        replaying_.join();
    }
}

TsFileReception::TsFileReception(std::filesystem::path recording, const application::ReceptionParts& parts,
    std::shared_ptr<application::StreamDiagnostic> diagnostic)
    : recording_(std::move(recording)), parts_(parts), diagnostic_(std::move(diagnostic))
{
}

std::unique_ptr<application::MultiplexStream> TsFileReception::stream(std::size_t tuner, application::PacketFanOut& packets)
{
    if (tuner != 0) { throw std::out_of_range("TSDuck tuner index"); }
    return std::make_unique<TsFileMultiplexStream>(recording_, packets, parts_, tuner, diagnostic_);
}

std::unique_ptr<application::ServiceFilter> TsFileReception::filter(domain::ServiceId service)
{
    return std::make_unique<TsduckServiceFilter>(service);
}

} // namespace qvn::adapters
