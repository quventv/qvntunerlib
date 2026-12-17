#include <cstddef>
#include <fstream>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include "application/device_passport_documents.hpp"
#include "device_passport_fixtures.hpp"

using namespace qvn;

namespace {

/// @brief Reads the shared cases.
/// @return The document.
nlohmann::json cases()
{
    std::ifstream file(QVN_CONTRACT_DIR "/devicePassportCases.json");
    return nlohmann::json::parse(file);
}

/// @brief Gets the body of a document of the cases.
/// @param all The shared cases.
/// @param at The position of the document.
/// @return The body.
std::string body_of(const nlohmann::json& all, std::size_t at)
{
    return all.at("documents").at(at).at("body").get<std::string>();
}

} // namespace

TEST_CASE("The shared passport cases are the documents the library writes", "[passport][contract]")
{
    const auto all = cases();
    REQUIRE(all.at("documents").size() == 2);
    const auto library = all.at("library").get<std::string>();

    CHECK(application::DevicePassportDocuments().describe(testing::bare_passport(), library) == body_of(all, 0));
    CHECK(application::DevicePassportDocuments().describe(testing::full_passport(), library) == body_of(all, 1));
    CHECK(all.at("schema") == application::DevicePassport::schema);
}

TEST_CASE("Every shared passport case is valid JSON that keeps the field order of the schema", "[passport][contract]")
{
    const std::vector<std::string> top{"schema", "library", "platform", "device", "systems", "measures", "probe", "notices", "trial"};
    const auto all = cases();
    for (std::size_t at = 0; at < all.at("documents").size(); ++at) {
        const auto document = nlohmann::ordered_json::parse(body_of(all, at));
        std::vector<std::string> keys;
        for (const auto& [key, value] : document.items()) { keys.push_back(key); }
        CHECK(keys == top);
    }
}
