#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <initializer_list>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "../support/recording_diagnostics.hpp"
#include "../support/scratch_path.hpp"
#include "adapters/native_carrier_wire.hpp"
#include "adapters/tsduck/channel_numbers.hpp"
#include "adapters/tsduck/nit_carrier_reader.hpp"
#include "adapters/tsduck/tsduck_backend.hpp"
#include "adapters/tsduck/tsduck_multiplex_stream.hpp"
#include "adapters/tsduck/tsduck_observed_tune.hpp"
#include "adapters/tsduck/tsduck_platform.hpp"
#include "adapters/tsduck/tsduck_tuner.hpp"
#include "application/channel_numbering.hpp"
#include "application/multiplex_key.hpp"
#include "application/scan_use_case.hpp"
#include "application/silent_diagnostics.hpp"
#include "emulation_file.hpp"
#include "native_platform.hpp"
#include "session/backend_catalogue.hpp"
#include "tsBinaryTable.h"
#include "tsDescriptor.h"
#include "tsDuckContext.h"
#include "tsNIT.h"
#include "tsOneShotPacketizer.h"
#include "tsPAT.h"
#include "tsSDT.h"
#include "tsServiceDescriptor.h"
#include "tsT2DeliverySystemDescriptor.h"
#include "tsTSPacket.h"
#include "tsTerrestrialDeliverySystemDescriptor.h"

// TSDuck's headers undefine CHECK: Catch comes after them.
#include <catch2/catch_test_macros.hpp>

using namespace qvn;
using namespace std::chrono_literals;

TEST_CASE("A native backend retains its platform when its catalogue is destroyed", "[tsduck][composition]")
{
    qvn::testing::NativePlatform native;
    std::shared_ptr<const adapters::TsduckPlatform> platform = std::move(native.value);
    std::weak_ptr<const adapters::TsduckPlatform> observer = platform;
    std::unique_ptr<application::TunerBackend> backend;
    {
        session::BackendCatalogue catalogue;
        REQUIRE(catalogue.add("tsduck", [platform](application::BackendRequest request) {
            return std::make_unique<adapters::TsduckBackend>(std::move(request), platform);
        }));
        auto made = catalogue.make("tsduck", application::BackendRequest{std::make_shared<application::SilentDiagnostics>(), "unused", 500ms});
        REQUIRE(made);
        backend = std::move(*made);
        platform.reset();
    }
    REQUIRE_FALSE(observer.expired());
    CHECK(backend->tuner(0));
    CHECK_THROWS_AS(backend->tuner(1), std::out_of_range);
    CHECK_THROWS_AS(adapters::TsFileBackend(application::BackendRequest{std::make_shared<application::SilentDiagnostics>(), "unused", 500ms}).tuner(1), std::out_of_range);
    CHECK(backend->inventory());
    backend.reset();
    CHECK(observer.expired());
    CHECK_THROWS_AS(adapters::TsduckBackend((application::BackendRequest{std::make_shared<application::SilentDiagnostics>(), "unused", 500ms}), nullptr), std::invalid_argument);
}

