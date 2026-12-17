#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>

#include "domain/service_details.hpp"

namespace qvn::domain {

/// @brief Says what a service type of EN 300 468 tells about a service.
struct ServiceTypeMeaning {
    /// @brief What the service broadcasts.
    ServiceKind kind;
    /// @brief Whether the type names high definition, or none when it leaves the picture size open.
    std::optional<bool> high_definition;
};

/// @brief Reads the service types a network announces in its service description table.
/// @details The one table of the library, from table 87 of EN 300 468: the readers ask it, and a type it does not list is not
/// classified, so a new type is a new row here and nowhere else.
class ServiceTypes final {
public:
    /// @brief Reads a service type.
    /// @param type The type, as the descriptor carries it.
    /// @return What it means, or nothing when the type is zero or is one this library does not classify.
    [[nodiscard]] constexpr std::optional<ServiceTypeMeaning> meaning_of(std::uint8_t type) const noexcept
    {
        const auto row = std::ranges::find(rows, type, &Row::type);
        return row == rows.end() ? std::nullopt : std::optional<ServiceTypeMeaning>(row->meaning);
    }

private:
    /// @brief One service type with what it means.
    struct Row {
        /// @brief The type.
        std::uint8_t type;
        /// @brief What it means.
        ServiceTypeMeaning meaning;
    };

    /// @brief The types the library classifies; the television types 0x01, 0x04 to 0x06, 0x0B and 0x1F state no size.
    static constexpr std::array rows{
        Row{0x01, {ServiceKind::television, std::nullopt}}, Row{0x02, {ServiceKind::radio, std::nullopt}},
        Row{0x03, {ServiceKind::data, std::nullopt}}, Row{0x04, {ServiceKind::television, std::nullopt}},
        Row{0x05, {ServiceKind::television, std::nullopt}}, Row{0x06, {ServiceKind::television, std::nullopt}},
        Row{0x07, {ServiceKind::radio, std::nullopt}},
        Row{0x0A, {ServiceKind::radio, std::nullopt}}, Row{0x0B, {ServiceKind::television, std::nullopt}},
        Row{0x0C, {ServiceKind::data, std::nullopt}}, Row{0x10, {ServiceKind::data, std::nullopt}},
        Row{0x11, {ServiceKind::television, true}}, Row{0x16, {ServiceKind::television, false}},
        Row{0x17, {ServiceKind::television, false}}, Row{0x18, {ServiceKind::television, false}},
        Row{0x19, {ServiceKind::television, true}}, Row{0x1A, {ServiceKind::television, true}},
        Row{0x1B, {ServiceKind::television, true}}, Row{0x1C, {ServiceKind::television, true}},
        Row{0x1D, {ServiceKind::television, true}}, Row{0x1E, {ServiceKind::television, true}},
        Row{0x1F, {ServiceKind::television, std::nullopt}}, Row{0x20, {ServiceKind::television, true}},
    };
};

} // namespace qvn::domain
