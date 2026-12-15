#pragma once

#include <cstdint>
#include <optional>

#include "application/lineup_source.hpp"
#include "application/teletext/teletext_sessions.hpp"

namespace qvn::application::teletext {

/// @brief Finds the PID of the teletext of a channel in the line-up the host serves.
/// @details A channel carries teletext when its programme map was read and lists a teletext stream; the first such stream, in the order of
/// the packet identifiers, is the one a session reads. A channel the line-up does not hold, one whose programme map was not read and one
/// that lists no teletext stream have none; the second is told apart by `described`, so that its stream may say what the line-up does not.
class LineupTeletextPids final : public TeletextPidSource {
public:
    /// @brief Binds the line-up.
    /// @param lineup The line-up served; it must outlive this object.
    explicit LineupTeletextPids(const LineupSource& lineup) noexcept : lineup_(lineup) {}

    /// @inheritdoc
    [[nodiscard]] bool lists(std::uint32_t channel) const override;

    /// @inheritdoc
    [[nodiscard]] bool described(std::uint32_t channel) const override;

    /// @inheritdoc
    [[nodiscard]] std::optional<std::uint16_t> pid_of(std::uint32_t channel) const override;

private:
    const LineupSource& lineup_;
};

} // namespace qvn::application::teletext