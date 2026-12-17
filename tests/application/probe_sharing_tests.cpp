#include <atomic>
#include <chrono>
#include <optional>
#include <thread>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "../support/eventually.hpp"
#include "application/multiplex_sharing.hpp"
#include "refusal.hpp"

using namespace qvn::application;
using namespace std::chrono_literals;
using qvn::domain::Frequency;

namespace {

/// @brief Names a claim that can be leased with a multiplex; a probe cannot.
/// @tparam Claim The claim.
template <class Claim>
concept CanLease = requires(MultiplexSharing& sharing, const MultiplexKey& key) { sharing.template lease<Claim>(key); };
static_assert(!CanLease<ProbeClaim>);

/// @brief Makes the key of a terrestrial multiplex.
/// @param hertz The frequency.
/// @return The key.
MultiplexKey mux(std::uint64_t hertz)
{
    return MultiplexKeyReader().read(qvn::domain::TerrestrialMultiplex(Frequency::from_hertz(hertz).value(), 8'000'000, std::nullopt));
}

/// @brief Plays a probe holder: gives the tuner up when taken.
class ProbeHolder {
public:
    /// @brief Holds a lease and watches it.
    /// @param lease The lease of the probe.
    explicit ProbeHolder(Lease<ProbeClaim> lease) : lease_(std::move(lease)), watcher_([this](const std::stop_token& stop) { watch(stop); }) {}

    /// @brief Stops watching.
    ~ProbeHolder() { watcher_.request_stop(); }

    /// @brief Waits until the holder has given the tuner up.
    /// @return `true` if it did in time; otherwise, `false`.
    [[nodiscard]] bool wait_released() const
    {
        return qvn::testing::eventually([this] { return released_.load(); });
    }

private:
    /// @brief Gives the lease up once it is revoked.
    /// @param stop The request to stop.
    void watch(const std::stop_token& stop)
    {
        while (!stop.stop_requested()) {
            if (lease_->revoked()) {
                lease_.reset();
                released_ = true;
                return;
            }
            std::this_thread::yield();
        }
    }

    /// @brief The lease of the probe.
    std::optional<Lease<ProbeClaim>> lease_;
    /// @brief Whether the lease was given up.
    std::atomic<bool> released_{false};
    /// @brief The thread that watches the lease.
    std::jthread watcher_;
};

} // namespace

TEST_CASE("A probe takes a tuner nobody holds and takes nothing from anyone", "[application][sharing][probe]")
{
    MultiplexSharing sharing(1, 200ms);
    const auto viewer = sharing.lease<ViewerClaim>(mux(546'000'000));
    REQUIRE(viewer.has_value());
    const auto refused = sharing.reserve_for_probe();
    REQUIRE_FALSE(refused.has_value());
    CHECK(refusal_of(refused) == LeaseError::tuner_busy);
    CHECK_FALSE(viewer->revoked());
}

TEST_CASE("Two probes need two tuners", "[application][sharing][probe]")
{
    MultiplexSharing sharing(2, 200ms);
    auto first = sharing.reserve_for_probe();
    auto second = sharing.reserve_for_probe();
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    CHECK(first->tuner() != second->tuner());
    CHECK_FALSE(sharing.reserve_for_probe().has_value());
}

TEST_CASE("A viewer takes the tuner from a probe, which is told before the viewer proceeds", "[application][sharing][probe]")
{
    MultiplexSharing sharing(1, 5s);
    ProbeHolder probe(std::move(sharing.reserve_for_probe().value()));
    const auto viewer = sharing.lease<ViewerClaim>(mux(546'000'000));
    REQUIRE(viewer.has_value());
    CHECK(probe.wait_released());
    CHECK(sharing.locked_to(0) == mux(546'000'000));
}

TEST_CASE("A recording takes the tuner from a probe", "[application][sharing][probe]")
{
    MultiplexSharing sharing(1, 5s);
    ProbeHolder probe(std::move(sharing.reserve_for_probe().value()));
    const auto recording = sharing.lease<RecordingClaim>(mux(546'000'000));
    REQUIRE(recording.has_value());
    CHECK(probe.wait_released());
}

TEST_CASE("A scan and a refresh of the guide take the tuner from a probe", "[application][sharing][probe]")
{
    MultiplexSharing sharing(1, 5s);
    {
        ProbeHolder probe(std::move(sharing.reserve_for_probe().value()));
        auto scan = sharing.reserve();
        REQUIRE(scan.has_value());
        CHECK(probe.wait_released());
        CHECK_FALSE(sharing.release_scan(*scan));
    }
    ProbeHolder again(std::move(sharing.reserve_for_probe().value()));
    auto refresh = sharing.reserve_for_refresh();
    REQUIRE(refresh.has_value());
    CHECK(again.wait_released());
    CHECK_FALSE(sharing.release_refresh(*refresh));
}

TEST_CASE("A probe that does not let go leaves the taker refused, and the tuner stays the probe's", "[application][sharing][probe]")
{
    MultiplexSharing sharing(1, 1ms);
    auto probe = sharing.reserve_for_probe();
    REQUIRE(probe.has_value());
    const auto refused = sharing.lease<ViewerClaim>(mux(546'000'000));
    REQUIRE_FALSE(refused.has_value());
    CHECK(refusal_of(refused) == LeaseError::tuner_busy);
    // The taker gave up, so the probe keeps its tuner.
    CHECK_FALSE(probe->revoked());
    CHECK_FALSE(sharing.release_probe(*probe));
    const auto after = sharing.lease<ViewerClaim>(mux(546'000'000));
    CHECK(after.has_value());
}

TEST_CASE("A probe is taken before a refresh of the guide when a viewer needs a tuner", "[application][sharing][probe]")
{
    MultiplexSharing sharing(2, 5s);
    ProbeHolder probe(std::move(sharing.reserve_for_probe().value()));
    auto refresh = sharing.reserve_for_refresh();
    REQUIRE(refresh.has_value());
    const auto viewer = sharing.lease<ViewerClaim>(mux(546'000'000));
    REQUIRE(viewer.has_value());
    CHECK(probe.wait_released());
    CHECK_FALSE(refresh->revoked());
}

TEST_CASE("The view says what holds each tuner", "[application][sharing][probe]")
{
    MultiplexSharing sharing(3, 200ms);
    const auto first = sharing.lease<ViewerClaim>(mux(546'000'000));
    const auto second = sharing.lease<ViewerClaim>(mux(546'000'000));
    const auto recording = sharing.lease<RecordingClaim>(mux(546'000'000));
    const auto probe = sharing.reserve_for_probe();
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    REQUIRE(recording.has_value());
    REQUIRE(probe.has_value());
    const auto view = sharing.view();
    REQUIRE(view.size() == 3);
    CHECK(view[0].viewers == 2);
    CHECK(view[0].recordings == 1);
    CHECK(view[0].multiplex == mux(546'000'000));
    CHECK_FALSE(view[0].reservation.has_value());
    CHECK(view[probe->tuner()].reservation == Requester::probe);
    CHECK(view[probe->tuner()].viewers == 0);
    const std::size_t free_tuner = probe->tuner() == 1 ? 2 : 1;
    CHECK_FALSE(view[free_tuner].multiplex.has_value());
}