namespace {

/// @brief A vendor extension that measures what it is told to.
class MeasuredExtension final : public application::VendorExtension {
public:
    /// @brief Takes the reading.
    /// @param reading What every measure gives.
    explicit MeasuredExtension(application::SignalReading reading) : reading_(reading) {}
    /// @inheritdoc
    std::optional<application::SignalReading> measure() override { return reading_; }
    /// @inheritdoc
    bool select(domain::Plp) override { return false; }

private:
    /// @brief What every measure gives.
    application::SignalReading reading_;
};

/// @brief A platform of the system that measures what it is told to.
class MeasuredPlatform final : public adapters::TsduckPlatform {
public:
    /// @brief Takes the platform and the reading.
    /// @param underlying The platform of the system.
    /// @param reading What every measure gives.
    MeasuredPlatform(std::shared_ptr<const adapters::TsduckPlatform> underlying, application::SignalReading reading)
        : underlying_(std::move(underlying)), reading_(reading) {}
    /// @inheritdoc
    std::optional<adapters::TsduckDeviceIdentity> identify(std::string_view path) const override
    { return underlying_->identify(path); }
    /// @inheritdoc
    std::unique_ptr<adapters::TsduckThreadContext> enter_thread(ts::Report& report) const override
    { return underlying_->enter_thread(report); }
    /// @inheritdoc
    adapters::PipeConfirmation pipe_confirmation() const noexcept override { return underlying_->pipe_confirmation(); }
    /// @inheritdoc
    bool supports_quality() const noexcept override { return true; }
    /// @inheritdoc
    std::string device_to_open(const std::string& asked) const override { return asked; }
    /// @inheritdoc
    std::unique_ptr<application::VendorExtension> signal_extension(ts::Tuner&) const override
    { return std::make_unique<MeasuredExtension>(reading_); }

private:
    /// @brief The platform of the system.
    std::shared_ptr<const adapters::TsduckPlatform> underlying_;
    /// @brief What every measure gives.
    application::SignalReading reading_;
};

/// @brief The carrier the cases tune.
const domain::TerrestrialMultiplex requested(domain::Frequency::from_hertz(546000000).value(),
    8000000, std::nullopt, domain::TerrestrialGeneration::second);

/// @brief Writes the packets of a table to a recording.
/// @param file The recording.
/// @param duck The context.
/// @param table The table.
/// @param pid The packet identifier.
void append(std::ofstream& file, ts::DuckContext& duck, const ts::AbstractTable& table, ts::PID pid)
{
    ts::OneShotPacketizer packetizer(duck, pid);
    packetizer.addTable(duck, table);
    ts::TSPacketVector packets;
    packetizer.getPackets(packets);
    for (const auto& packet : packets) { file.write(reinterpret_cast<const char*>(packet.b), ts::PKT_SIZE); }
}

/// @brief Announces a second generation carrier in a network table.
/// @param duck The context.
/// @param nit The table.
/// @param stream The transport stream.
/// @param pipe The pipe.
/// @param frequency The centre frequency.
/// @param system The system of the second generation.
/// @param width The bandwidth field.
void announce(ts::DuckContext& duck, ts::NIT& nit, uint16_t stream, uint8_t pipe, uint64_t frequency,
    uint16_t system = 22, uint8_t width = 0)
{
    ts::T2DeliverySystemDescriptor descriptor;
    descriptor.plp_id = pipe;
    descriptor.T2_system_id = system;
    descriptor.has_extension = true;
    descriptor.bandwidth = width;
    descriptor.cells.emplace_back();
    descriptor.cells.back().centre_frequency.push_back(frequency);
    nit.transports[ts::TransportStreamId(stream, 1)].descs.add(duck, descriptor);
}

/// @brief Writes a recording and the file that makes the emulator of TSDuck replay it, and removes both.
class EmulatedTuner final {
public:
    /// @brief Changes the tables before they are recorded.
    using Amend = std::function<void(ts::DuckContext&, ts::PAT&, ts::SDT&, ts::NIT&)>;

    /// @brief Names a table the recording leaves out.
    enum class Omitted {
        /// @brief Every table is recorded.
        none,
        /// @brief The service table is left out.
        services,
        /// @brief The network table is left out.
        network,
        /// @brief The programme association table is left out.
        association,
    };

    /// @brief Writes the recording.
    /// @param multiple Whether the carrier announces two pipes.
    /// @param nonstandard_nit Whether the network table is on another packet identifier than the standard one.
    /// @param announces_nit Whether the association table names the network table.
    /// @param amend Changes the tables before they are recorded.
    /// @param omitted The table the recording leaves out.
    explicit EmulatedTuner(bool multiple, bool nonstandard_nit = false, bool announces_nit = true, const Amend& amend = {},
        Omitted omitted = Omitted::none)
        : base_(qvn::testing::ScratchPath("qvn-t2").path()),
          xml_(base_), recording_(base_)
    {
        xml_ += ".xml";
        recording_ += ".ts";
        ts::DuckContext duck;
        ts::PAT pat(1, true, 10, announces_nit ? (nonstandard_nit ? 0x20 : 0x10) : ts::PID_NULL);
        pat.pmts[1] = 0x100;
        ts::SDT sdt(true, 1, true, 10, 1);
        sdt.services[1].descs.add(duck, ts::ServiceDescriptor(1, u"QVN", u"Test service"));
        ts::NIT nit(true, 1, true, 1);
        announce(duck, nit, 10, 0, 546000000);
        if (multiple) { announce(duck, nit, 11, 1, 546000000); }
        if (amend) { amend(duck, pat, sdt, nit); }
        {
            std::ofstream file(recording_, std::ios::binary);
            if (omitted != Omitted::association) { append(file, duck, pat, 0); }
            if (omitted != Omitted::services) { append(file, duck, sdt, 0x11); }
            if (omitted != Omitted::network) { record_network(file, duck, nit, nonstandard_nit); }
            for (int at = 0; at < 100; ++at) { file.write(reinterpret_cast<const char*>(ts::NullPacket.b), ts::PKT_SIZE); }
            REQUIRE(file.good());
        }
        REQUIRE(qvn::testing::EmulationFile().write(xml_, recording_));
    }

