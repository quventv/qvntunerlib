#include <atomic>
#include <chrono>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include "refusal.hpp"

#include "application/multiplex_sharing.hpp"
#include "../support/precondition_trap.hpp"

using namespace qvn::application;
using qvn::domain::Frequency;
using qvn::domain::Plp;

namespace {

template<typename Claim>
concept CanLeaseMultiplex = requires(MultiplexSharing& sharing, const MultiplexKey& key) { sharing.lease<Claim>(key); };
struct UnknownClaim { [[maybe_unused]] static constexpr Requester requester = Requester::recording; };
static_assert(CanLeaseMultiplex<ViewerClaim> && CanLeaseMultiplex<RecordingClaim>);
static_assert(!CanLeaseMultiplex<ScanClaim> && !CanLeaseMultiplex<RefreshClaim> && !CanLeaseMultiplex<UnknownClaim>);


MultiplexKey mux(std::uint64_t hertz, std::optional<Plp> plp = std::nullopt)
{
    return MultiplexKeyReader().read(qvn::domain::TerrestrialMultiplex(Frequency::from_hertz(hertz).value(), 8'000'000, plp));
}

} // namespace

TEST_CASE("Two viewers of one multiplex share one tuner", "[application][sharing]")
{
    MultiplexSharing sharing(2, std::chrono::milliseconds(200));

    const auto first = sharing.lease<ViewerClaim>(mux(546'000'000));
    const auto second = sharing.lease<ViewerClaim>(mux(546'000'000));

    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    CHECK(first->tuner() == second->tuner());
    CHECK_FALSE(sharing.locked_to(1).has_value());
}

TEST_CASE("The same carrier on another pipe is another multiplex", "[application][sharing]")
{
    MultiplexSharing sharing(2, std::chrono::milliseconds(200));

    const auto base = sharing.lease<ViewerClaim>(mux(546'000'000, Plp::from(0).value()));
    const auto other = sharing.lease<ViewerClaim>(mux(546'000'000, Plp::from(1).value()));

    REQUIRE(base.has_value());
    REQUIRE(other.has_value());
    CHECK(base->tuner() != other->tuner());
}

TEST_CASE("A viewer is refused when every tuner is locked elsewhere, and keeps no share", "[application][sharing]")
{
    MultiplexSharing sharing(1, std::chrono::milliseconds(200));
    const auto holder = sharing.lease<ViewerClaim>(mux(546'000'000));

    const auto refused = sharing.lease<ViewerClaim>(mux(522'000'000));

    REQUIRE_FALSE(refused.has_value());
    CHECK(refusal_of(refused) == LeaseError::tuner_busy);
    CHECK(code_of(refused.error()) == "tuner.busy");
    CHECK(sharing.locked_to(0) == mux(546'000'000));
    CHECK_FALSE(holder->revoked());
}

TEST_CASE("A recording takes the tuner viewers hold, and every one of them is told", "[application][sharing]")
{
    MultiplexSharing sharing(1, std::chrono::milliseconds(200));
    const auto first = sharing.lease<ViewerClaim>(mux(546'000'000));
    const auto second = sharing.lease<ViewerClaim>(mux(546'000'000));

    const auto recording = sharing.lease<RecordingClaim>(mux(522'000'000));

    REQUIRE(recording.has_value());
    CHECK(first->revoked());
    CHECK(second->revoked());
    CHECK_FALSE(recording->revoked());
    CHECK(sharing.locked_to(0) == mux(522'000'000));
}

TEST_CASE("A recording never takes a tuner another recording holds", "[application][sharing]")
{
    MultiplexSharing sharing(1, std::chrono::milliseconds(200));
    const auto running = sharing.lease<RecordingClaim>(mux(546'000'000));
    const auto watching = sharing.lease<ViewerClaim>(mux(546'000'000));

    const auto refused = sharing.lease<RecordingClaim>(mux(522'000'000));

    REQUIRE_FALSE(refused.has_value());
    CHECK_FALSE(running->revoked());
    CHECK_FALSE(watching->revoked());
}

