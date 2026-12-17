#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "application/teletext/hamming.hpp"
#include "application/teletext/page_assembler.hpp"
#include "application/teletext/page_renderer.hpp"
#include "application/teletext/teletext_packet.hpp"

namespace qvn::testing {

/// @brief The flags and national option a header can carry, as their bit values.
struct TeletextHeaderControls {
    /// @brief The erase flag.
    bool erase = false;
    /// @brief The newsflash flag.
    bool newsflash = false;
    /// @brief The subtitle flag.
    bool subtitle = false;
    /// @brief The flag that suppresses the header.
    bool suppress_header = false;
    /// @brief The update flag.
    bool update = false;
    /// @brief The interrupted sequence flag.
    bool interrupted = false;
    /// @brief The flag that inhibits the display.
    bool inhibit_display = false;
    /// @brief The serial magazine flag.
    bool serial = false;
    /// @brief The national option, 0 to 7.
    unsigned national_option = 0;
};

/// @brief Keeps the pages an assembler hands over.
class CollectingPageSink final : public application::teletext::TeletextPageSink {
public:
    /// @brief Keeps a page.
    /// @param completed The page.
    void page(const application::teletext::TeletextPage& completed) override { pages.push_back(completed); }

    /// @brief The pages handed over, in order.
    std::vector<application::teletext::TeletextPage> pages;
};

/// @brief Writes the packets and the page content of teletext the way a broadcaster codes them.
class TeletextPageBuilder final {
public:
    /// @brief The flags and national option a header can carry.
    using Controls = TeletextHeaderControls;

    /// @brief Codes a row of text: odd parity on each code, padded with spaces to 40 bytes.
    /// @param codes The seven bit codes.
    /// @param first_byte The position of the first code in the row.
    /// @return The coded row.
    [[nodiscard]] application::teletext::TeletextRow text(const std::vector<std::uint8_t>& codes, std::size_t first_byte = 0) const
    {
        application::teletext::TeletextRow row{};
        row.fill(parity_.encode(0x20));
        for (std::size_t at = 0; at < codes.size() && first_byte + at < row.size(); ++at) { row[first_byte + at] = parity_.encode(codes[at]); }
        return row;
    }

    /// @brief Codes a row of text from characters.
    /// @param characters The characters, each a seven bit code.
    /// @param first_byte The position of the first character in the row.
    /// @return The coded row.
    [[nodiscard]] application::teletext::TeletextRow text(const char* characters, std::size_t first_byte = 0) const
    {
        std::vector<std::uint8_t> codes;
        for (const char* at = characters; *at != '\0'; ++at) { codes.push_back(static_cast<std::uint8_t>(*at)); }
        return text(codes, first_byte);
    }

    /// @brief Makes the data of a header packet.
    /// @param page The page number, 0x00 to 0xFF.
    /// @param subcode The sub-code, S4 S3 S2 S1.
    /// @param controls The control bits.
    /// @param title The text of the 32 bytes of the header, as characters.
    /// @return The 40 coded bytes.
    [[nodiscard]] application::teletext::TeletextRow header_data(std::uint8_t page, std::uint16_t subcode, const Controls& controls = {},
        const char* title = "") const
    {
        application::teletext::TeletextRow row = text(title, 8);
        const unsigned option = controls.national_option;
        const std::array<std::uint8_t, 8> nibbles{static_cast<std::uint8_t>(page & 0x0F), static_cast<std::uint8_t>(page >> 4),
            static_cast<std::uint8_t>(subcode & 0x0F),
            static_cast<std::uint8_t>(((subcode >> 4) & 0x07) | (controls.erase ? 8 : 0)),
            static_cast<std::uint8_t>((subcode >> 8) & 0x0F),
            static_cast<std::uint8_t>(((subcode >> 12) & 0x03) | (controls.newsflash ? 4 : 0) | (controls.subtitle ? 8 : 0)),
            static_cast<std::uint8_t>((controls.suppress_header ? 1 : 0) | (controls.update ? 2 : 0) | (controls.interrupted ? 4 : 0) |
                                      (controls.inhibit_display ? 8 : 0)),
            static_cast<std::uint8_t>((controls.serial ? 1 : 0) | (((option >> 2) & 1U) << 1) | (((option >> 1) & 1U) << 2) | ((option & 1U) << 3))};
        for (std::size_t at = 0; at < nibbles.size(); ++at) { row[at] = nibbles_.encode(nibbles[at]); }
        return row;
    }

