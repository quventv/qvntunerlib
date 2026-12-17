#pragma once

#include <functional>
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
    /// @brief Receives an element of the document the moment it is complete, with the key of the value that holds it.
    using Element = std::function<void(const std::string&, nlohmann::json&)>;

    /// @brief Parses a document.
    /// @param contents The text.
    /// @param deepest The deepest nesting allowed.
    /// @return The document.
    /// @exception std::invalid_argument The nesting is deeper than allowed or an object repeats a key.
    /// @exception nlohmann::json::exception The text is not JSON.
    [[nodiscard]] nlohmann::json parse(std::string_view contents, int deepest = 8) const
    {
        return read(contents, deepest, nullptr, 0);
    }

    /// @brief Parses a document and hands each object at one depth to a function, keeping none of them in the result.
    /// @details The tree of a large document is several times the size of its text; an array of many objects is read one
    /// object at a time instead, so only the object in hand is a tree.
    /// @param contents The text.
    /// @param deepest The deepest nesting allowed.
    /// @param depth The depth of the objects to hand over: zero is the document, one the values of its keys, two the objects of an array so held.
    /// @param element Receives each object of that depth once it is complete, with the key at the depth above it, which names the list or the object that holds it, or an empty text at the depth zero; what it throws leaves this function.
    /// @return The document without those objects.
    /// @exception std::invalid_argument The nesting is deeper than allowed, an object repeats a key, or `element` refused an object.
    /// @exception nlohmann::json::exception The text is not JSON, or `element` met a value it could not read.
    [[nodiscard]] nlohmann::json parse(std::string_view contents, int deepest, int depth, const Element& element) const
    {
        return read(contents, deepest, &element, depth);
    }

private:
    /// @brief Parses a document, handing the objects of one depth to a function when one is given.
    /// @param contents The text.
    /// @param deepest The deepest nesting allowed.
    /// @param element Receives each object of the depth, or null.
    /// @param depth The depth of the objects to hand over.
    /// @return The document without those objects.
    /// @exception std::invalid_argument The nesting is deeper than allowed, an object repeats a key, or `element` refused an object.
    /// @exception nlohmann::json::exception The text is not JSON.
    [[nodiscard]] nlohmann::json read(std::string_view contents, int deepest, const Element* element, int depth) const
    {
        using Json = nlohmann::json;
        std::map<int, std::set<std::string>> object_keys;
        std::map<int, std::string> last_key;
        auto bounded = [&object_keys, &last_key, deepest, element, depth](int at, Json::parse_event_t event, Json& parsed) {
            if (at > deepest) { throw std::invalid_argument("snapshot nesting exceeds bound"); }
            if (event == Json::parse_event_t::object_start) { object_keys[at + 1].clear(); }
            if (event == Json::parse_event_t::key) {
                last_key[at] = parsed.get<std::string>();
                if (!object_keys[at].insert(last_key[at]).second) { throw std::invalid_argument("duplicate snapshot key"); }
            }
            if (event == Json::parse_event_t::object_end) { object_keys.erase(at + 1); }
            if (element != nullptr && event == Json::parse_event_t::object_end && at == depth) {
                (*element)(depth > 0 ? last_key[depth - 1] : std::string(), parsed);
                return false;
            }
            return true;
        };
        return Json::parse(contents, bounded);
    }
};

} // namespace qvn::host