TEST_CASE("A revoked viewer that leaves late does not free the recording's tuner", "[application][sharing]")
{
    MultiplexSharing sharing(1, std::chrono::milliseconds(200));
    auto viewer = std::make_optional(sharing.lease<ViewerClaim>(mux(546'000'000)).value());
    const auto recording = sharing.lease<RecordingClaim>(mux(522'000'000));

    viewer.reset();

    CHECK(sharing.locked_to(0) == mux(522'000'000));
    CHECK_FALSE(sharing.lease<ViewerClaim>(mux(546'000'000)).has_value());
}

TEST_CASE("The tuner is free once its last holder leaves, in any order", "[application][sharing]")
{
    MultiplexSharing sharing(1, std::chrono::milliseconds(200));
    auto first = std::make_optional(sharing.lease<ViewerClaim>(mux(546'000'000)).value());
    auto second = std::make_optional(sharing.lease<ViewerClaim>(mux(546'000'000)).value());

    first.reset();
    CHECK(sharing.locked_to(0).has_value());
    second.reset();

    CHECK_FALSE(sharing.locked_to(0).has_value());
    CHECK(sharing.lease<ViewerClaim>(mux(522'000'000)).has_value());
}

TEST_CASE("A moved lease releases once", "[application][sharing]")
{
    MultiplexSharing sharing(1, std::chrono::milliseconds(200));
    {
        auto lease = sharing.lease<ViewerClaim>(mux(546'000'000)).value();
        auto moved = std::move(lease);
        CHECK(lease.revoked());
        const qvn::testing::PreconditionTrap trap;
        CHECK_THROWS_AS(lease.tuner(), qvn::testing::PreconditionViolation);
        auto other = sharing.lease<ViewerClaim>(mux(546'000'000)).value();
        other = std::move(moved);
        CHECK(moved.revoked());
        CHECK_THROWS_AS(moved.tuner(), qvn::testing::PreconditionViolation);
        CHECK(sharing.locked_to(0).has_value());
    }

    CHECK_FALSE(sharing.locked_to(0).has_value());
}

TEST_CASE("Only a live lease from the owning sharing can be its last recording", "[application][sharing]")
{
    using namespace std::chrono_literals;
    MultiplexSharing first(2, 200ms);
    MultiplexSharing other(1, 200ms);
    MultiplexSharing empty(0, 200ms);
    const auto viewer = first.lease<ViewerClaim>(mux(498'000'000));
    REQUIRE(viewer);
    auto held = first.lease<RecordingClaim>(mux(546'000'000));
    REQUIRE(held);
    REQUIRE(held->tuner() == 1);
    CHECK(first.last(*held));
    CHECK_FALSE(other.last(*held));
    CHECK_FALSE(empty.last(*held));

    const auto moved = std::move(*held);
    CHECK_FALSE(first.last(*held));
    CHECK(first.last(moved));
}

TEST_CASE("No tuner leases nothing", "[application][sharing]")
{
    MultiplexSharing sharing(0, std::chrono::milliseconds(200));

    CHECK(refusal_of(sharing.lease<ViewerClaim>(mux(546'000'000))) == LeaseError::tuner_busy);
    CHECK(refusal_of(sharing.lease<RecordingClaim>(mux(546'000'000))) == LeaseError::tuner_busy);
    CHECK_FALSE(sharing.locked_to(0).has_value());
}

