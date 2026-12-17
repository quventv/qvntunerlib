#include <atomic>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/device_passport_fixtures.hpp"
#include "../support/event_log.hpp"
#include "../support/eventually.hpp"
#include "application/device_capability_probe.hpp"
#include "fake_backend.hpp"
#include "qvntuner/scan_request.hpp"
#include "qvntuner/teletext.hpp"

using namespace qvntuner;
namespace testing = qvn::testing;
namespace application = qvn::application;

namespace {

/// @brief Reads a passport the case decides.
class Probe final : public application::DeviceCapabilityProbe {
public:
    /// @brief Takes the switch the case sets.
    /// @param fails Whether a reading fails.
    explicit Probe(std::shared_ptr<std::atomic<bool>> fails) : fails_(std::move(fails)) {}

    /// @inheritdoc
    [[nodiscard]] std::expected<application::DevicePassport, application::TunerError> probe(const application::TunerDevice&, std::size_t) const override
    {
        if (fails_->load()) { return std::unexpected(application::TunerError::gone); }
        return qvn::testing::bare_passport();
    }

private:
    /// @brief Whether a reading fails.
    std::shared_ptr<std::atomic<bool>> fails_;
};

/// @brief Takes the teletext events and keeps none.
class QuietTeletext final : public TeletextSink {
public:
    /// @inheritdoc
    void deliver(const TeletextEvent&) noexcept override {}
};

/// @brief Counts the lease events it hears.
class LeaseCounter final : public Sink<LeaseEvent> {
public:
    /// @inheritdoc
    void deliver(const LeaseEvent&) noexcept override { ++heard; }
    /// @brief How many events were heard.
    std::atomic<unsigned> heard{0};
};

/// @brief Makes a channel on a terrestrial carrier.
/// @param number The assigned number.
/// @return The channel.
application::Channel channel(std::uint32_t number)
{
    return application::Channel{application::NumberedService{application::ScannedService{1, 1, qvn::domain::ServiceId(static_cast<std::uint16_t>(0x10 + number)), std::nullopt, "Rete"}, number},
        std::make_shared<qvn::domain::TerrestrialMultiplex>(*qvn::domain::Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt)};
}

/// @brief A session over a fake backend with one channel, one device and a probe.
struct Rig {
    /// @brief Makes the session.
    Rig()
    {
        auto dependencies = testing::dependencies_for(state, {channel(5)});
        dependencies.probe = std::make_unique<Probe>(fails);
        session.emplace(testing::session_from(std::move(dependencies)));
        const std::scoped_lock lock(state->mutex);
        state->devices = {application::TunerDevice{"Stick", "", {"DVB-T"}}};
    }

    /// @brief The state of the fake backend.
    std::shared_ptr<testing::FakeBackendState> state = std::make_shared<testing::FakeBackendState>();
    /// @brief Whether the probe fails.
    std::shared_ptr<std::atomic<bool>> fails = std::make_shared<std::atomic<bool>>(false);
    /// @brief The session.
    std::optional<Session> session;
};

/// @brief Counts every event and the events of a kind it did not ask for.
class KindCounter final : public EventSink {
public:
    /// @brief Takes the kind asked for.
    /// @param wanted The kind.
    explicit KindCounter(EventKind wanted) : wanted_(wanted) {}

    /// @inheritdoc
    void deliver(const Event& event) noexcept override
    {
        ++heard;
        const auto kind = kind_of(event.body);
        if (kind && *kind != wanted_) { ++unwanted; }
    }

    /// @brief How many events were heard.
    std::atomic<unsigned> heard{0};
    /// @brief How many were of another kind.
    std::atomic<unsigned> unwanted{0};

private:
    /// @brief The kind asked for.
    EventKind wanted_;
};

} // namespace

TEST_CASE("The health of a session with a restored line-up says so and holds no refusal", "[session][facade]")
{
    Rig rig;
    const auto health = rig.session->health();
    CHECK(health.lineup == LineupOrigin::restored);
    CHECK_FALSE(health.scan_refusal.has_value());
}

TEST_CASE("The leases are listed with their channel and tuner while they are held, and the tuners show the lease before anything opens it", "[session][facade]")
{
    Rig rig;
    REQUIRE(rig.session->recording_leases().has_value());
    CHECK(rig.session->recording_leases()->empty());
    auto lease = rig.session->take_recording(5);
    REQUIRE(lease.has_value());
    const auto listed = rig.session->recording_leases();
    REQUIRE(listed.has_value());
    REQUIRE(listed->size() == 1);
    CHECK((*listed)[0].channel == 5);
    CHECK((*listed)[0].tuner == lease->tuner());
    const auto tuners = rig.session->tuners();
    REQUIRE(tuners.size() == 1);
    CHECK(tuners[0].use == TunerUse::recording);
    CHECK(tuners[0].channel == 5);
    CHECK(tuners[0].leases == 1);
    CHECK(lease->release().has_value());
    CHECK(rig.session->recording_leases()->empty());
    CHECK(rig.session->tuners()[0].use == TunerUse::free);
    CHECK(rig.session->take_recording(99).error() == Error::unknown_channel);
}

