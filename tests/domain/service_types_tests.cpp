#include <cstdint>
#include <map>
#include <optional>

#include <catch2/catch_test_macros.hpp>

#include "../support/present.hpp"
#include "domain/service_types.hpp"

using namespace qvn::domain;

TEST_CASE("Each service type the library classifies names its kind and, when it says so, its picture size", "[domain][service-types]")
{
    /// @brief What a service type means.
    struct Expected {
        /// @brief The kind of the service.
        ServiceKind kind;
        /// @brief Whether the picture is high definition, when the type says so.
        std::optional<bool> high_definition;
    };
    const std::map<std::uint8_t, Expected> listed{
        {0x01, {ServiceKind::television, std::nullopt}}, {0x02, {ServiceKind::radio, std::nullopt}}, {0x03, {ServiceKind::data, std::nullopt}},
        {0x04, {ServiceKind::television, std::nullopt}}, {0x05, {ServiceKind::television, std::nullopt}}, {0x06, {ServiceKind::television, std::nullopt}},
        {0x07, {ServiceKind::radio, std::nullopt}},
        {0x0A, {ServiceKind::radio, std::nullopt}}, {0x0B, {ServiceKind::television, std::nullopt}}, {0x0C, {ServiceKind::data, std::nullopt}},
        {0x10, {ServiceKind::data, std::nullopt}}, {0x11, {ServiceKind::television, true}}, {0x16, {ServiceKind::television, false}},
        {0x17, {ServiceKind::television, false}}, {0x18, {ServiceKind::television, false}}, {0x19, {ServiceKind::television, true}},
        {0x1A, {ServiceKind::television, true}}, {0x1B, {ServiceKind::television, true}}, {0x1C, {ServiceKind::television, true}},
        {0x1D, {ServiceKind::television, true}}, {0x1E, {ServiceKind::television, true}},
        {0x1F, {ServiceKind::television, std::nullopt}}, {0x20, {ServiceKind::television, true}}};

    for (int type = 0; type <= 255; ++type) {
        CAPTURE(type);
        const auto meaning = ServiceTypes().meaning_of(static_cast<std::uint8_t>(type));
        const auto expected = listed.find(static_cast<std::uint8_t>(type));
        if (expected == listed.end()) {
            CHECK_FALSE(meaning.has_value());
            continue;
        }
        REQUIRE(meaning.has_value());
        CHECK(qvn::testing::present(meaning).kind == expected->second.kind);
        CHECK(qvn::testing::present(meaning).high_definition == expected->second.high_definition);
    }
}