    /// @brief Removes the files.
    ~EmulatedTuner()
    {
        std::error_code ignored;
        std::filesystem::remove(xml_, ignored);
        std::filesystem::remove(recording_, ignored);
    }

    /// @brief Names the emulated device.
    /// @return The path of the file that makes the emulator replay the recording.
    std::string name() const
    {
        const auto text = xml_.u8string();
        return {text.begin(), text.end()};
    }

private:
    /// @brief Records the network table, behind a wrong one on the standard PID when the PAT names another.
    /// @param file The recording.
    /// @param duck The context.
    /// @param nit The table.
    /// @param nonstandard Whether the association table names another packet identifier.
    static void record_network(std::ofstream& file, ts::DuckContext& duck, const ts::NIT& nit, bool nonstandard)
    {
        if (nonstandard) {
            ts::NIT wrong(true, 1, true, 1);
            announce(duck, wrong, 10, 1, 546000000);
            append(file, duck, wrong, 0x10);
            append(file, duck, nit, 0x20);
        } else {
            append(file, duck, nit, 0x10);
        }
    }

    /// @brief The name the files are made from.
    std::filesystem::path base_;
    /// @brief The file of the emulator.
    std::filesystem::path xml_;
    /// @brief The recording.
    std::filesystem::path recording_;
};

/// @brief Adds descriptor 0x83 under a private data specifier to the transport 10 of a network.
/// @param nit The table.
/// @param specifier The private data specifier.
/// @param entries The bytes of the descriptor.
void number_services(ts::NIT& nit, std::uint8_t specifier, const std::vector<std::uint8_t>& entries)
{
    auto& descriptors = nit.transports[ts::TransportStreamId(10, 1)].descs;
    const std::array<std::uint8_t, 4> data{0x00, 0x00, 0x00, specifier};
    descriptors.add(ts::Descriptor(static_cast<ts::DID>(0x5F), data.data(), data.size()));
    descriptors.add(ts::Descriptor(static_cast<ts::DID>(0x83), entries.data(), entries.size()));
}

} // namespace

TEST_CASE("T2 announcements retain all distinct pipes only for a genuinely multi-pipe frequency", "[tsduck][nit]")
{
    ts::DuckContext duck;
    ts::NIT table(true, 1, true, 1);
    announce(duck, table, 10, 0, 546000000);
    announce(duck, table, 11, 1, 546000000);
    announce(duck, table, 12, 1, 546000000);
    announce(duck, table, 13, 7, 698000000, 99);
    announce(duck, table, 14, 9, 0);
    announce(duck, table, 15, 9, 610000000, 22, 15);
    const auto discovered = adapters::NitCarrierReader().read(duck, table, requested, ts::TransportStreamId(10, 1));
    CHECK(discovered.current_t2);
    CHECK(discovered.multiple_pipes);
    REQUIRE(discovered.carriers.size() == 3);
    std::set<int> selected;
    bool outside = false;
    for (const auto& carrier : discovered.carriers) {
        const auto& terrestrial = dynamic_cast<const domain::TerrestrialMultiplex&>(*carrier);
        if (terrestrial.frequency().hertz() == 546000000) {
            REQUIRE(terrestrial.plp());
            selected.insert(terrestrial.plp()->value());
        } else {
            CHECK(terrestrial.frequency().hertz() == 698000000);
            CHECK_FALSE(terrestrial.plp());
            outside = true;
        }
    }
    CHECK(selected == std::set{0, 1});
    CHECK(outside);
}

