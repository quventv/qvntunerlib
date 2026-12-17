#pragma once

#include <memory>

#include "application/multiplex_decoding.hpp"
#include "application/log_failure_reporter.hpp"

namespace spdlog {
class logger;
}

namespace qvn::adapters {

/// @brief Decodes DVB tables with TSDuck without binding the caller to its C++ ABI.
class TsduckDecoding final : public application::MultiplexDecoding {
public:
    /// @brief Opens and checks the decoder before any receiver is composed.
    /// @param failures The optional host receiver for escaped logging failures; one given by a later call is ignored.
    /// @param log Receives the lines of the bridge, in place of the logger an earlier call gave; null leaves the bridge with none.
    /// @return The decoder or a named failure identifying the unavailable ABI or version.
    [[nodiscard]] static std::expected<std::shared_ptr<TsduckDecoding>, std::string> open(std::shared_ptr<application::LogFailureReporter> failures = {},
        std::shared_ptr<spdlog::logger> log = {});

    /// @inheritdoc
    [[nodiscard]] std::unique_ptr<application::ServiceFilter> filter(domain::ServiceId service) const override;
    /// @inheritdoc
    [[nodiscard]] std::unique_ptr<application::EventReading> events(const application::ReceptionParts& parts) const override;
    /// @inheritdoc
    [[nodiscard]] std::expected<std::vector<application::ScannedService>, application::TunerError>
        services(std::span<const std::uint8_t> packets) const override;

private:
    TsduckDecoding() = default;
};

} // namespace qvn::adapters