TEST_CASE("Many threads leasing and leaving leave every tuner free", "[application][sharing]")
{
    MultiplexSharing sharing(2, std::chrono::milliseconds(200));
    {
        std::vector<std::jthread> workers;
        for (int worker = 0; worker < 8; ++worker) {
            workers.emplace_back([&sharing, worker] {
                for (int round = 0; round < 2000; ++round) {
                    const auto key = mux(498'000'000 + 8'000'000 * static_cast<std::uint64_t>((worker + round) % 3));
                    if (worker % 4 == 0) {
                        auto lease = sharing.lease<RecordingClaim>(key);
                    } else {
                        auto lease = sharing.lease<ViewerClaim>(key);
                    }
                }
            });
        }
    }

    CHECK_FALSE(sharing.locked_to(0).has_value());
    CHECK_FALSE(sharing.locked_to(1).has_value());
}
TEST_CASE("One satellite frequency on two polarisations is two multiplexes", "[application][sharing]")
{
    using qvn::domain::Polarisation;
    using qvn::domain::SatelliteGeneration;
    using qvn::domain::SatelliteMultiplex;
    const auto transponder = Frequency::from_hertz(11'766'000'000).value();
    const auto horizontal = MultiplexKeyReader().read(SatelliteMultiplex(transponder, Polarisation::horizontal, 29'900'000, SatelliteGeneration::second));
    const auto vertical = MultiplexKeyReader().read(SatelliteMultiplex(transponder, Polarisation::vertical, 29'900'000, SatelliteGeneration::second));
    MultiplexSharing sharing(1, std::chrono::milliseconds(200));

    const auto first = sharing.lease<ViewerClaim>(horizontal);

    REQUIRE(first.has_value());
    CHECK(horizontal != vertical);
    CHECK_FALSE(sharing.lease<ViewerClaim>(vertical).has_value());
    CHECK(sharing.lease<ViewerClaim>(horizontal).has_value());
}
TEST_CASE("A recording waits for a revoked scan to close before holding its tuner", "[application][sharing][recordings]")
{
    using namespace std::chrono_literals;
    MultiplexSharing sharing(1, 5s);
    auto scan = std::make_optional(sharing.reserve().value());
    std::atomic<bool> acquired{false};
    std::atomic<bool> finished{false};
    std::jthread recording([&] {
        const auto held = sharing.lease<RecordingClaim>(mux(546'000'000));
        acquired = held.has_value();
        finished = true;
        while (held && acquired) {
            std::this_thread::yield();
        }
    });
    const auto until = std::chrono::steady_clock::now() + 2s;
    while (!scan->revoked() && std::chrono::steady_clock::now() < until) {
        std::this_thread::yield();
    }
    CHECK(scan->revoked());
    CHECK_FALSE(finished);
    CHECK_FALSE(sharing.locked_to(0));
    CHECK_FALSE(sharing.reserve());
    scan.reset();
    const auto handoff = std::chrono::steady_clock::now() + 2s;
    while (!finished && std::chrono::steady_clock::now() < handoff) {
        std::this_thread::yield();
    }
    CHECK(finished);
    CHECK(acquired);
    CHECK(sharing.locked_to(0) == mux(546'000'000));
    acquired = false;
    recording.join();
}

TEST_CASE("A scan that closes too late is never retuned underneath", "[application][sharing][recordings]")
{
    using namespace std::chrono_literals;
    MultiplexSharing sharing(1, 20ms);
    auto scan = sharing.reserve();
    REQUIRE(scan);
    const auto recording = sharing.lease<RecordingClaim>(mux(546'000'000));
    REQUIRE_FALSE(recording);
    CHECK(recording.error() == LeaseError::tuner_busy);
    // The recording gave up, so the scan keeps its tuner.
    CHECK_FALSE(scan->revoked());
    CHECK_FALSE(sharing.locked_to(0));
}

TEST_CASE("Releasing a scan reports its revocation even while a recording waits", "[application][sharing]")
{
    using namespace std::chrono_literals;
    MultiplexSharing sharing(1, 5s);
    auto scan = sharing.reserve();
    REQUIRE(scan);
    std::atomic<bool> acquired{false};
    std::jthread recording([&] {
        const auto held = sharing.lease<RecordingClaim>(mux(546'000'000));
        acquired = held.has_value();
    });
    const auto until = std::chrono::steady_clock::now() + 2s;
    while (!scan->revoked() && std::chrono::steady_clock::now() < until) {
        std::this_thread::yield();
    }
    CHECK(scan->revoked());
    CHECK(sharing.release_scan(*scan));
    recording.join();
    CHECK(acquired);
    auto next = sharing.reserve();
    REQUIRE(next);
    CHECK_FALSE(sharing.release_scan(*next));
}

namespace {

/// @brief Waits for a condition, giving up after two seconds.
/// @param condition The condition.
/// @return Whether it held in time.
template<typename Condition>
bool becomes(Condition condition)
{
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (!condition() && std::chrono::steady_clock::now() < until) {
        std::this_thread::yield();
    }
    return condition();
}

} // namespace

TEST_CASE("A guide refresh takes a tuner nobody holds and frees it on release", "[application][sharing][refresh]")
{
    MultiplexSharing sharing(2, std::chrono::milliseconds(200));
    const auto viewer = sharing.lease<ViewerClaim>(mux(546'000'000));
    REQUIRE(viewer);

    auto refresh = sharing.reserve_for_refresh();

    REQUIRE(refresh);
    CHECK(refresh->tuner() != viewer->tuner());
    CHECK_FALSE(refresh->revoked());
    CHECK_FALSE(sharing.locked_to(refresh->tuner()));
    CHECK_FALSE(sharing.reserve());
    CHECK_FALSE(sharing.release_refresh(*refresh));
    CHECK(sharing.reserve());
}

TEST_CASE("A guide refresh is refused while every tuner is held", "[application][sharing][refresh]")
{
    MultiplexSharing sharing(2, std::chrono::milliseconds(200));
    const auto viewer = sharing.lease<ViewerClaim>(mux(546'000'000));
    auto scan = sharing.reserve();
    REQUIRE(viewer);
    REQUIRE(scan);

    CHECK(refusal_of(sharing.reserve_for_refresh()) == LeaseError::tuner_busy);
    CHECK_FALSE(scan->revoked());
    CHECK_FALSE(viewer->revoked());
    CHECK(refusal_of(MultiplexSharing(0, std::chrono::milliseconds(200)).reserve_for_refresh()) == LeaseError::tuner_busy);
}

TEST_CASE("A scan is not taken by a viewer, and a refresh does not take a scan", "[application][sharing][refresh]")
{
    MultiplexSharing sharing(1, std::chrono::milliseconds(20));
    auto scan = sharing.reserve();
    REQUIRE(scan);

    CHECK(refusal_of(sharing.lease<ViewerClaim>(mux(546'000'000))) == LeaseError::tuner_busy);
    CHECK(refusal_of(sharing.reserve_for_refresh()) == LeaseError::tuner_busy);
    CHECK_FALSE(scan->revoked());
}

TEMPLATE_TEST_CASE("A viewer or a recording waits for a revoked refresh to close before holding its tuner",
    "[application][sharing][refresh]", ViewerClaim, RecordingClaim)
{
    using namespace std::chrono_literals;
    MultiplexSharing sharing(1, 5s);
    auto refresh = sharing.reserve_for_refresh();
    REQUIRE(refresh);
    std::atomic<bool> finished{false};
    std::atomic<bool> acquired{false};
    std::jthread taker([&] {
        const auto held = sharing.lease<TestType>(mux(546'000'000));
        acquired = held.has_value();
        finished = true;
    });

    REQUIRE(becomes([&] { return refresh->revoked(); }));
    CHECK_FALSE(finished);
    CHECK_FALSE(sharing.locked_to(0));
    CHECK(refusal_of(sharing.reserve_for_refresh()) == LeaseError::tuner_busy);
    CHECK(sharing.release_refresh(*refresh));
    taker.join();

    CHECK(acquired);
    CHECK_FALSE(sharing.locked_to(0).has_value());
    CHECK(sharing.reserve_for_refresh());
}

TEMPLATE_TEST_CASE("A refresh that closes too late is never retuned underneath", "[application][sharing][refresh]", ViewerClaim, RecordingClaim)
{
    MultiplexSharing sharing(1, std::chrono::milliseconds(20));
    auto refresh = sharing.reserve_for_refresh();
    REQUIRE(refresh);

    const auto taker = sharing.lease<TestType>(mux(546'000'000));

    REQUIRE_FALSE(taker);
    CHECK(taker.error() == LeaseError::tuner_busy);
    // The taker gave up, so the refresh keeps its tuner.
    CHECK_FALSE(refresh->revoked());
    CHECK_FALSE(sharing.locked_to(0));
    CHECK_FALSE(sharing.release_refresh(*refresh));
    CHECK(sharing.lease<ViewerClaim>(mux(546'000'000)));
}

TEST_CASE("A recording takes a refresh before it takes the tuner of a viewer", "[application][sharing][refresh]")
{
    using namespace std::chrono_literals;
    MultiplexSharing sharing(2, 5s);
    const auto viewer = sharing.lease<ViewerClaim>(mux(546'000'000));
    auto refresh = sharing.reserve_for_refresh();
    REQUIRE(viewer);
    REQUIRE(refresh);
    std::optional<std::size_t> recorded;
    std::jthread recording([&] {
        const auto held = sharing.lease<RecordingClaim>(mux(578'000'000));
        if (held) { recorded = held->tuner(); }
    });

    REQUIRE(becomes([&] { return refresh->revoked(); }));
    CHECK_FALSE(viewer->revoked());
    const std::size_t refreshed = refresh->tuner();
    CHECK(sharing.release_refresh(*refresh));
    recording.join();

    REQUIRE(recorded);
    CHECK(*recorded == refreshed);
    CHECK_FALSE(viewer->revoked());
}

TEST_CASE("A viewer of the carrier a refresh is on takes no tuner from it", "[application][sharing][refresh]")
{
    MultiplexSharing sharing(2, std::chrono::milliseconds(200));
    const auto first = sharing.lease<ViewerClaim>(mux(546'000'000));
    auto refresh = sharing.reserve_for_refresh();
    REQUIRE(first);
    REQUIRE(refresh);

    const auto second = sharing.lease<ViewerClaim>(mux(546'000'000));

    REQUIRE(second);
    CHECK(second->tuner() == first->tuner());
    CHECK_FALSE(refresh->revoked());
}

TEST_CASE("Releasing a refresh of another sharing releases nothing", "[application][sharing][refresh]")
{
    MultiplexSharing sharing(1, std::chrono::milliseconds(200));
    MultiplexSharing other(1, std::chrono::milliseconds(200));
    auto foreign = other.reserve_for_refresh();
    REQUIRE(foreign);

    CHECK_FALSE(sharing.release_refresh(*foreign));
    CHECK_FALSE(other.reserve_for_refresh());
    CHECK_FALSE(other.release_refresh(*foreign));
    CHECK(other.reserve_for_refresh());
}

TEST_CASE("Refreshes, viewers and recordings contending leave every tuner free", "[application][sharing][refresh]")
{
    MultiplexSharing sharing(2, std::chrono::milliseconds(50));
    {
        std::vector<std::jthread> workers;
        for (int worker = 0; worker < 9; ++worker) {
            workers.emplace_back([&sharing, worker] {
                for (int round = 0; round < 1000; ++round) {
                    const auto key = mux(498'000'000 + 8'000'000 * static_cast<std::uint64_t>((worker + round) % 3));
                    if (worker % 3 == 0) {
                        auto refresh = sharing.reserve_for_refresh();
                        for (int look = 0; refresh && look < 50 && !refresh->revoked(); ++look) {
                            std::this_thread::yield();
                        }
                        if (refresh) { static_cast<void>(sharing.release_refresh(*refresh)); }
                    } else if (worker % 3 == 1) {
                        auto lease = sharing.lease<ViewerClaim>(key);
                    } else {
                        auto lease = sharing.lease<RecordingClaim>(key);
                    }
                }
            });
        }
    }

    CHECK_FALSE(sharing.locked_to(0).has_value());
    CHECK_FALSE(sharing.locked_to(1).has_value());
    const auto first = sharing.reserve_for_refresh();
    const auto second = sharing.reserve_for_refresh();
    CHECK(first);
    CHECK(second);
}

TEST_CASE("A recording that gives up waiting for a scan leaves the scan unrevoked, so neither loses", "[application][sharing][revocation]")
{
    MultiplexSharing sharing(1, std::chrono::milliseconds(60));
    auto scan = sharing.reserve();
    REQUIRE(scan.has_value());
    // The scan ignores the revocation past the wait.
    const auto recording = sharing.lease<RecordingClaim>(mux(546'000'000));
    REQUIRE_FALSE(recording.has_value());
    CHECK(refusal_of(recording) == LeaseError::tuner_busy);
    CHECK_FALSE(scan->revoked());
    CHECK_FALSE(sharing.release_scan(*scan));
}

TEST_CASE("A recording that takes the tuner from its viewers replaces them whole and leaves the slot as the recording holds it", "[application][sharing][revocation]")
{
    MultiplexSharing sharing(1, std::chrono::milliseconds(60));
    const auto first = sharing.lease<ViewerClaim>(mux(546'000'000));
    const auto second = sharing.lease<ViewerClaim>(mux(546'000'000));
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    const auto recording = sharing.lease<RecordingClaim>(mux(682'000'000));
    REQUIRE(recording.has_value());
    CHECK(first->revoked());
    CHECK(second->revoked());
    CHECK_FALSE(recording->revoked());
    const auto views = sharing.view();
    REQUIRE(views.size() == 1);
    CHECK(views[0].viewers == 0);
    CHECK(views[0].recordings == 1);
    CHECK(views[0].multiplex == mux(682'000'000));
}