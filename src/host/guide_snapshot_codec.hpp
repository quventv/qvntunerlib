#pragma once

#include <chrono>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "application/guide_persistence.hpp"
#include "application/guide_store.hpp"
#include "host/snapshot_log.hpp"

namespace qvn::host {

/// @brief What a snapshot of the guide may hold; the defaults are the limits of the host.
struct GuideSnapshotLimits {
    /// @brief The largest snapshot read or written, so that a damaged or hostile file cannot fill the memory of the host.
    std::size_t bytes = std::size_t{64} * 1024 * 1024;
    /// @brief The most events a snapshot holds, the capacity of the guide store of the host.
    std::size_t events = application::guide_event_capacity;
    /// @brief The longest text of a title or a description, far above what a broadcast event carries.
    std::size_t text = 65'536;
    /// @brief The most genres, ratings or components of one event, more than any descriptor loop holds.
    std::size_t entries = 256;
};

/// @brief The text of a snapshot with the events it leaves out.
struct GuideSnapshotText {
    /// @brief The text.
    std::string text;
    /// @brief The events not written because the text passed the limit of bytes.
    std::size_t omitted;
};

/// @brief Turns the events of the guide into the text of a snapshot and back, within the limits it is given, and touches no file.
/// @details The reading takes the text as it is and refuses what is malformed or outside the contract; the store of files reads
/// the file and gives the text to this, and a harness that tries the format gives it any bytes.
class GuideSnapshotCodec final {
public:
    /// @brief Makes a codec.
    /// @param limits What a snapshot may hold; they outlive the codec.
    explicit GuideSnapshotCodec(const GuideSnapshotLimits& limits) noexcept : limits_(limits) {}

    /// @brief Reads the events of a snapshot, or says that its text is refused.
    /// @param contents The text of the snapshot.
    /// @param log Takes the cause of a refusal.
    /// @return The events, or nothing when the text is malformed or outside the contract; any other failure propagates.
    [[nodiscard]] std::optional<std::vector<application::GuideEvent>> restored(const std::string& contents, SnapshotLog& log) const;

    /// @brief Reads the events of a snapshot and releases its text as soon as it is parsed, so that the text and the events are never
    /// held together.
    /// @param contents The text of the snapshot, which is left empty.
    /// @param log Takes the cause of a refusal.
    /// @return The events, or nothing when the text is malformed or outside the contract; any other failure propagates.
    [[nodiscard]] std::optional<std::vector<application::GuideEvent>> restored(std::string&& contents, SnapshotLog& log) const;

    /// @brief Writes the events of a snapshot.
    /// @param events The events.
    /// @param saved The instant of the saving.
    /// @return The text, which stops growing once it passes the limit of bytes.
    /// @exception std::invalid_argument There are more events than the limits allow.
    [[nodiscard]] std::string written(std::span<const application::GuideEvent> events, std::chrono::sys_seconds saved) const;

    /// @brief Writes the events of a snapshot and counts those left out.
    /// @param events The events.
    /// @param saved The instant of the saving.
    /// @return The text of `written` and the number of events it leaves out.
    /// @exception std::invalid_argument There are more events than the limits allow.
    [[nodiscard]] GuideSnapshotText counted(std::span<const application::GuideEvent> events, std::chrono::sys_seconds saved) const;

private:
    /// @brief What a snapshot may hold.
    const GuideSnapshotLimits& limits_;
};

} // namespace qvn::host