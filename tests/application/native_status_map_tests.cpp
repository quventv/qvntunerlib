#include <array>
#include <cstdint>
#include <optional>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "../support/present.hpp"
#include "adapters/native_carrier_wire.hpp"
#include "adapters/native_signal_wire.hpp"
#include "adapters/native_status_map.hpp"
#include "adapters/tsduck/tsduck_status.hpp"
#include "adapters/tsduck/untabled_scan.hpp"

namespace {

/// @brief The codes of a native interface.
enum Wire : std::int32_t { first = 1, second = 2 };

/// @brief The values the codes are read as.
enum class Result { one, two, failure };

/// @brief Maps a code to a value.
constexpr std::array mapping{std::pair{first, Result::one}, std::pair{second, Result::two}};

/// @brief Maps a value to a code.
constexpr std::array reverse{std::pair{Result::one, first}, std::pair{Result::two, second}};

/// @brief Names a pair of types a table can map.
/// @tparam Key The type that is looked up.
/// @tparam Value The type that is found.
template<typename Key, typename Value>
concept Mappable = requires(std::array<std::pair<Key, Value>, 1> table, Key key, Value fallback) {
    qvn::adapters::map_status(table, key, fallback, [](Key) {});
};
static_assert(qvn::adapters::StatusEnum<Wire>);
static_assert(!qvn::adapters::StatusEnum<int>);
static_assert(qvn::adapters::ScopedStatus<Result>);
static_assert(!qvn::adapters::ScopedStatus<Wire>);
static_assert(Mappable<Wire, Result>);
static_assert(Mappable<Result, Wire>);
static_assert(!Mappable<int, Result>);
static_assert(!Mappable<Result, int>);
static_assert(!Mappable<Wire, Wire>);
static_assert(!Mappable<int, int>);
static_assert(qvn::adapters::map_status(mapping, second, Result::failure, [](Wire) {}) == Result::two);
static_assert(qvn::adapters::map_status(reverse, Result::one, first, [](Result) {}) == first);

} // namespace

TEST_CASE("Unknown native status reports exactly once and retains the fallback", "[adapters][status]")
{
    int calls = 0;
    Wire observed = first;
    const auto unknown = static_cast<Wire>(-1);
    const auto report = [&](Wire value) { ++calls; observed = value; };
    CHECK(qvn::adapters::map_status(mapping, first, Result::failure, report) == Result::one);
    CHECK(calls == 0);
    CHECK(qvn::adapters::map_status(mapping, unknown, Result::failure, report) == Result::failure);
    CHECK(calls == 1);
    CHECK(observed == unknown);
}

TEST_CASE("TSDuck status and notice tables preserve every defined value and refuse unknown codes", "[adapters][status]")
{
    const qvn::adapters::TsduckStatus mapper;
    using qvn::application::TunerError;
    const std::array errors{TunerError::busy, TunerError::no_signal, TunerError::gone,
        TunerError::failed, TunerError::plp_required, TunerError::plp_unsupported, TunerError::cancelled,
        TunerError::no_service_table};
    int unknown = 0;
    for (const auto error : errors) {
        const auto written = mapper.write(error, [&](TunerError) { ++unknown; });
        CHECK(mapper.read(written, [&](int32_t) { ++unknown; }) == error);
    }
    CHECK(mapper.read(QVN_TD_INVALID_REQUEST, [&](int32_t) { ++unknown; }) == TunerError::failed);
    CHECK(mapper.read(-1, [&](int32_t) { ++unknown; }) == TunerError::failed);
    CHECK(mapper.read(INT32_MAX, [&](int32_t) { ++unknown; }) == TunerError::failed);
    CHECK(mapper.write(static_cast<TunerError>(-1), [&](TunerError) { ++unknown; }) == QVN_TD_FAILED);
    CHECK(mapper.notice(qvn::adapters::BdaNotice::malformed_id, [&](qvn::adapters::BdaNotice) { ++unknown; }) == QVN_TD_NOTICE_BDA_MALFORMED);
    CHECK(mapper.notice(static_cast<qvn::adapters::BdaNotice>(-1), [&](qvn::adapters::BdaNotice) { ++unknown; }) == -1);
    CHECK(unknown == 4);
}

TEST_CASE("The shared native carrier wire refuses incompatible delivery fields", "[adapters][status]")
{
    using namespace qvn;
    const qvn_native_carrier terrestrial{546000000, 8000000, 0, QVN_NATIVE_TERRESTRIAL, 7, 0, 1};
    CHECK((*adapters::carrier_from_wire(terrestrial))->frequency().hertz() == 546000000);
    auto invalid = terrestrial;
    invalid.second_generation = 0;
    CHECK_FALSE(adapters::carrier_from_wire(invalid));
    invalid = terrestrial;
    invalid.symbol_rate = 6900000;
    CHECK_FALSE(adapters::carrier_from_wire(invalid));
    const qvn_native_carrier cable{546000000, 0, 6900000, QVN_NATIVE_CABLE, -1, 0, 0};
    CHECK(adapters::carrier_from_wire(cable));
    invalid = cable;
    invalid.plp = 0;
    CHECK_FALSE(adapters::carrier_from_wire(invalid));
    const qvn_native_carrier satellite{11700000000, 0, 27500000, QVN_NATIVE_SATELLITE, -1, QVN_NATIVE_VERTICAL, 1};
    CHECK(adapters::carrier_from_wire(satellite));
    invalid = satellite;
    invalid.bandwidth = 8000000;
    CHECK_FALSE(adapters::carrier_from_wire(invalid));
    const qvn_native_carrier atsc{546000000, 0, 0, QVN_NATIVE_ATSC, -1, 0, 0};
    CHECK(adapters::carrier_from_wire(atsc));
    invalid = atsc;
    invalid.second_generation = 1;
    CHECK_FALSE(adapters::carrier_from_wire(invalid));
}

