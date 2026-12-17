#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <thread>

#include "adapters/tsduck/stream_output.hpp"
#include "application/device_inventory.hpp"
#include "application/guide_store.hpp"
#include "application/reception.hpp"
#include "application/reception_parts.hpp"
#include "application/signal_board.hpp"

namespace qvn::adapters {

/// @brief Derives the rate a recording is replayed at from its clock references.
class RecordingPace final {
public:
    /// @brief Replay rate when the recording has no clock.
    static constexpr std::uint64_t fallback_bits_per_second = 20'000'000;

    /// @brief Derives packet rate from the first two clock references of one PID.
    /// @param packets Whole 188-byte packets from the start of a recording.
    /// @return Bits per second, or `fallback_bits_per_second` when clocks are insufficient or imply over 1 Gbit/s.
    [[nodiscard]] std::uint64_t bits_per_second(std::span<const std::uint8_t> packets) const;
};

/// @brief Replays a transport stream continuously at its recorded pace.
class TsFileMultiplexStream final : public application::MultiplexStream {
public:
    /// @brief Initializes a stream over a file.
    /// @param recording The transport stream of one multiplex.
    /// @param packets The fan-out the packets are published to; it outlives this object.
    /// @param parts What the replay feeds; each member must outlive this object.
    /// @param tuner The index the board knows this tuner by.
    TsFileMultiplexStream(std::filesystem::path recording, application::PacketFanOut& packets, const application::ReceptionParts& parts,
        std::size_t tuner, std::shared_ptr<application::StreamDiagnostic> diagnostic = {});

    /// @brief Makes a replay with callbacks that receive its output.
    TsFileMultiplexStream(std::filesystem::path recording, StreamOutput output);

    ~TsFileMultiplexStream() override;

    /// @brief Starts replaying.
    /// @param multiplex Ignored: a recording holds one multiplex.
    /// @return Nothing once the replay runs, or why the recording cannot be locked.
    [[nodiscard]] std::expected<void, application::TunerError> start(const domain::Multiplex& multiplex) override;

    /// @brief Stops replaying and waits for the replay to end.
    void stop() noexcept override;

private:
    /// @brief Runs on the replay thread: replays, ends the stream and says how it ended.
    /// @param stop The request to stop.
    void run(std::stop_token stop);

    /// @brief Reads the recording over and over at its pace until a stop is requested.
    /// @param stop The request to stop.
    /// @exception std::exception A consumer or the reading failed.
    void replay(const std::stop_token& stop);

    std::filesystem::path recording_;
    StreamOutput output_;
    std::jthread replaying_;
};

/// @brief Makes the receptions of tuners that replay one recording.
class TsFileReception final : public application::ReceptionFactory {
public:
    /// @brief Initializes the factory.
    /// @param recording The transport stream of one multiplex.
    /// @param parts What the receptions feed; each member must outlive this object.
    TsFileReception(std::filesystem::path recording, const application::ReceptionParts& parts,
        std::shared_ptr<application::StreamDiagnostic> diagnostic = {});

    /// @inheritdoc
    [[nodiscard]] std::unique_ptr<application::MultiplexStream> stream(std::size_t tuner, application::PacketFanOut& packets) override;

    /// @inheritdoc
    [[nodiscard]] std::unique_ptr<application::ServiceFilter> filter(domain::ServiceId service) override;

private:
    std::filesystem::path recording_;
    application::ReceptionParts parts_;
    std::shared_ptr<application::StreamDiagnostic> diagnostic_;
};

/// @brief Lists the one tuner a recording stands for.
class TsFileInventory final : public application::DeviceInventory {
public:
    /// @inheritdoc
    [[nodiscard]] std::expected<std::vector<application::TunerDevice>, application::TunerError> list() const override
    {
        return std::vector<application::TunerDevice>{{"Emulated tuner", "recording", {}}};
    }

    /// @inheritdoc
    [[nodiscard]] std::optional<std::size_t> device_of_tuner(std::size_t tuner, std::span<const application::TunerDevice> listed) const override
    {
        return tuner == 0 && !listed.empty() ? std::optional<std::size_t>(0) : std::nullopt;
    }
};

} // namespace qvn::adapters