TEST_CASE("A single T2 pipe locks without selection on the tuner emulator; multiple pipes are explicitly refused", "[tsduck][nit]")
{
    for (const bool multiple : {false, true}) {
        const EmulatedTuner emulation(multiple);
        qvn::testing::NativePlatform platform;
        adapters::TsduckTuner tuner(emulation.name(), 500ms, platform.value, std::make_shared<application::SilentDiagnostics>());
        const auto lock = tuner.tune(requested, nullptr);
        INFO(tuner.last_failure());
        REQUIRE(lock);
        const auto services = tuner.read_services();
        INFO((services ? std::string_view("ok") : application::code_of(services.error())));
        INFO(tuner.last_failure());
        if (multiple) {
            REQUIRE_FALSE(services);
            CHECK(services.error() == application::TunerError::plp_required);
            CHECK(tuner.discovered_carriers().size() == 2);
        } else {
            REQUIRE(services);
            CHECK_FALSE(services->empty());
            CHECK(tuner.discovered_carriers().size() == 1);
        }
        REQUIRE(tuner.actual_carrier());
        CHECK(application::MultiplexKeyReader().read(*tuner.actual_carrier()).delivery == application::MultiplexDelivery::dvb_t2);
    }
}

TEST_CASE("A carrier of a delivery system the tuner lacks is refused whatever its kind, and the tuner stays usable", "[tsduck][nit]")
{
    const EmulatedTuner emulation(false);
    qvn::testing::NativePlatform platform;
    adapters::TsduckTuner tuner(emulation.name(), 500ms, platform.value, std::make_shared<application::SilentDiagnostics>());
    const auto frequency = requested.frequency();
    const auto satellite = domain::Frequency::from_hertz(11700000000).value();
    const domain::CableMultiplex cable(frequency, 6900000);
    const domain::SatelliteMultiplex first(satellite, domain::Polarisation::horizontal, 27500000, domain::SatelliteGeneration::first);
    const domain::SatelliteMultiplex second(satellite, domain::Polarisation::vertical, 27500000, domain::SatelliteGeneration::second);
    const domain::SatelliteMultiplex left(satellite, domain::Polarisation::left, 22000000, domain::SatelliteGeneration::first);
    const domain::SatelliteMultiplex right(satellite, domain::Polarisation::right, 22000000, domain::SatelliteGeneration::second);
    const domain::AtscMultiplex atsc(frequency);

    for (const domain::Multiplex* carrier : std::initializer_list<const domain::Multiplex*>{&cable, &first, &second, &left, &right, &atsc}) {
        const auto refused = tuner.tune(*carrier, nullptr);
        INFO(tuner.last_failure());
        CHECK_FALSE(refused);
    }

    REQUIRE(tuner.tune(requested, nullptr));
    CHECK(tuner.read_services());
}

TEST_CASE("The carrier ABI round trip preserves all tuning fields including automatic T2 and pipe zero", "[tsduck][nit]")
{
    const auto f = domain::Frequency::from_hertz(546000000).value();
    const auto s = domain::Frequency::from_hertz(11700000000).value();
    const std::vector<std::shared_ptr<const domain::Multiplex>> carriers{
        std::make_shared<domain::TerrestrialMultiplex>(f, 7000000, std::nullopt),
        std::make_shared<domain::TerrestrialMultiplex>(f, 8000000, std::nullopt, domain::TerrestrialGeneration::second),
        std::make_shared<domain::TerrestrialMultiplex>(f, 8000000, domain::Plp::from(0).value()),
        std::make_shared<domain::CableMultiplex>(f, 6900000),
        std::make_shared<domain::SatelliteMultiplex>(s, domain::Polarisation::right, 27500000, domain::SatelliteGeneration::second),
        std::make_shared<domain::AtscMultiplex>(f)};
    adapters::CarrierWireWriter writer;
    application::MultiplexKeyReader keys;
    for (const auto& carrier : carriers) {
        const auto rebuilt = adapters::carrier_from_wire(carrier->accept(writer));
        REQUIRE(rebuilt);
        CHECK(keys.read(**rebuilt) == keys.read(*carrier));
    }
}

TEST_CASE("An announced selected pipe is accepted, an ignored or unconfirmed selection is refused", "[tsduck][nit]")
{
    adapters::NitCarriers announced;
    const auto pipe0 = domain::Plp::from(0).value();
    const auto pipe1 = domain::Plp::from(1).value();
    announced.current_pipe = pipe0;
    CHECK(adapters::verify_pipe(pipe0, announced, adapters::PipeConfirmation::required));
    CHECK(adapters::verify_pipe(pipe1, announced, adapters::PipeConfirmation::required).error() == application::TunerError::plp_unsupported);
    announced.current_pipe.reset();
    CHECK(adapters::verify_pipe(pipe0, announced, adapters::PipeConfirmation::required).error() == application::TunerError::plp_unsupported);
    CHECK(adapters::verify_pipe(pipe0, announced, adapters::PipeConfirmation::not_required));
    announced.multiple_pipes = true;
    CHECK(adapters::verify_pipe(std::nullopt, announced, adapters::PipeConfirmation::required).error() == application::TunerError::plp_required);
}

