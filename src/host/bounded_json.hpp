#pragma once

#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

namespace qvn::host {

/// @brief Parses a snapshot that a hostile or damaged file may have shaped.
/// @details Only the files of the persistence library include this header, which names the JSON library.
class BoundedJson final {
public:
    /// @brief Parses a document.
    /// @param contents The text.
    /// @param deepest The deepest nesting allowed.
    /// @return The document.
    /// @exception std::invalid_argument The nesting is deeper than allowed or an object repeats a key.
    /// @exception nlohmann::json::exception The text is not JSON.
    [[nodiscard]] nlohmann::json parse(std::string_view contents, int deepest = 8) const
    {
        using Json = nlohmann::json;
        std::map<int, std::set<std::string>> object_keys;
        auto bounded = [&object_keys, deepest](int depth, Json::parse_event_t event, Json& parsed) {
            if (depth > deepest) { throw std::invalid_argument("snapshot nesting exceeds bound"); }
            if (event == Json::parse_event_t::object_start) { object_keys[depth + 1].clear(); }
            if (event == Json::parse_event_t::key && !object_keys[depth].insert(parsed.get<std::string>()).second) {
                throw std::invalid_argument("duplicate snapshot key");
            }
            if (event == Json::parse_event_t::object_end) { object_keys.erase(depth + 1); }
            return true;
        };
        return Json::parse(contents, bounded);
    }
};

} // namespace qvn::host
