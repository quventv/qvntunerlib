#include <catch2/catch_test_macros.hpp>

#include "host/refusal_log_level.hpp"

TEST_CASE("A session refused for a held or absent tuner is not logged as an error, and a fault is", "[host][log]")
{
    constexpr qvn::host::RefusalLogLevel level;
    CHECK(level.of(qvntuner::Error::tuner_busy) == spdlog::level::info);
    CHECK(level.of(qvntuner::Error::tuner_gone) == spdlog::level::warn);
    CHECK(level.of(qvntuner::Error::tuner_failed) == spdlog::level::err);
    CHECK(level.of(qvntuner::Error::backend_unavailable) == spdlog::level::err);
}