TEST_CASE("The tuner emulator that ignores a selected pipe cannot return the wrong transport as success", "[tsduck][nit]")
{
    const EmulatedTuner emulation(false);
    qvn::testing::NativePlatform platform;
    adapters::TsduckTuner tuner(emulation.name(), 500ms, platform.value, std::make_shared<application::SilentDiagnostics>());
    const auto frequency = requested.frequency();
    const domain::TerrestrialMultiplex honoured(frequency, 8000000, domain::Plp::from(0).value());
    const domain::TerrestrialMultiplex ignored(frequency, 8000000, domain::Plp::from(1).value());
    REQUIRE(tuner.tune(honoured, nullptr));
    REQUIRE(tuner.read_services());
    REQUIRE(tuner.tune(ignored, nullptr));
    const auto read = tuner.read_services();
    REQUIRE_FALSE(read);
    CHECK(read.error() == application::TunerError::plp_unsupported);
}

TEST_CASE("The strict emulator starts once per scan and repeated service reads use its retained tables", "[tsduck][nit][lifecycle]")
{
    const EmulatedTuner emulation(false);
    qvn::testing::NativePlatform platform;
    adapters::TsduckTuner tuner(emulation.name(), 500ms, platform.value, std::make_shared<application::SilentDiagnostics>());
    REQUIRE(tuner.tune(requested, nullptr));
    const auto first = tuner.read_services();
    const auto second = tuner.read_services();
    REQUIRE(first);
    REQUIRE(second);
    REQUIRE(first->size() == second->size());
    REQUIRE_FALSE(first->empty());
    CHECK(first->front().name == second->front().name);
    CHECK(first->front().service == second->front().service);
}

TEST_CASE("Scanner observations preserve injected measured values through the native callback wire", "[tsduck][nit][lifecycle]")
{
    using namespace application;
    const EmulatedTuner emulation(false);
    qvn::testing::NativePlatform platform;
    adapters::TsduckTuner tuner(emulation.name(), 500ms, std::make_shared<MeasuredPlatform>(platform.value, SignalReading{true, SignalMeasure{74, SignalUnit::percent},
        SignalMeasure{23800, SignalUnit::millidecibel}, SignalMeasure{91, SignalUnit::percent}}), std::make_shared<application::SilentDiagnostics>());
    SignalBoard board(1);
    auto publication = board.begin_scan(0, 42);
    /// @brief Counts the observations and publishes them.
    struct Observation {
        /// @brief Where the observations are published.
        SignalBoard::ScanPublication& publication;
        /// @brief How many observations were made.
        unsigned count = 0;
    } observation{publication};
    const auto callback = [](void* context, const qvn_td_signal* wire) noexcept {
        auto& state = *static_cast<Observation*>(context);
        ++state.count;
        state.publication.publish(adapters::SignalWire().read(*wire));
    };
    REQUIRE(adapters::ObservedTuneWire().call(tuner, requested, &observation, callback));
    CHECK(observation.count >= 2);
    const auto reading = board.read(0);
    REQUIRE(reading);
    CHECK(reading->locked);
    REQUIRE(reading->strength);
    CHECK(reading->strength->value == 74);
    CHECK(reading->strength->unit == SignalUnit::percent);
    REQUIRE(reading->noise_ratio);
    CHECK(reading->noise_ratio->value == 23800);
    CHECK(reading->noise_ratio->unit == SignalUnit::millidecibel);
    REQUIRE(reading->quality);
    CHECK(reading->quality->value == 91);
    CHECK(reading->quality->unit == SignalUnit::percent);
    publication.close();
    CHECK_FALSE(board.read(0));
}

TEST_CASE("Live selected-pipe verification reads the running emulator without restarting it", "[tsduck][nit][lifecycle]")
{
    const EmulatedTuner emulation(false);
    qvn::application::IgnoredTime no_time;
    adapters::StreamOutput output{
        [](std::span<const std::uint8_t>) {},
        [](application::GuideEvent) {},
        [](const application::SignalReading&) {},
        [] {},
        no_time
    };
    qvn::testing::NativePlatform platform;
    adapters::TsduckMultiplexStream stream(emulation.name(), 500ms, std::move(output), platform.value);
    const domain::TerrestrialMultiplex honoured(requested.frequency(), 8000000, domain::Plp::from(0).value());
    const domain::TerrestrialMultiplex ignored(requested.frequency(), 8000000, domain::Plp::from(1).value());
    REQUIRE(stream.start(honoured));
    stream.stop();
    const auto wrong = stream.start(ignored);
    REQUIRE_FALSE(wrong);
    CHECK(wrong.error() == application::TunerError::plp_unsupported);
}

