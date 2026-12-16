#pragma once

#include <expected>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "application/diagnostics.hpp"
#include "application/tuner.hpp"

namespace qvn::adapters {

/// @brief Stands for a tuner by reading a recorded transport stream, whatever carrier it is tuned to.
class TsFileTuner final : public application::Tuner {
public:
    /// @brief Initializes a tuner over a file.
    /// @param recording The transport stream of one multiplex, in 188-byte packets.
    /// @param diagnostics The port a recording without a service table is told to; null is refused.
    TsFileTuner(std::filesystem::path recording, std::shared_ptr<application::Diagnostics> diagnostics);

    /// @brief Locks onto the recording.
    /// @param multiplex Ignored: a recording holds one multiplex.
    /// @return Nothing once locked; `TunerError::gone` when the file cannot be opened,
    /// `TunerError::no_signal` when it does not begin as a transport stream.
    [[nodiscard]] std::expected<void, application::TunerError> tune(const domain::Multiplex& multiplex, application::ScanSignalObserver* observer) override;

    /// @brief Reads the services the recording announces, with the channel numbers its network table carries.
    /// @return The services; `TunerError::no_service_table` with one warning when packets were read and no description table was found,
    /// `TunerError::no_signal` when none were read.
    [[nodiscard]] std::expected<std::vector<application::ScannedService>, application::TunerError> read_services() override;

    /// @brief Gets the stable code of the last refusal of a service read.
    /// @return `tuner.no_service_table` after packets without a service table; empty otherwise.
    [[nodiscard]] const std::string& last_failure() const noexcept;

private:
    std::filesystem::path recording_;
    std::shared_ptr<application::Diagnostics> diagnostics_;
    std::string last_failure_;
};

} // namespace qvn::adapters
