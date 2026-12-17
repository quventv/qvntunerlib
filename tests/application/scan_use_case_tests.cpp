#include <array>
#include <deque>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <variant>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "application/scan_use_case.hpp"
#include "embedded_plans.hpp"

using namespace qvn::application;
using qvn::domain::Frequency;
using qvn::domain::Lcn;
using qvn::domain::ServiceId;
using qvn::domain::TerrestrialMultiplex;

namespace {

/// @brief Makes the key of a terrestrial multiplex.
/// @param hertz The frequency.
/// @return The key.
MultiplexKey key(std::uint64_t hertz)
{
    return MultiplexKeyReader().read(TerrestrialMultiplex(Frequency::from_hertz(hertz).value(), 8'000'000u, std::nullopt));
}

/// @brief Makes a scanned service.
/// @param stream The transport stream.
/// @param id The service identifier.
/// @param lcn The logical channel number.
/// @return The service.
ScannedService service(std::uint16_t stream, std::uint16_t id, int lcn)
{
    return ScannedService{1, stream, ServiceId(id), Lcn::from(lcn).value(), "service"};
}

/// @brief Owns carriers and exposes their addresses.
class Carriers final {
public:
    /// @brief Makes the carriers.
    /// @param hertz The frequencies.
    Carriers(std::initializer_list<std::uint64_t> hertz)
    {
        for (const std::uint64_t each : hertz) {
            owned_.emplace_back(Frequency::from_hertz(each).value(), 8'000'000u, std::nullopt);
        }
        for (const auto& multiplex : owned_) {
            asked_.push_back(&multiplex);
        }
    }

    /// @brief Gets the addresses of the carriers.
    /// @return The addresses.
    [[nodiscard]] std::span<const qvn::domain::Multiplex* const> span() const { return asked_; }

private:
    /// @brief The carriers.
    std::deque<qvn::domain::TerrestrialMultiplex> owned_;
    /// @brief Their addresses.
    std::vector<const qvn::domain::Multiplex*> asked_;
};

/// @brief Answers tuning requests from a script.
class ScriptedTuner final : public Tuner {
public:
    /// @brief What a tune is answered with: a failure, or the services the carrier holds.
    using Answer = std::variant<TunerError, std::vector<ScannedService>>;

    /// @brief Sets the answers of a carrier, in turn; the last one stays.
    /// @param hertz The frequency.
    /// @param answers The answers.
    void on(std::uint64_t hertz, std::deque<Answer> answers) { script_[hertz] = std::move(answers); }

    /// @inheritdoc
    std::expected<void, TunerError> tune(const qvn::domain::Multiplex& multiplex, qvn::application::ScanSignalObserver*) override
    {
        tunes.push_back(multiplex.frequency().hertz());
        auto& answers = script_.at(multiplex.frequency().hertz());
        current_ = answers.front();
        if (answers.size() > 1) {
            answers.pop_front();
        }
        if (const auto* error = std::get_if<TunerError>(&current_)) {
            return std::unexpected(*error);
        }
        return {};
    }

    /// @inheritdoc
    std::expected<std::vector<ScannedService>, TunerError> read_services() override
    {
        return std::get<std::vector<ScannedService>>(current_);
    }

    /// @brief The frequencies tuned, in order.
    std::vector<std::uint64_t> tunes;

private:
    /// @brief The answers of each carrier.
    std::map<std::uint64_t, std::deque<Answer>> script_;
    /// @brief The answer of the last tune.
    Answer current_ = TunerError::no_signal;
};

/// @brief What a case needs to scan: the numbering, the use case and a tuner.
struct Rig {
    /// @brief Numbers the channels.
    ChannelNumbering numbering;
    /// @brief The waits made for a busy tuner.
    int waits = 0;
    /// @brief The use case under test.
    ScanUseCase use_case{numbering, [this] { ++waits; }};
    /// @brief The tuner.
    ScriptedTuner tuner;
};

} // namespace