TEST_CASE("Live verification uses the NIT PID named by the PAT, not a misleading default PID", "[tsduck][nit][lifecycle]")
{
    const EmulatedTuner emulation(false, true);
    qvn::application::IgnoredTime no_time;
    adapters::StreamOutput output{[](std::span<const std::uint8_t>) {}, [](application::GuideEvent) {},
        [](const application::SignalReading&) {}, [] {}, no_time};
    qvn::testing::NativePlatform platform;
    adapters::TsduckMultiplexStream stream(emulation.name(), 500ms, std::move(output), platform.value);
    const domain::TerrestrialMultiplex honoured(requested.frequency(), 8000000, domain::Plp::from(0).value());
    REQUIRE(stream.start(honoured));
    stream.stop();
}

TEST_CASE("The device stream ends when a measured signal loses lock", "[tsduck][nit][lifecycle]")
{
    using namespace application;
    /// @brief Keeps how the stream ended.
    class Diagnostic final : public StreamDiagnostic {
    public:
        /// @inheritdoc
        void ended() noexcept override { ++normal; }
        /// @inheritdoc
        void failed(TunerError reason, std::string_view detail) noexcept override { failure = reason; cause = detail; }
        /// @brief How many streams ended normally.
        unsigned normal = 0;
        /// @brief The failure the stream ended with.
        std::optional<TunerError> failure;
        /// @brief What the receiver said.
        std::string cause;
    };
    const EmulatedTuner emulation(false);
    qvn::testing::NativePlatform platform;
    auto measurement = std::make_shared<MeasuredPlatform>(platform.value, SignalReading{false, {}, {}, {}});
    auto diagnostic = std::make_shared<Diagnostic>();
    std::promise<void> ended;
    auto answer = ended.get_future();
    std::optional<SignalReading> last;
    IgnoredTime no_time;
    adapters::StreamOutput output{[](std::span<const std::uint8_t>) {}, [](GuideEvent) {},
        [&last](const SignalReading& reading) { last = reading; }, [&ended] { ended.set_value(); }, no_time, diagnostic};
    adapters::TsduckMultiplexStream stream(emulation.name(), 500ms, std::move(output), measurement);
    REQUIRE(stream.start(requested));
    const auto status = answer.wait_for(2s);
    stream.stop();
    CHECK(status == std::future_status::ready);
    REQUIRE(last);
    CHECK_FALSE(last->locked);
    CHECK(diagnostic->failure == TunerError::no_signal);
    CHECK(diagnostic->normal == 0);
}

TEST_CASE("A stream that cannot open its device tells the receiver what TSDuck said", "[tsduck][nit][lifecycle]")
{
    using namespace application;
    /// @brief Keeps how the stream failed.
    class Diagnostic final : public StreamDiagnostic {
    public:
        /// @inheritdoc
        void ended() noexcept override {}
        /// @inheritdoc
        void failed(TunerError reason, std::string_view detail) noexcept override { failure = reason; cause = detail; }
        /// @brief The failure the stream ended with.
        std::optional<TunerError> failure;
        /// @brief What the receiver said.
        std::string cause;
    };
    qvn::testing::NativePlatform platform;
    auto diagnostic = std::make_shared<Diagnostic>();
    IgnoredTime no_time;
    adapters::StreamOutput output{[](std::span<const std::uint8_t>) {}, [](GuideEvent) {}, [](const SignalReading&) {}, [] {}, no_time, diagnostic};
    adapters::TsduckMultiplexStream stream("__absent_fixture_device__", 500ms, std::move(output), platform.value);
    const auto started = stream.start(requested);
    REQUIRE_FALSE(started);
    stream.stop();
    CHECK(diagnostic->failure == started.error());
    CHECK_FALSE(diagnostic->cause.empty());
}

