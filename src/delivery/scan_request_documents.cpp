#include "delivery/scan_request_documents.hpp"

#include <nlohmann/json.hpp>

namespace qvn::delivery {

std::expected<ScanBody, ScanRequestError> ScanRequestDocuments::request(std::string_view body) const
{
    constexpr std::string_view blank = " \t\r\n";
    const auto first = body.find_first_not_of(blank);
    if (first == std::string_view::npos) { return ConfiguredScanBody{}; }
    body = body.substr(first, body.find_last_not_of(blank) - first + 1);
    using Json = nlohmann::json;
    unsigned keys = 0;
    const auto parsed = Json::parse(body, [&keys](int, Json::parse_event_t event, Json&) {
        if (event == Json::parse_event_t::key) { ++keys; }
        return true;
    }, false);
    if (!parsed.is_object() || keys > 1) { return std::unexpected(ScanRequestError::malformed); }
    if (keys == 0) { return ConfiguredScanBody{}; }
    if (const auto named = parsed.find("plan"); named != parsed.end()) {
        if (!named->is_string()) { return std::unexpected(ScanRequestError::malformed); }
        return NamedScanBody{named->get<std::string>()};
    }
    const auto listed = parsed.find("carriers");
    if (listed == parsed.end() || !listed->is_array()) { return std::unexpected(ScanRequestError::malformed); }
    CarrierScanBody carriers;
    for (const auto& item : *listed) {
        if (!item.is_string()) { return std::unexpected(ScanRequestError::malformed); }
        carriers.carriers.push_back(item.get<std::string>());
    }
    return carriers;
}

std::expected<std::optional<std::string>, ScanRequestError> ScanRequestDocuments::plan(std::string_view body) const
{
    constexpr std::string_view blank = " \t\r\n";
    const auto first = body.find_first_not_of(blank);
    if (first == std::string_view::npos) { return std::nullopt; }
    body = body.substr(first, body.find_last_not_of(blank) - first + 1);
    using Json = nlohmann::json;
    unsigned keys = 0;
    const auto parsed = Json::parse(body, [&keys](int, Json::parse_event_t event, Json&) {
        if (event == Json::parse_event_t::key) { ++keys; }
        return true;
    }, false);
    if (!parsed.is_object() || keys > 1) { return std::unexpected(ScanRequestError::malformed); }
    if (keys == 0) { return std::nullopt; }
    const auto named = parsed.find("plan");
    if (named == parsed.end() || !named->is_string()) { return std::unexpected(ScanRequestError::malformed); }
    return named->get<std::string>();
}

} // namespace qvn::delivery