TEST_CASE("A scan numbers the services of every carrier that locks and skips the silent ones", "[application][scan]")
{
    Rig rig;
    rig.tuner.on(498'000'000, {std::vector{service(10, 2, 2)}});
    rig.tuner.on(522'000'000, {TunerError::no_signal});
    rig.tuner.on(546'000'000, {std::vector{service(11, 1, 1), service(11, 3, 2)}});
    const Carriers carriers{498'000'000, 522'000'000, 546'000'000};
    std::vector<ScanProgress> progress;

    const auto report = rig.use_case.scan(rig.tuner, carriers.span(), [&](const ScanProgress& step) { progress.push_back(step); });

    REQUIRE(report.services.size() == 3);
    CHECK(report.services[0].numbered.number == 1);
    CHECK(report.services[1].numbered.service.transport_stream == 10);
    CHECK(report.services[2].numbered.number == 3);
    REQUIRE(report.skipped.size() == 1);
    CHECK(report.skipped[0].reason == TunerError::no_signal);
    CHECK_FALSE(report.interrupted);
    REQUIRE(progress.size() == 3);
    CHECK(progress[1].asked == 2);
    CHECK(progress[1].services == 1);
    CHECK(progress[2].total == 3);
    CHECK(rig.waits == 0);
}

TEST_CASE("A busy tuner is asked again after a wait, and its carrier is still read", "[application][scan]")
{
    Rig rig;
    rig.tuner.on(546'000'000, {TunerError::busy, TunerError::busy, std::vector{service(11, 1, 1)}});
    const Carriers carriers{546'000'000};

    const auto report = rig.use_case.scan(rig.tuner, carriers.span(), {});

    CHECK(report.services.size() == 1);
    CHECK(report.skipped.empty());
    CHECK(rig.waits == 2);
    CHECK(rig.tuner.tunes.size() == 3);
}

TEST_CASE("A tuner that stays busy stops the scan with its carrier pending, losing none", "[application][scan]")
{
    Rig rig;
    rig.tuner.on(498'000'000, {std::vector{service(10, 2, 2)}});
    rig.tuner.on(546'000'000, {TunerError::busy});
    rig.tuner.on(562'000'000, {std::vector{service(12, 5, 5)}});
    std::vector<CarrierAlternatives> groups;
    for (const std::uint64_t hertz : {498'000'000u, 546'000'000u, 562'000'000u}) {
        groups.emplace_back(std::make_shared<TerrestrialMultiplex>(Frequency::from_hertz(hertz).value(), 8'000'000u, std::nullopt));
    }
    ScanCheckpoint checkpoint;

    const auto report = rig.use_case.scan_groups(rig.tuner, groups, checkpoint, {});

    CHECK(report.interrupted);
    CHECK(rig.waits == ScanUseCase::busy_retries);
    CHECK(rig.tuner.tunes.size() == 1 + ScanUseCase::busy_retries + 1);
    CHECK(report.services.size() == 1);
    REQUIRE(report.skipped.size() == 2);
    CHECK(report.skipped[0].multiplex == key(546'000'000));
    CHECK(report.skipped[0].reason == TunerError::busy);
    CHECK(report.skipped[1].multiplex == key(562'000'000));
    CHECK(report.skipped[1].reason == TunerError::busy);
    CHECK(checkpoint.next_group == 1);
    REQUIRE(checkpoint.pending_issue);
    CHECK(checkpoint.pending_issue->reason == TunerError::busy);
    CHECK_FALSE(report.tuner_left());
}

TEST_CASE("A device unplugged mid-scan keeps what was found and names every carrier left", "[application][scan]")
{
    Rig rig;
    rig.tuner.on(498'000'000, {std::vector{service(10, 2, 2)}});
    rig.tuner.on(522'000'000, {TunerError::gone});
    rig.tuner.on(546'000'000, {std::vector{service(11, 1, 1)}});
    const Carriers carriers{498'000'000, 522'000'000, 546'000'000};
    int steps = 0;

    const auto report = rig.use_case.scan(rig.tuner, carriers.span(), [&](const ScanProgress&) { ++steps; });

    CHECK(report.interrupted);
    CHECK(report.services.size() == 1);
    REQUIRE(report.skipped.size() == 2);
    CHECK(report.skipped[1].multiplex == key(546'000'000));
    CHECK(report.skipped[1].reason == TunerError::gone);
    CHECK(rig.tuner.tunes == std::vector<std::uint64_t>{498'000'000, 522'000'000});
    CHECK(steps == 2);
}

