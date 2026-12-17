#include <string>

#include "adapters/tsduck/tsduck_c.h"
#include "adapters/tsduck/tsduck_decoding.hpp"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("The proxy eagerly names a refused ABI instead of calling missing entry points", "[tsduck][proxy][refusal]")
{
    const auto decoder = qvn::adapters::TsduckDecoding::open();
    REQUIRE_FALSE(decoder.has_value());
#ifdef QVN_TD_WRONG_VERSION
    CHECK(decoder.error().find(QVN_TD_BRIDGE_FILE ": found 1, expected 2") != std::string::npos);
#elif defined(QVN_TD_OLD_MINOR)
    CHECK(decoder.error().find(QVN_TD_BRIDGE_FILE ": found 2.3, expected 2." + std::to_string(QVN_TD_ABI_MINOR)) != std::string::npos);
#else
    CHECK(decoder.error().find(QVN_TD_BRIDGE_FILE ": unavailable, expected 2") != std::string::npos);
#endif
}
