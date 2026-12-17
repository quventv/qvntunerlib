#pragma once

#include <cstdint>
#include <optional>

#include "qvntuner/devices.hpp"
#include "qvntuner/events.hpp"
#include "qvntuner/guide.hpp"
#include "qvntuner/logo.hpp"
#include "qvntuner/selection.hpp"
#include "qvntuner/service.hpp"
#include "qvntuner/session.hpp"
#include "qvntuner/tuners.hpp"
#include "qvntuner/types.hpp"

namespace qvn::cabi {

/// @brief Gives the constants of the C interface for the enumerations of the C++ interface.
/// @details Each overload is a switch with no default label, so an enumerator added to the C++ interface stops the build until
/// the header and this table name it.
class ValueCodes final {
public:
    /// @brief Gets the `QVN_SERVICE_*` value of a kind of service.
    /// @param kind The kind.
    /// @return The constant.
    [[nodiscard]] std::uint32_t of(qvntuner::ServiceKind kind) const noexcept;

    /// @brief Gets the `QVN_VIDEO_*` value of a video codec.
    /// @param codec The codec.
    /// @return The constant.
    [[nodiscard]] std::uint32_t of(qvntuner::VideoCodec codec) const noexcept;

    /// @brief Gets the `QVN_AUDIO_*` value of an audio codec.
    /// @param codec The codec.
    /// @return The constant.
    [[nodiscard]] std::uint32_t of(qvntuner::AudioCodec codec) const noexcept;

    /// @brief Gets the `QVN_AUDIO_PURPOSE_*` value of the purpose of an audio stream.
    /// @param purpose The purpose.
    /// @return The constant.
    [[nodiscard]] std::uint32_t of(qvntuner::AudioPurpose purpose) const noexcept;

    /// @brief Gets the `QVN_SUBTITLE_*` value of the style of a subtitle stream.
    /// @param style The style.
    /// @return The constant.
    [[nodiscard]] std::uint32_t of(qvntuner::SubtitleStyle style) const noexcept;

    /// @brief Gets the `QVN_TELETEXT_*` value of the purpose of a teletext stream.
    /// @param purpose The purpose.
    /// @return The constant.
    [[nodiscard]] std::uint32_t of(qvntuner::TeletextPurpose purpose) const noexcept;

    /// @brief Gets the `QVN_LINEUP_*` value of the origin of the line-up.
    /// @param origin The origin.
    /// @return The constant.
    [[nodiscard]] std::uint32_t of(qvntuner::LineupOrigin origin) const noexcept;

    /// @brief Gets the `QVN_RUNNING_*` value of the running status of an event.
    /// @param status The status.
    /// @return The constant.
    [[nodiscard]] std::uint32_t of(qvntuner::RunningStatus status) const noexcept;

    /// @brief Gets the `QVN_SCAN_ORIGIN_*` value of what a scan was asked to visit.
    /// @param origin The origin.
    /// @return The constant.
    [[nodiscard]] std::uint32_t of(qvntuner::ScanOrigin origin) const noexcept;

    /// @brief Gets the `QVN_LOGO_*` value of a logo format.
    /// @param format The format.
    /// @return The constant.
    [[nodiscard]] std::uint32_t of(qvntuner::LogoFormat format) const noexcept;

    /// @brief Gets the `QVN_SCAN_*` value of the outcome of a scan.
    /// @param outcome The outcome.
    /// @return The constant.
    [[nodiscard]] std::uint32_t of(qvntuner::ScanOutcome outcome) const noexcept;

    /// @brief Gets the `QVN_REFRESH_*` value of the outcome of a refresh of the guide.
    /// @param outcome The outcome.
    /// @return The constant.
    [[nodiscard]] std::uint32_t of(qvntuner::GuideRefreshOutcome outcome) const noexcept;

    /// @brief Gets the `QVN_UNIT_*` value of the unit of a measure.
    /// @param unit The unit.
    /// @return The constant.
    [[nodiscard]] std::uint32_t of(qvntuner::SignalMeasure::Unit unit) const noexcept;

    /// @brief Gets the `QVN_STREAM_*` value of the end of a stream.
    /// @param end The end.
    /// @return The constant.
    [[nodiscard]] std::uint32_t of(qvntuner::StreamEnd end) const noexcept;

    /// @brief Gets the `QVN_DEVICE_*` value of the state of a device.
    /// @param state The value.
    /// @return The constant.
    [[nodiscard]] std::uint32_t of(qvntuner::DeviceState state) const noexcept;

    /// @brief Gets the `QVN_CONNECTION_*` value of the connection of a device.
    /// @param connection The value.
    /// @return The constant.
    [[nodiscard]] std::uint32_t of(qvntuner::DeviceConnection connection) const noexcept;

    /// @brief Gets the `QVN_TUNER_*` value of what holds a tuner.
    /// @param use The value.
    /// @return The constant.
    [[nodiscard]] std::uint32_t of(qvntuner::TunerUse use) const noexcept;

    /// @brief Gets the `QVN_DEVICE_CHANGE_*` value of what happened to a device.
    /// @param change The value.
    /// @return The constant.
    [[nodiscard]] std::uint32_t of(qvntuner::DeviceChange change) const noexcept;

    /// @brief Gets the `QVN_GUIDE_CHANGE_*` value of what happened to the guide.
    /// @param change The value.
    /// @return The constant.
    [[nodiscard]] std::uint32_t of(qvntuner::GuideChange change) const noexcept;

    /// @brief Gets the `QVN_LEASE_CHANGE_*` value of what happened to a lease.
    /// @param change The value.
    /// @return The constant.
    [[nodiscard]] std::uint32_t of(qvntuner::LeaseChange change) const noexcept;

    /// @brief Gets the `QVN_END_*` value of why a subscription ended.
    /// @param reason The value.
    /// @return The constant.
    [[nodiscard]] std::uint32_t of(qvntuner::EndReason reason) const noexcept;

    /// @brief Gets the `QVN_COMPONENT_*` value of a kind of component that a selector picks.
    /// @param kind The value.
    /// @return The constant.
    [[nodiscard]] std::uint32_t of(qvntuner::ComponentKind kind) const noexcept;

    /// @brief Gets the kind of component a `QVN_COMPONENT_*` value stands for.
    /// @param code The value a caller wrote.
    /// @return The kind, or nothing for a value the header does not name. It is derived from the table above, so a kind added to the
    /// C++ interface is found here once that table names it.
    [[nodiscard]] std::optional<qvntuner::ComponentKind> component_kind(std::uint32_t code) const noexcept;

    /// @brief Gets the `QVN_LOG_*` value of the level of a line.
    /// @param level The level.
    /// @return The constant.
    [[nodiscard]] std::uint32_t of(qvntuner::LogSink::Level level) const noexcept;
};

} // namespace qvn::cabi