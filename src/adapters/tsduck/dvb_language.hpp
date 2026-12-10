#pragma once

#include <cctype>
#include <concepts>
#include <cstdint>
#include <span>
#include <optional>
#include <string>

#include "domain/letter_code.hpp"

namespace qvn::adapters {

/// @brief Reads the three-letter codes that DVB descriptors carry for languages and countries.
class DvbLanguage final {
public:
    /// @brief Reads a language code.
    /// @param bytes At least three bytes.
    /// @return The code in lower case, or none when a byte is not a letter.
    [[nodiscard]] domain::LanguageCode lower(std::span<const std::uint8_t> bytes) const
    {
        return domain::LanguageCode::from(read(bytes, [](int each) { return std::tolower(each); })).value_or(domain::LanguageCode{});
    }

    /// @brief Reads a country code.
    /// @param bytes At least three bytes.
    /// @return The code in upper case, or nothing when a byte is not a letter.
    [[nodiscard]] std::optional<domain::CountryCode> upper(std::span<const std::uint8_t> bytes) const
    {
        const auto code = domain::CountryCode::from(read(bytes, [](int each) { return std::toupper(each); }));
        if (!code) { return std::nullopt; }
        return *code;
    }

private:
    /// @brief Reads three letters through a case mapping.
    /// @tparam Map A callable taking and returning a character as an integer.
    /// @param bytes At least three bytes.
    /// @param map The case mapping.
    /// @return The mapped letters, or empty when a byte is not a letter.
    template <std::invocable<std::uint8_t> Map>
    [[nodiscard]] std::string read(std::span<const std::uint8_t> bytes, Map map) const
    {
        std::string code;
        for (const auto byte : bytes.first(3)) {
            if (!std::isalpha(byte)) { return {}; }
            code.push_back(static_cast<char>(map(byte)));
        }
        return code;
    }
};

} // namespace qvn::adapters
