#pragma once

#include <chrono>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "application/channel_streams.hpp"
#include "application/device_inventory.hpp"
#include "application/guide_source.hpp"
#include "application/lineup_source.hpp"
#include "application/recording_leases.hpp"
#include "application/scan_control.hpp"
#include "application/signal_board.hpp"

namespace qvn::delivery::testing {

/// @brief The identifier of the lease the fake hands out.
inline constexpr std::string_view lease_id = "0123456789abcdef0123456789abcdef";
/// @brief The token the frontends are configured with.
inline constexpr std::string_view token = "fuzz-only-token!";

/// @brief A guide of nothing.
class Guide final : public application::GuideSource {
public:
    /// @inheritdoc
    std::string document() const override { return "<tv/>"; }
};

/// @brief A line-up of one channel whose name needs escaping.
class Lineup final : public application::LineupSource {
public:
    /// @inheritdoc
    std::vector<application::NumberedService> services() const override
    {
        return {{{1, 1, domain::ServiceId(1), std::nullopt, "A & \"B\""}, 1}};
    }
    /// @inheritdoc
    application::LineupOrigin origin() const override { return application::LineupOrigin::scanned; }
};

/// @brief Starts a scan on every second request and refuses the others as busy, so that both answers are reached.
class Scans final : public application::ScanControl {
public:
    /// @inheritdoc
    std::expected<void, application::ScanStartError> start() override
    {
        if (++starts_ % 2 == 0) { return {}; }
        return std::unexpected(application::ScanStartError::tuner_busy);
    }
    /// @inheritdoc
    void request_stop() noexcept override {}
    /// @inheritdoc
    application::ScanStatus status() const override { return {}; }

private:
    /// @brief How many starts were asked.
    unsigned starts_ = 0;
};

/// @brief An inventory of one device.
class Devices final : public application::DeviceInventory {
public:
    /// @inheritdoc
    std::expected<std::vector<application::TunerDevice>, application::TunerError> list() const override { return std::vector<application::TunerDevice>{{"Fake", "", {"DVB-T"}}}; }
};

/// @brief A stream of one packet and then the end of the source.
class Packet final : public application::ChannelStream {
public:
    /// @inheritdoc
    std::expected<std::vector<std::uint8_t>, application::StreamEnd> read(std::chrono::milliseconds) override
    {
        if (sent_) {
            return std::unexpected(application::StreamEnd::source_ended);
        }
        sent_ = true;
        return std::vector<std::uint8_t>(188, 0x47);
    }

private:
    /// @brief Whether the packet was given.
    bool sent_ = false;
};

/// @brief Opens a stream of one packet for the first channel and refuses the others.
class Viewers final : public application::ChannelStreams {
public:
    /// @inheritdoc
    std::expected<std::unique_ptr<application::ChannelStream>, application::ChannelOpenError> open(std::uint32_t channel) override
    {
        if (channel != 1) {
            return std::unexpected(application::ChannelOpenError::unknown_channel);
        }
        return std::make_unique<Packet>();
    }
};

/// @brief Hands out the lease of the first channel and opens streams of one packet over it.
class Recordings final : public application::RecordingLeases {
public:
    /// @inheritdoc
    bool available() const noexcept override { return true; }
    /// @inheritdoc
    std::expected<application::RecordingLease, application::ChannelOpenError> take(std::uint32_t channel) override
    {
        if (channel != 1) {
            return std::unexpected(application::ChannelOpenError::unknown_channel);
        }
        return application::RecordingLease{std::string(lease_id), channel, 0};
    }
    /// @inheritdoc
    std::expected<void, application::ChannelOpenError> release(std::string_view) override { return {}; }
    /// @inheritdoc
    std::vector<application::RecordingLease> list() override { return {{std::string(lease_id), 1, 0}}; }
    /// @inheritdoc
    std::expected<std::unique_ptr<application::ChannelStream>, application::ChannelOpenError> open(std::uint32_t channel, std::string_view id) override
    {
        if (id != lease_id) {
            return std::unexpected(application::ChannelOpenError::lease_unknown);
        }
        if (channel != 1) {
            return std::unexpected(application::ChannelOpenError::lease_channel_mismatch);
        }
        return std::make_unique<Packet>();
    }
};

} // namespace qvn::delivery::testing
