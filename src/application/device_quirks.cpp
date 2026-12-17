#include "application/device_quirks.hpp"

#include <algorithm>
#include <array>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "application/hex_text.hpp"
#include "application/table_text.hpp"

namespace qvn::application {

namespace {

/// @brief Reads the arguments of one directive into a quirk.
using DirectiveReader = std::expected<void, QuirkFault> (*)(DeviceQuirk& quirk, std::span<const std::string_view> arguments);

/// @brief Names a directive of a quirk line and the reader of its arguments.
struct Directive {
    /// @brief The word that names the directive.
    std::string_view name;
    /// @brief The reader of its arguments.
    DirectiveReader read;
};

/// @brief The hexadecimal digits of a vendor or a product identifier.
constexpr std::size_t identifier_digits = 4;
/// @brief The length of `vendor:product`.
constexpr std::size_t identifier_pair_length = 2 * identifier_digits + 1;

/// @brief Reads the `vendor:product` word of a line.
/// @param word The word.
/// @return The vendor and the product, or nothing for a word outside the form.
std::optional<std::pair<std::uint16_t, std::uint16_t>> identifiers_of(std::string_view word)
{
    if (word.size() != identifier_pair_length || word[identifier_digits] != ':') { return std::nullopt; }
    const auto vendor = HexText(word.substr(0, identifier_digits)).as<std::uint16_t>();
    const auto product = HexText(word.substr(identifier_digits + 1, identifier_digits)).as<std::uint16_t>();
    if (!vendor.has_value() || !product.has_value()) { return std::nullopt; }
    return std::pair{*vendor, *product};
}

/// @brief Reads `without`: the delivery systems the device cannot tune.
/// @param quirk The quirk that receives the systems.
/// @param arguments The names of the systems.
/// @return Nothing, or what is wrong with the arguments.
std::expected<void, QuirkFault> read_without(DeviceQuirk& quirk, std::span<const std::string_view> arguments)
{
    if (arguments.empty()) { return std::unexpected(QuirkFault::no_systems); }
    for (const auto word : arguments) {
        const auto system = delivery_system_named(word);
        if (!system.has_value()) { return std::unexpected(QuirkFault::system); }
        if (!std::ranges::contains(quirk.unusable, *system)) { quirk.unusable.push_back(*system); }
    }
    return {};
}

/// @brief The directives of a quirk line. A new kind of quirk is a row here and a reader.
constexpr std::array directives{Directive{"without", &read_without}};

/// @brief Reads the quirk of one line.
/// @param fields The fields of the line: the identifiers, a directive and its arguments.
/// @return The quirk, or what is wrong with the line.
std::expected<DeviceQuirk, QuirkFault> quirk_of(std::span<const std::string_view> fields)
{
    if (fields.size() > DeviceQuirkReader::max_words) { return std::unexpected(QuirkFault::too_large); }
    const auto ids = identifiers_of(fields[0]);
    if (!ids.has_value()) { return std::unexpected(QuirkFault::identifier); }
    const auto directive = fields.size() < 2 ? directives.end() : std::ranges::find(directives, fields[1], &Directive::name);
    if (directive == directives.end()) { return std::unexpected(QuirkFault::directive); }
    DeviceQuirk quirk{ids->first, ids->second, {}};
    if (const auto read = directive->read(quirk, fields.subspan(2)); !read.has_value()) { return std::unexpected(read.error()); }
    return quirk;
}

} // namespace

std::expected<void, QuirkFault> DeviceQuirkTable::add(DeviceQuirk quirk)
{
    const std::pair key{quirk.vendor_id, quirk.product_id};
    if (!quirks_.emplace(key, std::move(quirk)).second) { return std::unexpected(QuirkFault::duplicate); }
    return {};
}

std::optional<DeviceQuirk> DeviceQuirkTable::find(std::optional<std::uint16_t> vendor_id, std::optional<std::uint16_t> product_id) const
{
    if (!vendor_id.has_value() || !product_id.has_value()) { return std::nullopt; }
    const auto found = quirks_.find({*vendor_id, *product_id});
    if (found == quirks_.end()) { return std::nullopt; }
    return found->second;
}

std::expected<DeviceQuirkTable, QuirkError> DeviceQuirkReader::read(std::string_view text) const
{
    if (text.size() > max_text_bytes) { return std::unexpected(QuirkError{0, QuirkFault::too_large}); }
    DeviceQuirkTable table;
    TableText lines(text);
    while (const auto line = lines.next()) {
        const auto fail = [number = line->number](QuirkFault fault) { return std::unexpected(QuirkError{number, fault}); };
        auto quirk = quirk_of(line->fields);
        if (!quirk.has_value()) { return fail(quirk.error()); }
        if (const auto added = table.add(std::move(*quirk)); !added.has_value()) { return fail(added.error()); }
        if (table.size() > max_quirks) { return fail(QuirkFault::too_large); }
    }
    return table;
}

std::expected<DevicePassport, TunerError> QuirkedDeviceProbe::probe(const TunerDevice& device, std::size_t ordinal) const
{
    auto passport = inner_.probe(device, ordinal);
    if (!passport.has_value()) { return passport; }
    const auto quirk = table_.find(device.vendor_id, device.product_id);
    if (!quirk.has_value()) { return passport; }
    const auto removed = std::erase_if(passport->systems, [&](const ReceptionSystem& each) { return std::ranges::contains(quirk->unusable, each.system); });
    if (removed != 0 && !std::ranges::contains(passport->notices, PassportNotice::quirk_applied)) { passport->notices.push_back(PassportNotice::quirk_applied); }
    return passport;
}

} // namespace qvn::application