#include "application/device_quirks.hpp"

#include <algorithm>
#include <array>
#include <ranges>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "application/hex_text.hpp"

namespace qvn::application {

namespace {

constexpr auto delivery_systems = std::to_array({DeliverySystem::dvb_s, DeliverySystem::dvb_s2, DeliverySystem::dvb_s_turbo, DeliverySystem::dvb_t,
    DeliverySystem::dvb_t2, DeliverySystem::dvb_c, DeliverySystem::dvb_c_annex_b, DeliverySystem::dvb_c_annex_c, DeliverySystem::dvb_c2,
    DeliverySystem::dvb_h, DeliverySystem::isdb_s, DeliverySystem::isdb_t, DeliverySystem::isdb_c, DeliverySystem::atsc, DeliverySystem::atsc_mh,
    DeliverySystem::dtmb, DeliverySystem::cmmb, DeliverySystem::dab, DeliverySystem::dss});
static_assert(delivery_systems.size() == static_cast<std::size_t>(DeliverySystem::dss) + 1, "a delivery system is missing from the quirk reader");

constexpr std::string_view blanks = " \t\r";

std::optional<DeliverySystem> system_named(std::string_view word)
{
    const auto found = std::ranges::find_if(delivery_systems, [word](DeliverySystem each) { return code_of(each) == word; });
    if (found == delivery_systems.end()) { return std::nullopt; }
    return *found;
}

std::optional<std::pair<std::uint16_t, std::uint16_t>> identifiers_of(std::string_view word)
{
    if (word.size() != 9 || word[4] != ':') { return std::nullopt; }
    const auto vendor = HexText(word.substr(0, 4)).as<std::uint16_t>();
    const auto product = HexText(word.substr(5, 4)).as<std::uint16_t>();
    if (!vendor.has_value() || !product.has_value()) { return std::nullopt; }
    return std::pair{*vendor, *product};
}

std::vector<std::string_view> words_of(std::string_view line)
{
    std::vector<std::string_view> words;
    while (true) {
        const auto start = line.find_first_not_of(blanks);
        if (start == std::string_view::npos) { return words; }
        line.remove_prefix(start);
        const auto end = line.find_first_of(blanks);
        words.push_back(line.substr(0, end));
        if (end == std::string_view::npos) { return words; }
        line.remove_prefix(end);
    }
}

} // namespace

DeviceQuirkTable::DeviceQuirkTable(std::vector<DeviceQuirk> quirks) : quirks_(std::move(quirks))
{
    std::set<std::pair<std::uint16_t, std::uint16_t>> seen;
    for (const auto& quirk : quirks_) {
        if (!seen.emplace(quirk.vendor_id, quirk.product_id).second) { throw std::invalid_argument("device quirk table"); }
    }
}

std::optional<DeviceQuirk> DeviceQuirkTable::find(std::optional<std::uint16_t> vendor_id, std::optional<std::uint16_t> product_id) const
{
    if (!vendor_id.has_value() || !product_id.has_value()) { return std::nullopt; }
    const auto found = std::ranges::find_if(quirks_, [&](const DeviceQuirk& each) { return each.vendor_id == *vendor_id && each.product_id == *product_id; });
    if (found == quirks_.end()) { return std::nullopt; }
    return *found;
}

std::expected<DeviceQuirkTable, QuirkError> DeviceQuirkReader::read(std::string_view text) const
{
    std::vector<DeviceQuirk> quirks;
    std::size_t number = 0;
    while (!text.empty()) {
        const auto end = text.find('\n');
        std::string_view line = text.substr(0, end);
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
        ++number;
        line = line.substr(0, line.find('#'));
        const auto words = words_of(line);
        if (words.empty()) { continue; }
        const auto fail = [number](QuirkFault fault) { return std::unexpected(QuirkError{number, fault}); };
        const auto ids = identifiers_of(words[0]);
        if (!ids.has_value()) { return fail(QuirkFault::identifier); }
        if (words.size() < 2 || words[1] != "without") { return fail(QuirkFault::directive); }
        if (words.size() == 2) { return fail(QuirkFault::no_systems); }
        DeviceQuirk quirk{ids->first, ids->second, {}};
        for (const auto word : words | std::views::drop(2)) {
            const auto system = system_named(word);
            if (!system.has_value()) { return fail(QuirkFault::system); }
            if (!std::ranges::contains(quirk.unusable, *system)) { quirk.unusable.push_back(*system); }
        }
        if (std::ranges::any_of(quirks, [&](const DeviceQuirk& each) { return each.vendor_id == quirk.vendor_id && each.product_id == quirk.product_id; })) {
            return fail(QuirkFault::duplicate);
        }
        quirks.push_back(std::move(quirk));
    }
    return DeviceQuirkTable(std::move(quirks));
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