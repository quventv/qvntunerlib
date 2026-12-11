#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "application/reception.hpp"

namespace qvn::application {

/// @brief Names the class of a component of a programme, as the stream type and the descriptors of the programme map classify it.
enum class ComponentClass {
    /// @brief A video stream.
    video,
    /// @brief An audio stream.
    audio,
    /// @brief A subtitle stream that DVB subtitling codes.
    subtitle,
    /// @brief A teletext stream.
    teletext,
    /// @brief Any other stream of the programme map.
    data,
};

/// @brief Picks components by class and, when given, language and packet identifier.
struct ComponentPick {
    /// @brief The class to pick.
    ComponentClass kind = ComponentClass::video;
    /// @brief The language as three lowercase letters, or nothing for any.
    std::optional<std::string> language{};
    /// @brief The packet identifier, or nothing for any.
    std::optional<std::uint16_t> pid{};
};

/// @brief One component the programme map of the service names.
struct ListedComponent {
    /// @brief The packet identifier.
    std::uint16_t pid = 0;
    /// @brief The stream type of the map.
    std::uint8_t stream_type = 0;
    /// @brief The class.
    ComponentClass kind = ComponentClass::data;
    /// @brief The language the descriptors declare, or empty.
    std::string language;
    /// @brief The descriptors of the entry, as the map carries them.
    std::vector<std::uint8_t> descriptors;
};

/// @brief Keeps the components of the service that a selection picks, and rewrites the programme map to name only them.
/// @details It decorates the filter that cuts one service out of a multiplex, so it reads that filter's packets: the table of
/// programmes that names the service alone, its programme map and its components. Every packet of a component that is not kept is
/// dropped. The packets of the clock are kept: when the component that carries the clock is not kept, they are reduced to the
/// adaptation field with the clock and no payload. The rewritten map lists the kept components in the order of the source map, its
/// version changes when what it names changes, and its checksum is recomputed. Until the map has been read, packets of other
/// identifiers than the table of programmes and the map are dropped. An empty list of picks keeps everything and rewrites nothing.
class ComponentFilter final : public ServiceFilter {
public:
    /// @brief Makes the filter.
    /// @param inner The filter of the service; not null.
    /// @param picks The picks; none keeps every component.
    ComponentFilter(std::unique_ptr<ServiceFilter> inner, std::vector<ComponentPick> picks);

    /// @brief Reads packets of the multiplex and appends those of the service that the picks keep.
    /// @param packets Whole packets of 188 bytes.
    /// @param kept Where the packets are appended.
    void filter(std::span<const std::uint8_t> packets, std::vector<std::uint8_t>& kept) override;

    /// @brief Lists the components the stream delivers now.
    /// @return The components the picks keep, in the order of the source map, or none until the map has been read; this function may be
    /// called from any thread.
    [[nodiscard]] std::vector<ListedComponent> listed() const;

private:
    struct Map;
    void take(std::span<const std::uint8_t> packet, std::vector<std::uint8_t>& kept);
    void take_table_of_programmes(std::span<const std::uint8_t> packet);
    void take_map(std::span<const std::uint8_t> packet, std::vector<std::uint8_t>& kept);
    void write_map(const Map& map, std::vector<std::uint8_t>& kept);
    void write_clock(std::span<const std::uint8_t> packet, std::vector<std::uint8_t>& kept) const;
    [[nodiscard]] bool picked(const ListedComponent& component) const;

    std::unique_ptr<ServiceFilter> inner_;
    std::vector<ComponentPick> picks_;
    std::vector<std::uint8_t> staged_;
    std::optional<std::uint16_t> map_pid_;
    std::vector<std::uint8_t> section_;
    std::uint8_t map_counter_ = 0;
    std::uint8_t clock_counter_ = 0;
    std::uint8_t version_ = 0;
    std::optional<std::uint16_t> clock_pid_;
    std::vector<ListedComponent> all_;
    std::vector<std::uint16_t> dropped_;
    bool clock_only_ = false;
    mutable std::mutex mutex_;
    std::vector<ListedComponent> listed_;
    std::vector<std::uint8_t> last_body_;
};

} // namespace qvn::application