TEST_CASE("Selected-pipe confirmation needs a network table named by the PAT", "[tsduck][nit][lifecycle]")
{
    const EmulatedTuner emulation(false, false, false);
    qvn::testing::NativePlatform platform;
    qvn::application::IgnoredTime no_time;
    adapters::StreamOutput output{[](std::span<const std::uint8_t>) {}, [](application::GuideEvent) {},
        [](const application::SignalReading&) {}, [] {}, no_time};
    adapters::TsduckMultiplexStream stream(emulation.name(), 500ms, std::move(output), platform.value);
    const domain::TerrestrialMultiplex honoured(requested.frequency(), 8000000, domain::Plp::from(0).value());
    const auto result = stream.start(honoured);
    if (platform.value->pipe_confirmation() == adapters::PipeConfirmation::required) {
        REQUIRE_FALSE(result);
        CHECK(result.error() == application::TunerError::plp_unsupported);
    } else {
        CHECK(result);
        stream.stop();
    }
}

TEST_CASE("A service the network announces as hidden has no channel number on the tuner, and a visible one keeps its number", "[tsduck][nit][numbering]")
{
    const EmulatedTuner emulation(false, false, true, [](ts::DuckContext& duck, ts::PAT& pat, ts::SDT& sdt, ts::NIT& nit) {
        pat.pmts[2] = 0x101;
        sdt.services[2].descs.add(duck, ts::ServiceDescriptor(1, u"QVN", u"Visible service"));
        // Service 1 hidden as 5, service 2 visible as 7.
        number_services(nit, 0x28, {0x00, 0x01, 0x7C, 0x05, 0x00, 0x02, 0xFC, 0x07});
    });
    qvn::testing::NativePlatform platform;
    adapters::TsduckTuner tuner(emulation.name(), 500ms, platform.value, std::make_shared<application::SilentDiagnostics>());
    REQUIRE(tuner.tune(requested, nullptr));

    const auto services = tuner.read_services();

    REQUIRE(services);
    const auto find = [&](std::uint16_t id) {
        return std::ranges::find_if(*services, [id](const application::ScannedService& each) { return each.service.value() == id; });
    };
    const auto hidden = find(1);
    const auto visible = find(2);
    REQUIRE(hidden != services->end());
    REQUIRE(visible != services->end());
    CHECK_FALSE(hidden->lcn.has_value());
    REQUIRE(visible->lcn.has_value());
    CHECK(visible->lcn->value() == 7);
}

TEST_CASE("A network numbers a service by a visible entry under a known specifier and never by a hidden or foreign one", "[tsduck][nit][numbering]")
{
    ts::DuckContext duck;
    ts::NIT table(true, 1, true, 1);
    number_services(table, 0x28, {0x00, 0x01, 0x7C, 0x05, 0x00, 0x02, 0xFC, 0x07, 0x00, 0x03, 0x7C, 0x08, 0x00, 0x03, 0xFC, 0x09});
    number_services(table, 0x99, {0x00, 0x04, 0xFC, 0x0A});
    adapters::ChannelNumbers numbers;
    REQUIRE_FALSE(numbers.seen());

    numbers.read(ts::NIT(duck, ts::BinaryTable()));
    CHECK_FALSE(numbers.seen());
    numbers.read(table);

    CHECK(numbers.seen());
    CHECK_FALSE(numbers.number_of(1, 10, 1));
    CHECK(numbers.hidden(1, 10, 1));
    CHECK(numbers.number_of(1, 10, 2) == 7);
    CHECK_FALSE(numbers.hidden(1, 10, 2));
    CHECK(numbers.number_of(1, 10, 3) == 9);
    CHECK_FALSE(numbers.hidden(1, 10, 3));
    CHECK_FALSE(numbers.number_of(1, 10, 4));
    CHECK_FALSE(numbers.hidden(1, 10, 4));
    CHECK_FALSE(numbers.number_of(2, 10, 2));
    CHECK_FALSE(numbers.hidden(1, 11, 1));
}

