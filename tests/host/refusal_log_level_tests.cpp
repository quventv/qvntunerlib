#include <catch2/catch_test_macros.hpp>

#include "host/refusal_log_level.hpp"

TEST_CASE("A tuner that is held or absent refuses the session as a warning, and a fault as an error", "[host][log]")
{
    constexpr qvn::host::RefusalLogLevel level;
    CHECK(level.of(qvntuner::Error::tuner_busy) == spdlog::level::warn);
    CHECK(level.of(qvntuner::Error::tuner_gone) == spdlog::level::warn);
    CHECK(level.of(qvntuner::Error::tuner_failed) == spdlog::level::err);
    CHECK(level.of(qvntuner::Error::backend_unavailable) == spdlog::level::err);
}