TEST_CASE("No carrier scans nothing and calls nobody", "[application][scan]")
{
    Rig rig;

    const auto report = rig.use_case.scan(rig.tuner, {}, [](const ScanProgress&) { FAIL("no carrier was asked"); });

    CHECK(report.services.empty());
    CHECK(report.skipped.empty());
    CHECK(rig.tuner.tunes.empty());
}

TEST_CASE("Every tuner failure carries a stable code", "[application][scan]")
{
    CHECK(code_of(TunerError::busy) == "tuner.busy");
    CHECK(code_of(TunerError::no_signal) == "tuner.no_signal");
    CHECK(code_of(TunerError::gone) == "tuner.gone");
}

TEST_CASE("Every tuner failure is read back from its code, and only the unnamed one is a fault", "[application][scan]")
{
    constexpr std::array all{TunerError::busy, TunerError::no_signal, TunerError::gone, TunerError::failed,
        TunerError::plp_required, TunerError::plp_unsupported, TunerError::no_service_table, TunerError::cancelled};
    for (const TunerError each : all) {
        CAPTURE(code_of(each));
        CHECK(tuner_error_of(code_of(each)) == each);
        CHECK(is_fault(each) == (each == TunerError::failed));
    }
    static_assert(!tuner_error_of("tuner.unknown"));
    static_assert(!tuner_error_of(""));
    static_assert(!tuner_error_of("tuner.busy "));
    static_assert(!tuner_error_of("TUNER.BUSY"));
}

TEST_CASE("Each service of a scan names the multiplex it was read from", "[application][scan]")
{
    Rig rig;
    rig.tuner.on(498'000'000, {std::vector{service(10, 1, 2)}});
    rig.tuner.on(546'000'000, {std::vector{service(20, 1, 1)}});
    const Carriers carriers{498'000'000, 546'000'000};

    const auto report = rig.use_case.scan(rig.tuner, carriers.span(), {});

    REQUIRE(report.services.size() == 2);
    for (const auto& received : report.services) {
        const std::uint64_t expected = received.numbered.service.transport_stream == 10 ? 498'000'000u : 546'000'000u;
        CHECK(received.multiplex == key(expected));
    }
}

TEST_CASE("The numbered occurrence retains its own carrier even if another frequency carries that identity", "[application][scan]")
{
    Rig rig;
    auto first = service(10, 2, 20);
    first.name = "First frequency";
    auto second = service(10, 2, 2);
    second.name = "Second frequency";
    rig.tuner.on(498000000, {std::vector{first}});
    rig.tuner.on(546000000, {std::vector{second}});
    const Carriers carriers{498000000, 546000000};
    const auto report = rig.use_case.scan(rig.tuner, carriers.span(), {});
    REQUIRE_FALSE(report.services.empty());
    for (const auto& found : report.services) {
        const auto expected = found.numbered.service.name == "First frequency" ? key(498000000) : key(546000000);
        CHECK(found.multiplex == expected);
        REQUIRE(found.numbered.service.carrier);
        CHECK(*found.numbered.service.carrier == expected);
    }
}

namespace {

/// @brief Makes a terrestrial carrier.
/// @param hertz The frequency.
/// @param generation The generation.
/// @return The carrier.
std::shared_ptr<const qvn::domain::Multiplex> terrestrial(std::uint64_t hertz, qvn::domain::TerrestrialGeneration generation)
{
    return std::make_shared<TerrestrialMultiplex>(Frequency::from_hertz(hertz).value(), 8'000'000u, std::nullopt, generation);
}

/// @brief A tuner that locks only a carrier of one generation.
class GenerationTuner final : public Tuner {
public:
    /// @brief Makes the tuner.
    /// @param accepted The generation it locks.
    explicit GenerationTuner(qvn::domain::TerrestrialGeneration accepted) : accepted_(accepted) {}

    /// @inheritdoc
    std::expected<void, TunerError> tune(const qvn::domain::Multiplex& mux, qvn::application::ScanSignalObserver*) override
    {
        const auto identity = MultiplexKeyReader().read(mux);
        asked.push_back(identity);
        frequency_ = mux.frequency().hertz();
        if (unplug_at == frequency_) { return std::unexpected(TunerError::gone); }
        if (on_tune) { on_tune(); }
        const auto generation = dynamic_cast<const TerrestrialMultiplex&>(mux).generation();
        return generation == accepted_ ? std::expected<void, TunerError>{} : std::unexpected(TunerError::no_signal);
    }

