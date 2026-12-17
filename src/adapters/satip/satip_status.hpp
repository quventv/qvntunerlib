#pragma once

#include "adapters/satip/satip_c.h"
#include "adapters/native_status_map.hpp"
#include "application/channel_streams.hpp"
#include "application/diagnostics.hpp"
#include "application/tuner.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <utility>

#include <spdlog/spdlog.h>

namespace qvn::adapters {

/// @brief Maps the fixed SAT>IP wire status tables to the application roles.
/// @details Each instance reports an unknown wire code once.
class SatIpStatus final {
    using Wire = decltype(QVN_SI_OK);
    using Tuner = application::TunerError;
    using Channel = application::ChannelOpenError;
    using End = application::StreamEnd;
    static constexpr std::array tuner_table{
        std::pair{Tuner::busy, QVN_SI_BUSY}, std::pair{Tuner::no_signal, QVN_SI_NO_SIGNAL},
        std::pair{Tuner::gone, QVN_SI_GONE}, std::pair{Tuner::failed, QVN_SI_FAILED},
        std::pair{Tuner::plp_required, QVN_SI_PLP_REQUIRED}, std::pair{Tuner::plp_unsupported, QVN_SI_PLP_UNSUPPORTED},
        std::pair{Tuner::cancelled, QVN_SI_CANCELLED},
        // A SAT>IP bridge never scans.
        std::pair{Tuner::no_service_table, QVN_SI_NO_SIGNAL}};
    static constexpr std::array channel_table{
        std::pair{Channel::tuner_busy, QVN_SI_BUSY}, std::pair{Channel::no_signal, QVN_SI_NO_SIGNAL},
        std::pair{Channel::plp_required, QVN_SI_PLP_REQUIRED}, std::pair{Channel::plp_unsupported, QVN_SI_PLP_UNSUPPORTED},
        std::pair{Channel::failed, QVN_SI_FAILED}, std::pair{Channel::unknown_channel, QVN_SI_FAILED},
        std::pair{Channel::lease_unknown, QVN_SI_FAILED}, std::pair{Channel::lease_channel_mismatch, QVN_SI_FAILED},
        std::pair{Channel::recording_disabled, QVN_SI_FAILED}, std::pair{Channel::cancelled, QVN_SI_CANCELLED},
        std::pair{Channel::tuner_gone, QVN_SI_GONE}};
    static constexpr std::array stream_table{
        std::pair{End::idle, QVN_SI_IDLE}, std::pair{End::source_ended, QVN_SI_SOURCE_ENDED},
        std::pair{End::too_slow, QVN_SI_TOO_SLOW}};

    /// @brief Maps a role to its wire code through a table.
    /// @param table The role and wire pairs.
    /// @param value The role.
    /// @param fallback The code for a role the table lacks.
    /// @return The wire code.
    template<ScopedStatus Role, std::size_t N>
    [[nodiscard]] std::int32_t encode(const std::array<std::pair<Role, Wire>, N>& table, Role value, Wire fallback) const noexcept
    {
        return map_status(table, value, fallback, [](Role) {});
    }

    /// @brief Maps a wire code to its role through a table, reporting an unknown code once.
    /// @param table The role and wire pairs.
    /// @param status The wire code.
    /// @param fallback The role for an unknown code.
    /// @param logger Where the unknown code is reported, or null.
    /// @return The role.
    template<ScopedStatus Role, std::size_t N>
    [[nodiscard]] Role decode(const std::array<std::pair<Role, Wire>, N>& table, std::int32_t status, Role fallback, spdlog::logger* logger) const noexcept
    {
        if (!known(status)) {
            if (logger) {
                if (!reported_.test_and_set()) { SPDLOG_LOGGER_WARN(logger, "Unknown SAT>IP ABI status {}.", status); }
            }
            return fallback;
        }
        std::array<std::pair<Wire, Role>, N> reversed{};
        std::ranges::transform(table, reversed.begin(), [](const auto& row) { return std::pair{row.second, row.first}; });
        return map_status(reversed, static_cast<Wire>(status), fallback, [](Wire) {});
    }

public:
    /// @brief Encodes a tuner refusal.
    /// @param value The application status.
    /// @return The fixed wire code.
    [[nodiscard]] std::int32_t write(Tuner value) const noexcept { return encode(tuner_table, value, QVN_SI_FAILED); }
    /// @brief Encodes a channel refusal.
    /// @param value The application status.
    /// @return The fixed wire code.
    [[nodiscard]] std::int32_t write(Channel value) const noexcept { return encode(channel_table, value, QVN_SI_FAILED); }
    /// @brief Encodes the end of a packet stream.
    /// @param value The application status.
    /// @return The fixed wire code.
    [[nodiscard]] std::int32_t write(End value) const noexcept { return encode(stream_table, value, QVN_SI_SOURCE_ENDED); }
    /// @brief Decodes a tuner refusal and reports unknown wire values once.
    /// @param status The wire code.
    /// @param logger Where an unknown code is reported, or null.
    /// @return The application status; a failure for an unknown code.
    [[nodiscard]] Tuner tuner(std::int32_t status, spdlog::logger* logger = nullptr) const noexcept
    {
        return decode(tuner_table, status, Tuner::failed, logger);
    }
    /// @brief Decodes a tuner refusal and reports unknown wire values once on the diagnostics port.
    /// @param status The wire code.
    /// @param diagnostics Where an unknown code is reported.
    /// @return The application status; a failure for an unknown code.
    [[nodiscard]] Tuner tuner(std::int32_t status, application::Diagnostics& diagnostics) const noexcept
    {
        if (!known(status) && !reported_.test_and_set()) { diagnostics.warning("satip.status", "Unknown SAT>IP ABI status {}.", status); }
        return decode(tuner_table, status, Tuner::failed, nullptr);
    }
    /// @brief Decodes a channel refusal.
    /// @param status The wire code.
    /// @param logger Where an unknown code is reported, or null.
    /// @return The application status; a failure for an unknown code.
    [[nodiscard]] Channel channel(std::int32_t status, spdlog::logger* logger = nullptr) const noexcept
    {
        return decode(channel_table, status, Channel::failed, logger);
    }
    /// @brief Decodes a stream end.
    /// @param status The wire code.
    /// @param logger Where an unknown code is reported, or null.
    /// @return The application status; the end of the source for an unknown code.
    [[nodiscard]] End stream(std::int32_t status, spdlog::logger* logger = nullptr) const noexcept
    {
        return decode(stream_table, status, End::source_ended, logger);
    }
    /// @brief Determines whether the status belongs to this ABI.
    /// @param status The wire code.
    /// @return `true` if the ABI names the code; otherwise, `false`.
    [[nodiscard]] bool known(std::int32_t status) const noexcept { return status >= QVN_SI_OK && status <= QVN_SI_CANCELLED; }

private:
    mutable std::atomic_flag reported_{};
};

} // namespace qvn::adapters
