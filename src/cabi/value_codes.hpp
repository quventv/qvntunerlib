#pragma once

#include <cstdint>

#include "qvntuner/guide.hpp"
#include "qvntuner/logo.hpp"
#include "qvntuner/service.hpp"
#include "qvntuner/session.hpp"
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

    /// @brief Gets the `QVN_LOG_*` value of the level of a line.
    /// @param level The level.
    /// @return The constant.
    [[nodiscard]] std::uint32_t of(qvntuner::LogSink::Level level) const noexcept;
};

} // namespace qvn::cabi