    /// @inheritdoc
    std::expected<std::vector<ScannedService>, TunerError> read_services() override
    {
        auto scanned = service(static_cast<std::uint16_t>(frequency_ / 1'000'000), 1, 1);
        return std::vector{scanned};
    }

    /// @brief The carriers asked, in order.
    std::vector<MultiplexKey> asked;
    /// @brief The frequency at which the tuner is unplugged.
    std::optional<std::uint64_t> unplug_at;
    /// @brief Runs on each tune.
    std::function<void()> on_tune;

private:
    /// @brief The generation it locks.
    qvn::domain::TerrestrialGeneration accepted_;
    /// @brief The frequency tuned.
    std::uint64_t frequency_ = 0;
};

/// @brief A tuner that tells the carrier it locked and the carriers its network announces.
class DiscoveringTuner final : public Tuner, public CarrierDiscovery {
public:
    /// @inheritdoc
    std::expected<void, TunerError> tune(const qvn::domain::Multiplex& mux, qvn::application::ScanSignalObserver*) override
    {
        asked.push_back(MultiplexKeyReader().read(mux));
        current = terrestrial(mux.frequency().hertz(), qvn::domain::TerrestrialGeneration::second);
        return {};
    }

    /// @inheritdoc
    std::expected<std::vector<ScannedService>, TunerError> read_services() override
    {
        if (service_refusal) { return std::unexpected(*service_refusal); }
        return std::vector{service(static_cast<std::uint16_t>(current->frequency().hertz() / 1'000'000), 1, 1)};
    }
    /// @inheritdoc
    std::shared_ptr<const qvn::domain::Multiplex> actual_carrier() const override
    {
        if (refuse_discovery) { throw 7; }
        return reported ? reported : current;
    }

    /// @inheritdoc
    std::vector<std::shared_ptr<const qvn::domain::Multiplex>> discovered_carriers() const override
    {
        return asked.size() == 1 ? discoveries : std::vector<std::shared_ptr<const qvn::domain::Multiplex>>{};
    }

    /// @brief The carriers asked, in order.
    std::vector<MultiplexKey> asked;
    /// @brief The carriers the network announces.
    std::vector<std::shared_ptr<const qvn::domain::Multiplex>> discoveries;
    /// @brief The carrier reported instead of the one tuned, or none.
    std::shared_ptr<const qvn::domain::Multiplex> reported;
    /// @brief Whether reading the actual carrier throws.
    bool refuse_discovery = false;
    /// @brief The refusal the services read answers with, or none.
    std::optional<TunerError> service_refusal;

private:
    /// @brief The carrier tuned.
    std::shared_ptr<const qvn::domain::Multiplex> current;
};

} // namespace

TEST_CASE("A band scan asks its 36 groups once and only tries the second generation after a failed lock", "[application][scan][band]")
{
    using qvn::domain::TerrestrialGeneration;
    ChannelNumbering numbering;
    ScanUseCase scanner(numbering, [] {});
    for (const auto generation : {TerrestrialGeneration::first, TerrestrialGeneration::second}) {
        auto groups = qvn::testing::EmbeddedPlans().groups("europe");
        ScanCheckpoint checkpoint;
        GenerationTuner tuner(generation);
        std::vector<ScanProgress> progress;
        const auto report = scanner.scan_groups(tuner, groups, checkpoint, [&](const ScanProgress& step) { progress.push_back(step); });
        CHECK_FALSE(report.interrupted);
        CHECK(report.skipped.empty());
        CHECK(report.services.size() == 36);
        CHECK(tuner.asked.size() == (generation == TerrestrialGeneration::first ? 36 : 72));
        REQUIRE(progress.size() == 36);
        for (std::size_t at = 0; at < progress.size(); ++at) {
            CHECK(progress[at].asked == at + 1);
            CHECK(progress[at].total == 36);
        }
    }
}

