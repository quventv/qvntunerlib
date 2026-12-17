#pragma once

#include <cstddef>
#include <cstdint>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "application/diagnostics.hpp"
#include "domain/transport_packet.hpp"

namespace qvn::application {

/// @brief Puts back the sections of one table that a stream of transport packets carries on one packet identifier.
/// @details It refuses what a damaged stream does to a table: a packet flagged as an error, a packet that was lost between two others of
/// the section, a pointer that leaves the packet, a length that no table has, a checksum that fails and a section that is not yet the
/// current one. Each refusal drops the section in progress, so what it hands over is always whole, checked and current. The
/// first refusal after a whole section, or since the start, writes a line at warning level; the ones that follow write at debug level until
/// a whole section arrives, so a noisy carrier is one warning and not one for each packet. A section that ends in the packet where the next one begins is completed from that packet, and a packet
/// repeated by the multiplexer is ignored.
class PsiSectionReader final {
public:
    /// @brief One whole packet.
    using Packet = std::span<const std::uint8_t, domain::transport_packet_size>;

    /// @brief The most bytes a section holds after its three first ones.
    static constexpr std::size_t most_length = 1021;

    /// @brief Makes the reader of one table.
    /// @param table_id The table the identifier carries; a section of another table is refused.
    /// @param name What the table is called in the lines it writes; it has static storage.
    /// @param diagnostics Takes the lines; not null.
    PsiSectionReader(std::uint8_t table_id, std::string_view name, std::shared_ptr<Diagnostics> diagnostics);

    /// @brief Reads one packet of the identifier.
    /// @param packet The packet.
    /// @return The number of whole sections the packet completed; read them with `section` before the next call.
    [[nodiscard]] std::size_t feed(Packet packet);

    /// @brief Gets a section the last packet completed.
    /// @param index A position below what `feed` returned.
    /// @return The whole section, its three first bytes and its checksum included; it is valid until the next call of `feed`.
    [[nodiscard]] std::span<const std::uint8_t> section(std::size_t index) const noexcept;

    /// @brief Forgets the section in progress and the last counter, as when the table moves to another identifier.
    void reset() noexcept;

private:
    /// @brief Takes the whole sections out of the bytes held, and drops what is malformed.
    void extract();

    /// @brief Writes the line of a refusal: a warning the first time since a whole section, a debug line after.
    /// @tparam Arguments The types of the values the format takes.
    /// @param site Names the line.
    /// @param format The text of the line.
    /// @param arguments The values of the text.
    template <typename... Arguments>
    void refuse(std::string_view site, std::format_string<Arguments...> format, Arguments&&... arguments) noexcept
    {
        if (damaged_) {
            diagnostics_->debug(site, format, std::forward<Arguments>(arguments)...);
        } else {
            damaged_ = true;
            diagnostics_->warning(site, format, std::forward<Arguments>(arguments)...);
        }
    }

    /// @brief The table the reader takes.
    std::uint8_t table_id_;
    /// @brief What the table is called in the lines.
    std::string_view name_;
    /// @brief Takes the lines.
    std::shared_ptr<Diagnostics> diagnostics_;
    /// @brief The bytes of the section in progress.
    std::vector<std::uint8_t> pending_;
    /// @brief The whole sections the last packet completed, one after the other.
    std::vector<std::uint8_t> done_;
    /// @brief Where each section of `done_` ends.
    std::vector<std::size_t> ends_;
    /// @brief The continuity counter of the last packet.
    std::optional<std::uint8_t> last_counter_;
    /// @brief Whether a refusal was written since the last whole section.
    bool damaged_ = false;
};

} // namespace qvn::application