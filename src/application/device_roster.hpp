#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <span>
#include <vector>

#include "application/device_inventory.hpp"

namespace qvn::application {

/// @brief Keeps the devices a session has seen at positions that do not change.
/// @details Each listing of the machine is merged into the roster. A device is the same device when its identity is, if both
/// listings give one; otherwise when its name, its detail and its identifiers are. Two units that are the same device by that rule, those
/// of one model that report no identity and those that report one identity, are told apart only by the order they were listed in: the
/// first listed takes the first position, each keeps a position of its own and none is merged. A device the machine stops listing stays at its position, marked as gone, until it is
/// listed again. The roster holds at most `most` devices; past that a new device takes the position of the gone one that has been gone
/// longest, and a new device with no gone one to take is not kept. A roster is safe for any number of threads.
class DeviceRoster final {
public:
    /// @brief The most devices the roster holds.
    static constexpr std::size_t most = 64;

    /// @brief One position of the roster.
    struct Entry {
        /// @brief The device as the machine listed it last.
        TunerDevice device;
        /// @brief Whether the machine lists the device now.
        bool present = true;
        /// @brief The order the device went away in, for a gone device; zero for a present one.
        std::uint64_t gone_at = 0;
    };

    /// @brief Names what a listing did to a position.
    enum class Change {
        /// @brief The machine lists a device that was not listed: a new one, or one that came back.
        added,
        /// @brief The machine stopped listing a device it listed.
        removed,
    };

    /// @brief One position changed by a listing.
    struct Update {
        /// @brief What happened.
        Change change;
        /// @brief The position in the roster.
        std::size_t ordinal;
    };

    /// @brief Merges a listing of the machine into the roster.
    /// @param listed The devices the machine lists now, in its order.
    /// @return What changed, the removals first, in the order of the positions.
    [[nodiscard]] std::vector<Update> merge(std::span<const TunerDevice> listed);

    /// @brief Gets the position the latest listing gave to one of its devices.
    /// @param position The position in the listing `merge` was given last.
    /// @return The position in the roster, or nothing when the roster was full and did not keep the device.
    [[nodiscard]] std::optional<std::size_t> ordinal_of(std::size_t position) const;

    /// @brief Copies the roster.
    /// @return The entries, in the order of their positions.
    [[nodiscard]] std::vector<Entry> entries() const;

private:
    /// @brief Tells whether two listed devices are the same device.
    /// @param left The first device.
    /// @param right The second device.
    /// @return True when both name one unit, by identity or, lacking it, by name, detail and identifiers.
    [[nodiscard]] static bool same_device(const TunerDevice& left, const TunerDevice& right) noexcept;

    /// @brief What one merge works on: which positions the listing claimed, where each listed device went, what changed.
    struct Pass {
        /// @brief Whether each position of the roster was claimed by a listed device.
        std::vector<bool> claimed;
        /// @brief The position each listed device went to, or nothing for one not kept.
        std::vector<std::optional<std::size_t>> placed;
        /// @brief The listed devices the roster did not know.
        std::vector<std::size_t> unplaced;
        /// @brief The devices that came.
        std::vector<Update> additions;
        /// @brief The devices that went.
        std::vector<Update> removals;
    };

    /// @brief Finds the position of a known device the listing has not claimed yet.
    /// @param pass The merge under way.
    /// @param device The listed device.
    /// @return The position, or nothing for a device the roster does not know.
    [[nodiscard]] std::optional<std::size_t> find(const Pass& pass, const TunerDevice& device) const;
    /// @brief Places the listed devices the roster knows, and notes the ones it does not.
    /// @param pass The merge under way.
    /// @param listed The devices the machine lists now.
    void keep(Pass& pass, std::span<const TunerDevice> listed);
    /// @brief Marks as gone the present devices the listing did not claim.
    /// @param pass The merge under way.
    void retire(Pass& pass);
    /// @brief Gives a new device a position, a free one or the gone one that has been gone longest.
    /// @param pass The merge under way.
    /// @param device The new device.
    /// @return The position, or nothing when the roster is full of present devices.
    [[nodiscard]] std::optional<std::size_t> admit(Pass& pass, const TunerDevice& device);

    mutable std::mutex mutex_;
    std::vector<Entry> entries_;
    std::vector<std::optional<std::size_t>> placed_;
    std::uint64_t departures_ = 0;
};

} // namespace qvn::application