TEST_CASE("A carrier that gives its programme table and no service table is skipped as without one, and says so once each time", "[tsduck][nit]")
{
    const EmulatedTuner emulation(false, false, true, {}, EmulatedTuner::Omitted::services);
    qvn::testing::NativePlatform platform;
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    adapters::TsduckTuner tuner(emulation.name(), 500ms, platform.value, diagnostics);
    REQUIRE(tuner.tune(requested, nullptr));

    const auto services = tuner.read_services();

    REQUIRE_FALSE(services);
    CHECK(services.error() == application::TunerError::no_service_table);
    CHECK(tuner.last_failure() == "tuner.no_service_table");
    CHECK(diagnostics->count(application::DiagnosticLevel::warning, "tuner.no_service_table") == 1);
    CHECK(diagnostics->count(application::DiagnosticLevel::warning) == 1);

    const application::ChannelNumbering numbering;
    const application::ScanUseCase scan(numbering, [] {});
    const std::array<const domain::Multiplex*, 1> carriers{&requested};
    const auto report = scan.scan(tuner, carriers, {}, {}, nullptr);

    CHECK(report.services.empty());
    REQUIRE(report.skipped.size() == 1);
    CHECK(report.skipped.front().reason == application::TunerError::no_service_table);
    CHECK(diagnostics->count(application::DiagnosticLevel::warning, "tuner.no_service_table") == 2);
}

TEST_CASE("A service table of another transport stream names nothing and the carrier is refused as without a service table", "[tsduck][nit]")
{
    const EmulatedTuner emulation(false, false, true, [](ts::DuckContext&, ts::PAT&, ts::SDT& sdt, ts::NIT&) { sdt.ts_id = 99; });
    qvn::testing::NativePlatform platform;
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    adapters::TsduckTuner tuner(emulation.name(), 500ms, platform.value, diagnostics);
    REQUIRE(tuner.tune(requested, nullptr));

    const auto services = tuner.read_services();

    REQUIRE_FALSE(services);
    CHECK(services.error() == application::TunerError::no_service_table);
    CHECK(tuner.last_failure() == "tuner.no_service_table");
    CHECK(diagnostics->count(application::DiagnosticLevel::warning, "tuner.no_service_table") == 1);
}

TEST_CASE("A carrier whose packets carry no programme table is refused at the tune as without a service table", "[tsduck][nit]")
{
    const EmulatedTuner emulation(false, false, true, {}, EmulatedTuner::Omitted::association);
    qvn::testing::NativePlatform platform;
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    adapters::TsduckTuner tuner(emulation.name(), 500ms, platform.value, diagnostics);

    const auto tuned = tuner.tune(requested, nullptr);

    REQUIRE_FALSE(tuned);
    CHECK(tuned.error() == application::TunerError::no_service_table);
    CHECK(tuner.last_failure() == "tuner.no_service_table");
    CHECK(diagnostics->count(application::DiagnosticLevel::warning, "tuner.no_service_table") == 1);
}

TEST_CASE("A carrier with its service table and no network table keeps its named services without channel numbers", "[tsduck][nit]")
{
    const EmulatedTuner emulation(false, false, true, {}, EmulatedTuner::Omitted::network);
    qvn::testing::NativePlatform platform;
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    adapters::TsduckTuner tuner(emulation.name(), 500ms, platform.value, diagnostics);
    REQUIRE(tuner.tune(requested, nullptr));

    const auto services = tuner.read_services();

    INFO(tuner.last_failure());
    REQUIRE(services);
    REQUIRE(services->size() == 1);
    CHECK(services->front().name == "Test service");
    CHECK(services->front().original_network == 1);
    CHECK_FALSE(services->front().lcn.has_value());
    CHECK(diagnostics->count(application::DiagnosticLevel::warning, "tuner.no_service_table") == 0);
}

TEST_CASE("A carrier the tuner refuses is told to the diagnostics with the words TSDuck gave", "[tsduck][nit]")
{
    qvn::testing::NativePlatform platform;
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    adapters::TsduckTuner tuner("__absent_fixture_device__", 500ms, platform.value, diagnostics);
    const auto tuned = tuner.tune(requested, nullptr);
    REQUIRE_FALSE(tuned);
    INFO(tuner.last_failure());
    REQUIRE_FALSE(tuner.last_failure().empty());
    // Unknown cause: error. Known cause: routine, so debug.
    const auto level = tuned.error() == application::TunerError::failed ? application::DiagnosticLevel::error : application::DiagnosticLevel::debug;
    CHECK(diagnostics->count(level, "tsduck.tune_refused") == 1);
    CHECK(diagnostics->last_message("tsduck.tune_refused")
        == "TSDuck refused a carrier: " + std::string(application::code_of(tuned.error())) + ": " + tuner.last_failure() + ".");
}

TEST_CASE("A tuner needs a diagnostics port", "[tsduck][nit]")
{
    qvn::testing::NativePlatform platform;
    CHECK_THROWS_AS(adapters::TsduckTuner("unused", 500ms, platform.value, nullptr), std::invalid_argument);
}
