#pragma once

#include <string_view>

#include "application/diagnostics.hpp"

namespace qvn::application {

/// @brief Says that a carrier was received and gave no service table within the wait of its scan, so its services are not listed.
/// @details Every scan path writes the same code and the same text, whatever reads the tables; the carrier is then refused as
/// `TunerError::no_signal`, so a scan reports it among the carriers it skipped.
class NoServiceTable final {
public:
    /// @brief The stable code of the line, also the bridge diagnostic of the refusal.
    static constexpr std::string_view code = "tuner.no_service_table";

    /// @brief The text of the line; it names no device, folder or person.
    static constexpr std::string_view text = "The carrier gave no service table within the wait, so its services are not listed.";

    /// @brief Writes the warning once.
    /// @param diagnostics The port that receives the line.
    void warn(Diagnostics& diagnostics) const noexcept { diagnostics.warning(code, "{}", text); }
};

} // namespace qvn::application
