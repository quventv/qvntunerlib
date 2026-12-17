#include <cstddef>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "qvntuner/scan_request.hpp"

using qvntuner::CarrierSpec;
using qvntuner::ChosenCarriers;
using qvntuner::Error;

namespace {

/// @brief Parses a carrier and fails the case when it is refused.
/// @param text The spelling.
/// @return The carrier.
CarrierSpec carrier(const char* text)
{
    auto parsed = CarrierSpec::parse(text);
    REQUIRE(parsed);
    return *parsed;
}

} // namespace

TEST_CASE("A carrier is checked once and carries its full spelling and its frequency", "[session][scan_request]")
{
    CHECK(carrier("546000000").text() == "t:546000000:8000000");
    CHECK(carrier("546000000").frequency_hz() == 546'000'000);
    CHECK(carrier("a:177000000").text() == "a:177000000");
    CHECK(carrier("546000000") == carrier("t:546000000:8000000"));
    CHECK_FALSE(carrier("546000000") == carrier("t2:546000000:8000000"));
    for (const auto* refused : {"", "abc", "0", "t:", "t:546000000:9000000", "x:546000000", " 546000000", "546000000 ", "-1", "t:546000000:8000000:1:1", "t2:546000000:8000000:256"}) {
        INFO(refused);
        const auto parsed = CarrierSpec::parse(refused);
        REQUIRE_FALSE(parsed);
        CHECK(parsed.error() == Error::invalid_carrier);
    }
}

TEST_CASE("A request of chosen carriers holds one to 64 carriers of distinct tunings in the order given", "[session][scan_request]")
{
    const auto two = ChosenCarriers::make({carrier("600000000"), carrier("546000000")});
    REQUIRE(two);
    CHECK(two->carriers().front().frequency_hz() == 600'000'000);

    CHECK(ChosenCarriers::make({}).error() == Error::invalid_carrier);
    CHECK(ChosenCarriers::make({carrier("546000000"), carrier("t:546000000:8000000")}).error() == Error::invalid_carrier);
    CHECK(ChosenCarriers::make({carrier("546000000"), carrier("t2:546000000:8000000")}));

    std::vector<CarrierSpec> many;
    for (std::size_t at = 0; at < ChosenCarriers::most; ++at) { many.push_back(carrier(std::to_string(474'000'000 + at * 8'000'000).c_str())); }
    CHECK(ChosenCarriers::make(many));
    many.push_back(carrier("900000000"));
    CHECK(ChosenCarriers::make(many).error() == Error::invalid_carrier);
}