TEST_CASE("A cancelled fallback and an unplug both leave the interrupted group pending", "[application][scan][band]")
{
    using qvn::domain::TerrestrialGeneration;
    ChannelNumbering numbering;
    ScanUseCase scanner(numbering, [] {});
    auto groups = qvn::testing::EmbeddedPlans().groups("europe");
    ScanCheckpoint partial;
    GenerationTuner tuner(TerrestrialGeneration::second);
    bool stop = false;
    tuner.on_tune = [&] { stop = true; };
    const auto cancelled = scanner.scan_groups(tuner, groups, partial, {}, [&] { return stop; });
    CHECK(cancelled.interrupted);
    CHECK(cancelled.skipped.empty());
    CHECK_FALSE(cancelled.tuner_left());
    CHECK(tuner.asked.size() == 1);
    CHECK(partial.next_group == 0);

    stop = false;
    tuner.on_tune = {};
    tuner.unplug_at = 184500000;
    const auto lost = scanner.scan_groups(tuner, groups, partial, {});
    CHECK(lost.interrupted);
    CHECK(partial.next_group == 1);
    REQUIRE(lost.services.size() == 1);
    REQUIRE(lost.skipped.size() >= 1);
    CHECK(lost.skipped[0].reason == TunerError::gone);
    CHECK(lost.tuner_left());

    tuner.unplug_at.reset();
    const auto before = tuner.asked.size();
    const auto resumed = scanner.scan_groups(tuner, groups, partial, {});
    REQUIRE(tuner.asked.size() > before);
    CHECK(tuner.asked[before].frequency.hertz() == 184500000);
    CHECK_FALSE(resumed.interrupted);
    CHECK_FALSE(resumed.tuner_left());
    CHECK(resumed.services.size() == 36);
    CHECK(partial.next_group == 36);
}

TEST_CASE("A discovery-capable tuner extends the plan once per exact carrier and records the actual lock", "[application][scan][band]")
{
    using qvn::domain::TerrestrialGeneration;
    ChannelNumbering numbering;
    ScanUseCase scanner(numbering, [] {});
    auto first = terrestrial(546000000, TerrestrialGeneration::first);
    auto actual = terrestrial(546000000, TerrestrialGeneration::second);
    auto outside = terrestrial(698000000, TerrestrialGeneration::second);
    std::vector<CarrierAlternatives> groups{CarrierAlternatives(first, {actual})};
    DiscoveringTuner tuner;
    tuner.discoveries = {first, actual, nullptr, outside, outside};
    ScanCheckpoint checkpoint;
    std::vector<ScanProgress> steps;
    const auto report = scanner.scan_groups(tuner, groups, checkpoint, [&](const ScanProgress& step) { steps.push_back(step); });
    REQUIRE(report.services.size() == 2);
    REQUIRE(tuner.asked.size() == 2);
    CHECK(tuner.asked[0].delivery == MultiplexDelivery::dvb_t);
    CHECK(tuner.asked[1].frequency.hertz() == 698000000);
    REQUIRE(steps.size() == 2);
    CHECK(steps[0].total == 2);
    CHECK(steps[1].asked == 2);
    CHECK(report.services[0].multiplex.delivery == MultiplexDelivery::dvb_t2);
    CHECK(groups.size() == 2);
}

TEST_CASE("The discovered carrier budget is hard even when a network advertises ten thousand new candidates", "[application][scan][band]")
{
    using qvn::domain::TerrestrialGeneration;
    ChannelNumbering numbering;
    ScanUseCase scanner(numbering, [] {});
    std::vector<CarrierAlternatives> groups{CarrierAlternatives(terrestrial(546000000, TerrestrialGeneration::first))};
    DiscoveringTuner tuner;
    for (unsigned at = 0; at < 10000; ++at) {
        tuner.discoveries.push_back(terrestrial(600000000 + at * 1000, TerrestrialGeneration::second));
    }
    ScanCheckpoint checkpoint;
    const auto report = scanner.scan_groups(tuner, groups, checkpoint, {});
    CHECK(report.discovery_truncated);
    CHECK(checkpoint.discovery_limited);
    CHECK(groups.size() == 65);
    CHECK(checkpoint.next_group == groups.size());
    const auto done = scanner.scan_groups(tuner, groups, checkpoint, {});
    CHECK_FALSE(done.discovery_truncated);
}

