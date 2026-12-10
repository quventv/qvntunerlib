#include "adapters/satip/satip_session.hpp"

#include "adapters/native_carrier_wire.hpp"
#include "adapters/native_handle.hpp"
#include "adapters/native_signal_wire.hpp"
#include "adapters/satip/satip_bridge.hpp"
#include "adapters/satip/satip_packet_batch.hpp"
#include "adapters/satip/satip_status.hpp"

#include <stdexcept>
#include <string_view>
#include <utility>
#include <spdlog/spdlog.h>

#include "application/diagnostics.hpp"

namespace qvn::adapters {
using application::TunerError;

/// @brief Carries the unknown-status warning of `SatIpStatus` to the logger of the session.
class LoggerPort final : public application::Diagnostics {
public:
    explicit LoggerPort(spdlog::logger& logger) noexcept : logger_(logger) {}

    /// @inheritdoc
    [[nodiscard]] bool enabled(application::DiagnosticLevel level) const noexcept override { return level >= application::DiagnosticLevel::warning; }

protected:
    /// @inheritdoc
    void write(application::DiagnosticLevel, std::string_view, std::string_view message) noexcept override { logger_.warn("{}", message); }

private:
    spdlog::logger& logger_;
};

class SatIpSession::Connection final {
public:
    Connection(const std::string& source, std::size_t index, std::chrono::milliseconds wait, spdlog::logger& logger)
        : handle_(bridge_, bridge_.client_create({source.data(), source.size()}, index, static_cast<std::uint64_t>(wait.count()))), logger_(logger) {}
    ~Connection() { bridge_.client_stop(handle_.get()); }

    [[nodiscard]] std::expected<void, TunerError> present() const
    {
        if (!handle_) { return std::unexpected(TunerError::failed); }
        const auto status = bridge_.client_present(handle_.get());
        if (status == QVN_SI_OK) { return {}; }
        diagnostic([&] { SPDLOG_LOGGER_DEBUG(&logger_, "SAT>IP probe refused: {}.", bridge_.diagnostic(handle_.get(), nullptr)); });
        return std::unexpected(SatIpStatus().tuner(status, &port_));
    }

    [[nodiscard]] std::expected<void, TunerError> start(const domain::Multiplex& multiplex)
    {
        if (!handle_) {
            diagnostic([&] { SPDLOG_LOGGER_WARN(&logger_, "SAT>IP client creation refused: {}.", bridge_.diagnostic(nullptr, nullptr)); });
            return std::unexpected(TunerError::failed);
        }
        CarrierWireWriter writer;
        const auto carrier = multiplex.accept(writer);
        const auto status = bridge_.client_start(handle_.get(), &carrier);
        if (status != QVN_SI_OK) {
            diagnostic([&] {
                if (status == QVN_SI_CANCELLED) { SPDLOG_LOGGER_DEBUG(&logger_, "SAT>IP tuning cancelled."); }
                else { SPDLOG_LOGGER_WARN(&logger_, "SAT>IP tuning refused: {}.", bridge_.diagnostic(handle_.get(), nullptr)); }
            });
            return std::unexpected(SatIpStatus().tuner(status, &port_));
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
                static_cast<void>(SatIpStatus().tuner(status, &port_));
                diagnostic([&] { SPDLOG_LOGGER_WARN(&logger_, "SAT>IP packet read refused: {}.", status == QVN_SI_OK ? "bridge.invalid_batch" : bridge_.diagnostic(handle_.get(), nullptr)); });
            }
        }
        return bytes_;
    }

    [[nodiscard]] std::expected<application::SignalReading, TunerError> signal()
    {
        if (!handle_) { return std::unexpected(TunerError::gone); }
        qvn_native_signal reading{};
        const auto status = bridge_.client_signal(handle_.get(), &reading);
        if (status != QVN_SI_OK) {
            diagnostic([&] { SPDLOG_LOGGER_DEBUG(&logger_, "SAT>IP signal unavailable: {}.", bridge_.diagnostic(handle_.get(), nullptr)); });
            return std::unexpected(SatIpStatus().tuner(status, &port_));
        }
        return SignalWire().read(reading);
    }

private:
    template<typename Action>
    void diagnostic(Action&& action) const noexcept
    {
        try { std::forward<Action>(action)(); } catch (...) { /* Preserve the protocol outcome. */ }
    }

    SatIpBridge bridge_;
    NativeHandle<qvn_si_client, &SatIpBridge::client_destroy> handle_;
    std::vector<std::uint8_t> bytes_;
    spdlog::logger& logger_;
    mutable LoggerPort port_{logger_};
};

SatIpSession::SatIpSession(std::string source, std::size_t index, std::chrono::milliseconds wait)
    : SatIpSession(std::move(source), index, wait, spdlog::default_logger()) {}

SatIpSession::SatIpSession(std::string source, std::size_t index, std::chrono::milliseconds wait, std::shared_ptr<spdlog::logger> logger)
    : source_(std::move(source)), index_(index), wait_(wait), logger_(std::move(logger))
{
    if (!logger_) { throw std::invalid_argument("SAT>IP logger"); }
}

SatIpSession::~SatIpSession() { stop(); }

std::expected<void, TunerError> SatIpSession::start(const domain::Multiplex& multiplex)
{
    stop();
    try {
        auto connection = std::make_unique<Connection>(source_, index_, wait_, *logger_);
        const auto result = connection->start(multiplex);
        if (!result) {
            return result;
        }
        connection_ = std::move(connection);
        return {};
    } catch (...) {
        try { SPDLOG_LOGGER_WARN(logger_, "SAT>IP bridge could not be opened."); } catch (...) {}
        return std::unexpected(TunerError::failed);
    }
}

void SatIpSession::stop() noexcept { connection_.reset(); }
std::span<const std::uint8_t> SatIpSession::packets() { return connection_ ? connection_->packets() : std::span<const std::uint8_t>{}; }

std::expected<application::SignalReading, TunerError> SatIpSession::signal()
{
    return connection_ ? connection_->signal() : std::expected<application::SignalReading, TunerError>(std::unexpected(TunerError::gone));
}

std::expected<void, TunerError> SatIpSession::present() const
{
    try {
        const Connection connection(source_, index_, wait_, *logger_);
        return connection.present();
    } catch (...) {
        try { SPDLOG_LOGGER_WARN(logger_, "SAT>IP bridge could not be probed."); } catch (...) {}
        return std::unexpected(TunerError::failed);
    }
}

} // namespace qvn::adapters