TEST_CASE("A probe holds a tuner and gives it back, is refused when a recording holds the only one and stops without fuss twice", "[session][facade]")
{
    Rig rig;
    const auto carrier = CarrierSpec::parse("t:546000000:8000000");
    REQUIRE(carrier.has_value());
    const auto started = rig.session->start_probe(*carrier);
    REQUIRE(started.has_value());
    CHECK(*started == 0);
    CHECK(rig.session->tuners()[0].use == TunerUse::probing);
    rig.session->stop_probe();
    rig.session->stop_probe();
    CHECK(qvn::testing::eventually([&] { return rig.session->tuners()[0].use == TunerUse::free; }));

    auto lease = rig.session->take_recording(5);
    REQUIRE(lease.has_value());
    const auto refused = rig.session->start_probe(*carrier);
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error() == Error::tuner_busy);
    CHECK(lease->release().has_value());
}

TEST_CASE("A passport is refused for a device the list does not hold, and read for one it does, or refused with the failure of the probe", "[session][facade]")
{
    Rig rig;
    CHECK(rig.session->passport_document(7).error() == Error::unknown_device);
    const auto document = rig.session->passport_document(0);
    REQUIRE(document.has_value());
    CHECK(document->starts_with("{"));
    rig.fails->store(true);
    const auto failed = rig.session->passport_document(0);
    REQUIRE_FALSE(failed.has_value());
    CHECK(failed.error() == Error::tuner_gone);
}

TEST_CASE("A sink of one kind hears that kind and a null sink is refused", "[session][facade]")
{
    Rig rig;
    const auto leases = std::make_shared<LeaseCounter>();
    const auto subscription = rig.session->subscribe_to<LeaseEvent>(leases);
    REQUIRE(subscription.has_value());
    CHECK(rig.session->subscribe_to<LeaseEvent>(std::shared_ptr<Sink<LeaseEvent>>{}).error() == Error::invalid_option);
    auto lease = rig.session->take_recording(5);
    REQUIRE(lease.has_value());
    REQUIRE(qvn::testing::eventually([&] { return leases->heard.load() >= 1; }));
    CHECK(lease->release().has_value());
    REQUIRE(qvn::testing::eventually([&] { return leases->heard.load() >= 2; }));
}

TEST_CASE("The teletext of a channel the line-up does not hold is refused by every call, and a null sink or the last page of the cues by the subscription", "[session][facade]")
{
    Rig rig;
    const auto first = TeletextAddress::from_label("100");
    const auto last = TeletextAddress::from_parts(1, TeletextAddress::last_page);
    REQUIRE(first.has_value());
    REQUIRE(last.has_value());
    CHECK(rig.session->teletext_pages(99).error() == Error::unknown_channel);
    CHECK(rig.session->teletext_page(99, *first).error() == Error::unknown_channel);
    // A sub-code past the last is no page anywhere.
    CHECK(rig.session->teletext_page(99, *first, std::uint16_t{0x3F80}).error() == Error::teletext_page_unknown);
    CHECK(rig.session->teletext_page(99, *first, std::uint16_t{0x3F7F}).error() == Error::unknown_channel);
    const auto sink = std::make_shared<QuietTeletext>();
    CHECK(rig.session->teletext_subscribe(99, TeletextPageChanges{}, sink).error() == Error::unknown_channel);
    CHECK(rig.session->teletext_subscribe(5, TeletextPageChanges{}, nullptr).error() == Error::invalid_option);
    CHECK(rig.session->teletext_subscribe(5, TeletextSubtitleCues{*last}, sink).error() == Error::teletext_page_unknown);
}

TEST_CASE("A subscription with no sink or no kind is refused, and one that asks for a kind hears no other", "[session][facade][events]")
{
    Rig rig;
    const auto counter = std::make_shared<KindCounter>(EventKind::lease);
    CHECK(rig.session->subscribe(nullptr, EventKinds::all()).error() == Error::invalid_option);
    CHECK(rig.session->subscribe(counter, EventKinds{}).error() == Error::invalid_option);

    const auto subscription = rig.session->subscribe(counter, EventKinds{EventKind::lease});
    REQUIRE(subscription.has_value());
    auto lease = rig.session->take_recording(5);
    REQUIRE(lease.has_value());
    CHECK(lease->release().has_value());
    REQUIRE(qvn::testing::eventually([&] { return counter->heard.load() >= 2; }));
    CHECK(counter->unwanted.load() == 0);
}

TEST_CASE("Stopping a scan or a guide refresh that is not running is no error and changes nothing", "[session][facade]")
{
    Rig rig;

    rig.session->stop_scan();
    rig.session->stop_scan();
    rig.session->stop_guide_refresh();
    rig.session->stop_guide_refresh();

    CHECK_FALSE(rig.session->scan_status().running);
    CHECK_FALSE(rig.session->guide_refresh_status().running);
    CHECK(rig.session->channels().size() == 1);
}

TEST_CASE("The signal of a session has one place for each tuner and none holds a reading while nothing probes", "[session][facade]")
{
    Rig rig;

    const auto readings = rig.session->signal();

    REQUIRE(readings.size() == rig.session->tuners().size());
    for (const auto& reading : readings) { CHECK_FALSE(reading.has_value()); }
}