TEST_CASE("Native signal conversion never substitutes lock or an invented percentage for invalid readings", "[adapters][status]")
{
    using namespace qvn;
    const adapters::SignalWire converter;
    qvn_native_signal wire{2, {101, QVN_NATIVE_PERCENT, 0}, {-1, QVN_NATIVE_PERCENT, 0}, {100, QVN_NATIVE_PERCENT, 0}};
    const auto result = converter.read(wire);
    CHECK_FALSE(result.locked);
    CHECK_FALSE(result.strength);
    CHECK_FALSE(result.noise_ratio);
    REQUIRE(result.quality);
    CHECK(result.quality->value == 100);
    const auto invalid = converter.write({true, application::SignalMeasure{-1, application::SignalUnit::percent},
        std::nullopt, application::SignalMeasure{101, application::SignalUnit::percent}});
    CHECK(invalid.locked == 1);
    CHECK(invalid.strength.unit == QVN_NATIVE_ABSENT);
    CHECK(invalid.quality.unit == QVN_NATIVE_ABSENT);
}

TEST_CASE("Every measure unit and scale crosses the signal wire and comes back as it went", "[adapters][status][signal]")
{
    using namespace qvn;
    using application::SignalMeasure;
    using application::SignalScale;
    using application::SignalUnit;
    const adapters::SignalWire converter;
    const std::array scales{SignalScale::unspecified, SignalScale::ses1_level, SignalScale::ses1_quality};
    for (const auto scale : scales) {
        const auto wire = converter.write({true, SignalMeasure{200, SignalUnit::counter, scale}, SignalMeasure{-4200, SignalUnit::millidecibel},
            SignalMeasure{100, SignalUnit::percent}});
        CHECK(wire.strength.unit == QVN_NATIVE_COUNTER);
        const auto back = converter.read(wire);
        REQUIRE(back.strength);
        CHECK(qvn::testing::present(back.strength).scale == scale);
        CHECK(qvn::testing::present(back.strength).value == 200);
        REQUIRE(back.noise_ratio);
        CHECK(qvn::testing::present(back.noise_ratio).unit == SignalUnit::millidecibel);
        CHECK(qvn::testing::present(back.noise_ratio).value == -4200);
        REQUIRE(back.quality);
        CHECK(qvn::testing::present(back.quality).unit == SignalUnit::percent);
    }
    const auto edges = converter.write({false, SignalMeasure{0, SignalUnit::percent}, SignalMeasure{100, SignalUnit::percent}, std::nullopt});
    CHECK(edges.locked == 0);
    CHECK(edges.strength.unit == QVN_NATIVE_PERCENT);
    CHECK(edges.ratio.unit == QVN_NATIVE_PERCENT);
    CHECK(edges.quality.unit == QVN_NATIVE_ABSENT);
    CHECK_FALSE(converter.read(edges).locked);
}

TEST_CASE("A measure whose unit or scale the wire does not know reads as absent or unspecified", "[adapters][status][signal]")
{
    using namespace qvn;
    const adapters::SignalWire converter;
    const qvn_native_signal wire{1, {5, QVN_NATIVE_ABSENT, 0}, {5, QVN_NATIVE_MILLIDECIBEL + 1, 0}, {5, QVN_NATIVE_ABSENT - 1, 0}};
    const auto read = converter.read(wire);
    CHECK(read.locked);
    CHECK_FALSE(read.strength);
    CHECK_FALSE(read.noise_ratio);
    CHECK_FALSE(read.quality);

    const qvn_native_signal scaled{1, {7, QVN_NATIVE_COUNTER, QVN_NATIVE_SCALE_SES1_QUALITY + 1}, {7, QVN_NATIVE_COUNTER, QVN_NATIVE_SCALE_UNKNOWN - 1},
        {7, QVN_NATIVE_COUNTER, QVN_NATIVE_SCALE_SES1_LEVEL}};
    const auto counters = converter.read(scaled);
    REQUIRE(counters.strength);
    CHECK(qvn::testing::present(counters.strength).scale == application::SignalScale::unspecified);
    REQUIRE(counters.noise_ratio);
    CHECK(qvn::testing::present(counters.noise_ratio).scale == application::SignalScale::unspecified);
    REQUIRE(counters.quality);
    CHECK(qvn::testing::present(counters.quality).scale == application::SignalScale::ses1_level);
}

TEST_CASE("A scan without a programme table is told apart from silence by its packets, and keeps any other cause")
{
    using qvn::application::StreamCounts;
    using qvn::application::TunerError;
    const qvn::adapters::UntabledScan scan;
    StreamCounts none{};
    StreamCounts one{};
    one.bytes = 188;
    CHECK(scan.reason(std::nullopt, none) == TunerError::no_signal);
    CHECK(scan.reason(std::nullopt, one) == TunerError::no_service_table);
    CHECK(scan.reason(TunerError::no_signal, none) == TunerError::no_signal);
    CHECK(scan.reason(TunerError::no_signal, one) == TunerError::no_service_table);
    for (const auto other : {TunerError::busy, TunerError::gone, TunerError::failed, TunerError::plp_required, TunerError::plp_unsupported,
             TunerError::cancelled}) {
        CAPTURE(qvn::application::code_of(other));
        CHECK(scan.reason(other, none) == other);
        CHECK(scan.reason(other, one) == other);
    }
}