    /// @brief Makes a packet.
    /// @param magazine The magazine, 1 to 8.
    /// @param row The packet address.
    /// @param data The 40 bytes.
    /// @return The packet.
    [[nodiscard]] application::teletext::TeletextPacket packet(unsigned magazine, unsigned row, const application::teletext::TeletextRow& data) const
    {
        return {.magazine = static_cast<std::uint8_t>(magazine), .row = static_cast<std::uint8_t>(row), .subtitle = false, .data = data, .pts = std::nullopt};
    }

    /// @brief Makes a header packet.
    /// @param magazine The magazine, 1 to 8.
    /// @param page The page number, 0x00 to 0xFF.
    /// @param subcode The sub-code, S4 S3 S2 S1.
    /// @param controls The control bits.
    /// @param title The text of the 32 bytes of the header, as characters.
    /// @return The packet.
    [[nodiscard]] application::teletext::TeletextPacket header(unsigned magazine, std::uint8_t page, std::uint16_t subcode = 0,
        const Controls& controls = {}, const char* title = "") const
    {
        return packet(magazine, 0, header_data(page, subcode, controls, title));
    }

    /// @brief Packs a triplet of an enhancement packet.
    /// @param address The six bits of address.
    /// @param mode The five bits of mode.
    /// @param data The seven bits of data.
    /// @return The 18 bits.
    [[nodiscard]] std::uint32_t triplet(unsigned address, unsigned mode, unsigned data) const noexcept
    {
        return (address & 0x3FU) | ((mode & 0x1FU) << 6) | ((data & 0x7FU) << 11);
    }

    /// @brief Codes an enhancement packet: a designation code and up to 13 triplets, the rest termination markers.
    /// @param code The designation code.
    /// @param triplets The triplets as 18 bit values.
    /// @return The 40 coded bytes.
    [[nodiscard]] application::teletext::TeletextRow enhancement_data(unsigned code, const std::vector<std::uint32_t>& triplets) const
    {
        application::teletext::TeletextRow row{};
        row[0] = nibbles_.encode(static_cast<std::uint8_t>(code));
        for (std::size_t at = 0; at < 13; ++at) {
            const std::uint32_t value = at < triplets.size() ? triplets[at] : triplet(63, 0x1F, 0);
            const std::uint32_t word = triplet_code_.encode(value);
            row[1 + 3 * at] = static_cast<std::uint8_t>(word & 0xFF);
            row[2 + 3 * at] = static_cast<std::uint8_t>((word >> 8) & 0xFF);
            row[3 + 3 * at] = static_cast<std::uint8_t>((word >> 16) & 0xFF);
        }
        return row;
    }

    /// @brief Codes the data of a packet X/28 or M/29 with a designation of default sets.
    /// @param code The designation code, 0 or 4.
    /// @param function The page function or packet function, bits 1 to 4.
    /// @param coding The page coding, bits 5 to 7.
    /// @param sets The seven bits 8 to 14: the group, then the three bit option.
    /// @return The 40 coded bytes.
    [[nodiscard]] application::teletext::TeletextRow designation_data(unsigned code, unsigned function, unsigned coding, unsigned sets) const
    {
        return enhancement_data(code, {(function & 0x0FU) | ((coding & 7U) << 4) | ((sets & 0x7FU) << 7)});
    }

    /// @brief Makes the content of a page from rows of text.
    /// @param header The header.
    /// @return The content with no row.
    [[nodiscard]] application::teletext::TeletextPageContent content(const application::teletext::TeletextPageHeader& header) const
    {
        application::teletext::TeletextPageContent made{};
        made.header = header;
        return made;
    }

    /// @brief Makes a header as the assembler reads it from a packet.
    /// @param magazine The magazine, 1 to 8.
    /// @param page The page number.
    /// @param option The national option.
    /// @return The header, with no flag set and the sub-code 0.
    [[nodiscard]] application::teletext::TeletextPageHeader plain_header(std::uint8_t magazine = 1, std::uint8_t page = 0, std::uint8_t option = 0) const
    {
        return {.magazine = magazine, .page = page, .subcode = 0, .erase = false, .newsflash = false, .subtitle = false,
            .suppress_header = false, .update = false, .interrupted = false, .inhibit_display = false, .serial = false, .national_option = option};
    }

private:
    /// @brief Codes the nibbles of a header.
    application::teletext::Hamming84 nibbles_;
    /// @brief Codes the triplets of an enhancement packet.
    application::teletext::Hamming2418 triplet_code_;
    /// @brief Codes the characters of a row.
    application::teletext::OddParity parity_;
};

} // namespace qvn::testing
