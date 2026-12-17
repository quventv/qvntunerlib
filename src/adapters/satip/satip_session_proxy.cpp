#include "adapters/satip/satip_session.hpp"

#include "adapters/failure_log_level.hpp"
#include "application/handled_exception.hpp"

#include "adapters/native_carrier_wire.hpp"
#include "adapters/native_handle.hpp"
#include "adapters/native_signal_wire.hpp"
#include "adapters/satip/satip_bridge.hpp"
#include "adapters/satip/satip_frame_report.hpp"
#include "adapters/satip/satip_packet_batch.hpp"
#include "adapters/satip/satip_status.hpp"

#include <string_view>
#include <utility>

namespace qvn::adapters {
using application::TunerError;

namespace {

constexpr std::string_view site = "satip.session";

} // namespace

class SatIpSession::Connection final {
public:
    Connection(const std::string& source, std::size_t index, std::chrono::milliseconds wait, application::Diagnostics& diagnostics)
        : bridge_(diagnostics), handle_(bridge_, bridge_.client_create({source.data(), source.size()}, index, static_cast<std::uint64_t>(wait.count()))),
          diagnostics_(diagnostics) {}
    ~Connection() { bridge_.client_stop(handle_.get()); }

    [[nodiscard]] std::expected<void, TunerError> present() const
    {
        if (!handle_) { return std::unexpected(TunerError::failed); }
        const auto status = bridge_.client_present(handle_.get());
        if (status == QVN_SI_OK) { return {}; }
        diagnostics_.debug(site, "The probe was refused: {}.", bridge_.diagnostic(handle_.get(), nullptr));
        return std::unexpected(SatIpStatus().tuner(status, diagnostics_));
    }

    [[nodiscard]] std::expected<void, TunerError> start(const domain::Multiplex& multiplex)
    {
        if (!handle_) {
            diagnostics_.warning(site, "The client could not be created: {}.", bridge_.diagnostic(nullptr, nullptr));
            return std::unexpected(TunerError::failed);
        }
        CarrierWireWriter writer;
        const auto carrier = multiplex.accept(writer);
        const auto status = bridge_.client_start(handle_.get(), &carrier);
        if (status != QVN_SI_OK) {
            const auto error = SatIpStatus().tuner(status, diagnostics_);
            if (status == QVN_SI_CANCELLED) { diagnostics_.debug(site, "The tuning was cancelled."); }
            else { diagnostics_.say(FailureLogLevel().of_refusal(error), site, "The tuning was refused: {}.", bridge_.diagnostic(handle_.get(), nullptr)); }
            return std::unexpected(error);
        }
        return {};
    }

    [[nodiscard]] std::span<const std::uint8_t> packets()
    {
        bytes_.clear();
        if (handle_) {
            SatIpPacketBatch batch;
            const auto status = bridge_.client_packets(handle_.get(), SatIpPacketBatch::receive, &batch);
            if (status == QVN_SI_OK && batch.valid()) {
                bytes_ = std::move(batch.bytes);
            } else if (status != QVN_SI_IDLE) {
                static_cast<void>(SatIpStatus().tuner(status, diagnostics_));
                diagnostics_.warning(site, "A packet read was refused: {}.", status == QVN_SI_OK ? "bridge.invalid_batch" : bridge_.diagnostic(handle_.get(), nullptr));
            }
            // The bridge writes no line of its own.
            report_.tell(diagnostics_, dropped(), application::DropReport::Clock::now());
        }
        return bytes_;
    }

    [[nodiscard]] std::uint64_t dropped() const noexcept { return handle_ ? bridge_.client_dropped_frames(handle_.get()) : 0; }

    [[nodiscard]] std::expected<application::SignalReading, TunerError> signal()
    {
        if (!handle_) { return std::unexpected(TunerError::gone); }
        qvn_native_signal reading{};
        const auto status = bridge_.client_signal(handle_.get(), &reading);
        if (status != QVN_SI_OK) {
            diagnostics_.debug(site, "The signal is unavailable: {}.", bridge_.diagnostic(handle_.get(), nullptr));
            return std::unexpected(SatIpStatus().tuner(status, diagnostics_));
        }
        return SignalWire().read(reading);
    }

private:
    SatIpBridge bridge_;
    NativeHandle<qvn_si_client, &SatIpBridge::client_destroy> handle_;
    std::vector<std::uint8_t> bytes_;
    application::Diagnostics& diagnostics_;
    SatIpFrameReport report_;
};

SatIpSession::SatIpSession(std::string source, std::size_t index, std::chrono::milliseconds wait, application::Diagnostics& diagnostics)
    : source_(std::move(source)), index_(index), wait_(wait), diagnostics_(diagnostics) {}

SatIpSession::~SatIpSession() { stop(); }

std::expected<void, TunerError> SatIpSession::start(const domain::Multiplex& multiplex)
{
    stop();
    try {
        auto connection = std::make_unique<Connection>(source_, index_, wait_, diagnostics_);
        const auto result = connection->start(multiplex);
        if (!result) {
            return result;
        }
        connection_ = std::move(connection);
        return {};
    } catch (...) {
        diagnostics_.warning(site, "The bridge could not be opened: {}.", application::HandledException().text());
        return std::unexpected(TunerError::failed);
    }
}

void SatIpSession::stop() noexcept { connection_.reset(); }
std::span<const std::uint8_t> SatIpSession::packets() { return connection_ ? connection_->packets() : std::span<const std::uint8_t>{}; }

std::uint64_t SatIpSession::dropped_frames() const noexcept { return connection_ ? connection_->dropped() : 0; }

std::expected<application::SignalReading, TunerError> SatIpSession::signal()
{
    return connection_ ? connection_->signal() : std::expected<application::SignalReading, TunerError>(std::unexpected(TunerError::gone));
}

std::expected<void, TunerError> SatIpSession::present() const
{
    try {
        const Connection connection(source_, index_, wait_, diagnostics_);
        return connection.present();
    } catch (...) {
        diagnostics_.warning(site, "The bridge could not be probed: {}.", application::HandledException().text());
        return std::unexpected(TunerError::failed);
    }
}

} // namespace qvn::adapters