TEST_CASE("A numbered service without a carrier is a checked refusal, not an exception", "[application][scan]")
{
    const auto missing = received_service(NumberedService{service(10, 1, 1), 1});
    REQUIRE_FALSE(missing);
    CHECK(missing.error() == ReceivedServiceError::missing_carrier);
}

TEST_CASE("An auto-detected carrier announced by its own NIT is not discovered again", "[application][scan][band]")
{
    using qvn::domain::TerrestrialGeneration;
    ChannelNumbering numbering;
    ScanUseCase scanner(numbering, [] {});
    auto first = terrestrial(546000000, TerrestrialGeneration::first);
    std::vector<CarrierAlternatives> groups{CarrierAlternatives(first)};
    DiscoveringTuner tuner;
    tuner.discoveries = {terrestrial(546000000, TerrestrialGeneration::second)};
    ScanCheckpoint checkpoint;
    const auto report = scanner.scan_groups(tuner, groups, checkpoint, {});
    CHECK(groups.size() == 1);
    CHECK(tuner.asked.size() == 1);
    REQUIRE(report.services.size() == 1);
    CHECK(report.services[0].multiplex.delivery == MultiplexDelivery::dvb_t2);
}

TEST_CASE("A resumed scan does not rediscover an auto-detected carrier already consumed", "[application][scan][band]")
{
    using qvn::domain::TerrestrialGeneration;
    ChannelNumbering numbering;
    const ScanUseCase scanner(numbering, [] {});
    const auto first = terrestrial(546000000, TerrestrialGeneration::first);
    const auto second = terrestrial(554000000, TerrestrialGeneration::first);
    std::vector<CarrierAlternatives> groups{CarrierAlternatives(first), CarrierAlternatives(second)};
    ScanCheckpoint checkpoint;
    DiscoveringTuner initial;
    bool stop = false;
    const auto interrupted = scanner.scan_groups(initial, groups, checkpoint, [&](const ScanProgress&) { stop = true; }, [&] { return stop; });
    REQUIRE(interrupted.interrupted);
    REQUIRE(checkpoint.next_group == 1);
    REQUIRE(interrupted.services.size() == 1);
    CHECK(interrupted.services.front().multiplex.delivery == MultiplexDelivery::dvb_t2);

    // Another tuner resumes the group and states the carrier's generation.
    DiscoveringTuner resumed;
    resumed.discoveries = {terrestrial(546000000, TerrestrialGeneration::second)};
    const auto completed = scanner.scan_groups(resumed, groups, checkpoint, {});
    CHECK_FALSE(completed.interrupted);
    CHECK(groups.size() == 2);
    REQUIRE(resumed.asked.size() == 1);
    CHECK(resumed.asked.front().frequency.hertz() == 554000000);
    CHECK(checkpoint.next_group == 2);
    CHECK(completed.services.size() == 2);
}

TEST_CASE("A cancelled tune or service read interrupts without creating a scan failure", "[application][scan][cancel]")
{
    const Carriers carriers{498000000, 546000000};
    Rig rig;
    rig.tuner.on(498000000, {TunerError::cancelled});
    const auto tune = rig.use_case.scan(rig.tuner, carriers.span(), {});
    CHECK(tune.interrupted);
    CHECK(tune.skipped.empty());
    CHECK(tune.services.empty());
    CHECK(rig.tuner.tunes.size() == 1);

    /// @brief A tuner whose read of the services is cancelled.
    class CancelledRead final : public Tuner {
    public:
        /// @inheritdoc
        std::expected<void, TunerError> tune(const qvn::domain::Multiplex&, qvn::application::ScanSignalObserver*) override { return {}; }

        /// @inheritdoc
        std::expected<std::vector<ScannedService>, TunerError> read_services() override
        { return std::unexpected(TunerError::cancelled); }
    } reader;
    const auto read = rig.use_case.scan(reader, carriers.span(), {});
    CHECK(read.interrupted);
    CHECK(read.skipped.empty());
    CHECK(read.services.empty());
}

