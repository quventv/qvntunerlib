#pragma once

#include <algorithm>
#include <array>
#include <concepts>
#include <cstdint>
#include <string>
#include <string_view>

#include "adapters/bounded_diagnostic.hpp"

namespace qvn::adapters {

/// @brief Limits a bridge diagnostic to known non-sensitive messages for the host log.
class NativeDiagnosticText final {
public:
    /// @brief Copies a diagnostic through a resolved C ABI operation.
    /// @tparam Read The callable that copies into a caller-owned buffer.
    /// @param copy The diagnostic copy operation.
    /// @return The safe diagnostic.
    template<typename Read>
        requires std::invocable<Read, char*, std::uint64_t>
    [[nodiscard]] std::string read(Read&& copy) const
    {
        std::array<char, bridge_diagnostic_bytes> bytes{};
        const auto size = copy(bytes.data(), bytes.size());
        if (size == 0) { return "bridge.no_diagnostic"; }
        if (size > bytes.size()) { return "bridge.invalid_diagnostic"; }
        return std::string(safe({bytes.data(), static_cast<std::size_t>(size)}));
    }

    /// @brief Reads the bounded diagnostic without exposing addresses, capability strings or paths.
    /// @param text A diagnostic of a bridge: a message, or a code followed by `: ` and what the receiver said.
    /// @return The known message the text begins with, without what follows it; a fixed code for any other text.
    [[nodiscard]] std::string_view safe(std::string_view text) const noexcept
    {
        const std::string_view code = text.substr(0, text.find(": "));
        constexpr std::array known{
            std::string_view("bridge.invalid_request"), std::string_view("bridge.unknown_failure"),
            std::string_view("bridge.invalid_batch"), std::string_view("bridge.internal_failure"),
            std::string_view("bridge.viewer_creation_failed"), std::string_view("bridge.invalid_handle"),
            std::string_view("bridge.transport_read_failed"), std::string_view("bridge.notice_failed"), std::string_view("bridge.unknown_status"),
            std::string_view("tuner.cancelled"), std::string_view("tuner.inventory_failed"),
            std::string_view("tuner.busy"), std::string_view("tuner.no_signal"), std::string_view("tuner.gone"),
            std::string_view("tuner.failed"), std::string_view("tuner.plp_required"), std::string_view("tuner.plp_unsupported"),
            std::string_view("frontend.bind_failed"), std::string_view("frontend.already_started"), std::string_view("frequency"),
            std::string_view("pipe"), std::string_view("terrestrial parameters"), std::string_view("symbol rate"),
            std::string_view("satellite parameters"), std::string_view("cable parameters"), std::string_view("ATSC parameters"),
            std::string_view("polarisation"), std::string_view("delivery"), std::string_view("text"), std::string_view("packets"),
            std::string_view("callback"), std::string_view("carrier"), std::string_view("inventory request"),
            std::string_view("tuner.invalid_request"), std::string_view("tuner.unknown"), std::string_view("tuner.unsupported_system"),
            std::string_view("tuner.no_service_table"), std::string_view("reentrant notice registration"),
            std::string_view("topology request")};
        return std::ranges::find(known, code) != known.end() ? code : "bridge.foreign_diagnostic";
    }
};

} // namespace qvn::adapters
