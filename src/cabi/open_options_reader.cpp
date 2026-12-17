#include "cabi/open_options_reader.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "cabi/first_version.hpp"
#include "cabi/statuses.hpp"
#include "cabi/value_codes.hpp"

namespace qvn::cabi {

namespace {

/// @brief The highest packet identifier a selector may name.
constexpr std::uint32_t most_pid = 0xFFFF;

/// @brief Reads one selector of the caller's array into a structure of this library.
/// @param options The options of the caller.
/// @param index The position of the selector.
/// @return The selector, with the bytes the caller's element does not cover left zero.
qvn_component_selector selector_at(const qvn_open_options& options, std::size_t index)
{
    qvn_component_selector selector{};
    const auto* base = reinterpret_cast<const std::byte*>(options.selectors) + index * options.selector_size;
    std::memcpy(&selector, base, (std::min)(static_cast<std::size_t>(options.selector_size), sizeof(qvn_component_selector)));
    return selector;
}

} // namespace

std::expected<qvntuner::OpenOptions, qvn_status> OpenOptionsReader::read(const qvn_open_options* options) const
{
    if (options == nullptr) { return qvntuner::OpenOptions{}; }
    if (options->struct_size < FirstVersion<qvn_open_options>::size) { return std::unexpected(QVN_STATUS_INVALID_ARGUMENT); }
    if (options->selector_count == 0) { return qvntuner::OpenOptions{}; }
    if (options->selector_count > qvntuner::ComponentSelection::most) { return std::unexpected(QVN_STATUS_INVALID_COMPONENT_SELECTION); }
    if (options->selectors == nullptr || options->selector_size < FirstVersion<qvn_component_selector>::size) {
        return std::unexpected(QVN_STATUS_INVALID_ARGUMENT);
    }
    std::vector<qvntuner::ComponentSelector> selectors;
    selectors.reserve(options->selector_count);
    for (std::size_t index = 0; index < options->selector_count; ++index) {
        const auto given = selector_at(*options, index);
        const auto kind = ValueCodes().component_kind(given.kind);
        if (!kind || (given.has_pid != 0 && given.pid > most_pid)) { return std::unexpected(QVN_STATUS_INVALID_COMPONENT_SELECTION); }
        qvntuner::ComponentSelector selector;
        selector.kind = *kind;
        if (given.language != nullptr) { selector.language = std::string(given.language); }
        if (given.has_pid != 0) { selector.pid = static_cast<std::uint16_t>(given.pid); }
        selectors.push_back(std::move(selector));
    }
    auto selection = qvntuner::ComponentSelection::make(std::move(selectors));
    if (!selection) { return std::unexpected(Statuses().of(selection.error())); }
    qvntuner::OpenOptions opened;
    opened.selection = std::move(*selection);
    return opened;
}

} // namespace qvn::cabi