TEST_CASE("Explicit stop leaves only genuine issues and does not consume a pending carrier", "[application][scan][cancel]")
{
    Rig rig;
    const Carriers carriers{498000000, 546000000};
    bool stop = true;
    const auto before = rig.use_case.scan(rig.tuner, carriers.span(), {}, [&] { return stop; });
    CHECK(before.interrupted);
    CHECK(before.skipped.empty());
    CHECK(rig.tuner.tunes.empty());

    stop = false;
    rig.tuner.on(498000000, {TunerError::no_signal});
    const auto after = rig.use_case.scan(rig.tuner, carriers.span(), [&](const ScanProgress&) { stop = true; }, [&] { return stop; });
    CHECK(after.interrupted);
    REQUIRE(after.skipped.size() == 1);
    CHECK(after.skipped.front().multiplex == key(498000000));
    CHECK(after.skipped.front().reason == TunerError::no_signal);
    CHECK(rig.tuner.tunes == std::vector<std::uint64_t>{498000000});
}

TEST_CASE("Stop concurrent with a cancelled tune or read retains the consumed checkpoint", "[application][scan][cancel]")
{
    /// @brief The step that is cancelled.
    enum class Phase { tune, read };

    /// @brief A tuner that is cancelled at the second carrier.
    class InterruptedTuner final : public Tuner {
    public:
        /// @brief Makes the tuner.
        /// @param phase The step that is cancelled.
        explicit InterruptedTuner(Phase phase) : phase_(phase) {}

        /// @inheritdoc
        std::expected<void, TunerError> tune(const qvn::domain::Multiplex&, ScanSignalObserver*) override
        {
            if (++asked == 2 && phase_ == Phase::tune) {
                stopped = true;
                return std::unexpected(TunerError::cancelled);
            }
            return {};
        }

        /// @inheritdoc
        std::expected<std::vector<ScannedService>, TunerError> read_services() override
        {
            if (asked == 2 && phase_ == Phase::read) {
                stopped = true;
                return std::unexpected(TunerError::cancelled);
            }
            return std::vector{service(1, 1, 1)};
        }
        /// @brief The carriers asked.
        unsigned asked = 0;
        /// @brief Whether the stop was requested.
        bool stopped = false;

    private:
        /// @brief The step that is cancelled.
        Phase phase_;
    };
    for (const auto phase : {Phase::tune, Phase::read}) {
        ChannelNumbering numbering;
        ScanUseCase scanner(numbering, [] {});
        auto groups = qvn::testing::EmbeddedPlans().groups("europe");
        ScanCheckpoint checkpoint;
        InterruptedTuner tuner(phase);
        const auto report = scanner.scan_groups(tuner, groups, checkpoint, {}, [&] { return tuner.stopped; });
        CHECK(report.interrupted);
        CHECK(report.skipped.empty());
        CHECK(checkpoint.next_group == 1);
        CHECK(checkpoint.issues.empty());
        CHECK_FALSE(checkpoint.pending_issue);
        REQUIRE(report.services.size() == 1);
        CHECK(tuner.asked == 2);
    }
}

TEST_CASE("A lost reception does not read stale discovery and an inconsistent actual carrier does not enter the lineup", "[application][scan][band]")
{
    using qvn::domain::TerrestrialGeneration;
    ChannelNumbering numbering;
    ScanUseCase scanner(numbering, [] {});
    std::vector<CarrierAlternatives> groups{CarrierAlternatives(terrestrial(546000000, TerrestrialGeneration::first))};
    DiscoveringTuner lost;
    lost.service_refusal = TunerError::gone;
    lost.refuse_discovery = true;
    ScanCheckpoint checkpoint;
    const auto interrupted = scanner.scan_groups(lost, groups, checkpoint, {});
    CHECK(interrupted.interrupted);
    CHECK(interrupted.services.empty());
    CHECK(checkpoint.next_group == 0);
    REQUIRE(checkpoint.pending_issue);
    CHECK(checkpoint.pending_issue->reason == TunerError::gone);
    DiscoveringTuner inconsistent;
    inconsistent.reported = terrestrial(698000000, TerrestrialGeneration::second);
    const auto report = scanner.scan_groups(inconsistent, groups, checkpoint, {});
    CHECK_FALSE(report.interrupted);
    CHECK(report.services.empty());
    REQUIRE(report.skipped.size() == 1);
    CHECK(report.skipped[0].reason == TunerError::failed);
    CHECK(report.skipped[0].multiplex.frequency.hertz() == 546000000);
}
