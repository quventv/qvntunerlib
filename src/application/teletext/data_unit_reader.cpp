#include "application/teletext/data_unit_reader.hpp"

#include <cstddef>

namespace qvn::application::teletext {

namespace {

/// @brief The first data identifier of EBU data in a PES packet.
constexpr std::uint8_t first_data_identifier = 0x10;
/// @brief The last data identifier of EBU data in a PES packet.
constexpr std::uint8_t last_data_identifier = 0x1F;
/// @brief The bytes of a data unit of teletext.
constexpr std::size_t teletext_unit_size = 44;
/// @brief The framing code of a teletext packet.
constexpr std::uint8_t framing_code = 0xE4;
/// @brief Where the framing code is in a data unit.
constexpr std::size_t framing_at = 1;
/// @brief Where the two bytes of the packet address start in a data unit.
constexpr std::size_t address_at = 2;
/// @brief Where the 40 bytes of the packet start in a data unit.
constexpr std::size_t block_at = 4;

} // namespace

void TeletextDataUnitReader::read(std::span<const std::uint8_t> data)
{
    read(data, std::nullopt);
}

void TeletextDataUnitReader::read(std::span<const std::uint8_t> data, std::optional<std::uint64_t> pts)
{
    if (data.empty()) { return; }
    if (data[0] < first_data_identifier || data[0] > last_data_identifier) {
        ++stats_.foreign_data_identifiers;
        return;
    }
    std::size_t at = 1;
    while (data.size() - at >= 2) {
        const std::uint8_t id = data[at];
        const std::size_t length = data[at + 1];
        at += 2;
        if (length > data.size() - at) {
            ++stats_.malformed_data_units;
            return;
        }
        const auto unit = data.subspan(at, length);
        at += length;
        if (const auto kind = kind_of(id)) {
            ++stats_.data_units;
            read_unit(unit, *kind, pts);
        }
    }
}

std::optional<TeletextDataUnitReader::UnitKind> TeletextDataUnitReader::kind_of(std::uint8_t id) noexcept
{
    for (const auto kind : {UnitKind::teletext, UnitKind::subtitle}) {
        if (id == static_cast<std::uint8_t>(kind)) { return kind; }
    }
    return std::nullopt;
}

void TeletextDataUnitReader::read_unit(std::span<const std::uint8_t> unit, UnitKind kind, std::optional<std::uint64_t> pts)
{
    if (unit.size() != teletext_unit_size || unit[framing_at] != framing_code) {
        ++stats_.malformed_data_units;
        return;
    }
    const auto low = nibbles_.decode(bits_.reverse(unit[address_at]));
    const auto high = nibbles_.decode(bits_.reverse(unit[address_at + 1]));
    if (!low.has_value() || !high.has_value()) {
        ++stats_.unreadable_addresses;
        return;
    }
    const unsigned address = *low | (unsigned{*high} << 4);
    TeletextPacket packet{.magazine = static_cast<std::uint8_t>((address & 7U) == 0 ? 8U : (address & 7U)),
        .row = static_cast<std::uint8_t>(address >> 3), .subtitle = kind == UnitKind::subtitle, .data = {}, .pts = pts};
    for (std::size_t at = 0; at < TeletextPacket::data_size; ++at) { packet.data[at] = bits_.reverse(unit[block_at + at]); }
    ++stats_.packets;
    sink_.packet(packet);
}

} // namespace qvn::application::teletext
