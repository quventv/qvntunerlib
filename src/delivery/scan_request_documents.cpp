#include "delivery/scan_request_documents.hpp"

#include <nlohmann/json.hpp>

namespace qvn::delivery {

std::expected<std::optional<std::string>, ScanRequestError> ScanRequestDocuments::plan(std::string_view body) const
{
    if (body.empty()) { return std::nullopt; }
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
