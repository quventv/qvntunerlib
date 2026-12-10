#pragma once

#include <array>
#include <cstdint>

#include "application/device_passport.hpp"

namespace qvn::adapters::linuxdvb {

/// @brief Pairs a delivery system number of the Linux DVB interface with the system it names.
struct KernelDelivery {
    /// @brief The number `DTV_ENUM_DELSYS` reports, the value of `SYS_*` in the kernel header.
    std::uint32_t number;
    /// @brief The system.
    application::DeliverySystem system;
};

/// @brief The delivery systems of the Linux DVB interface, in the order of its numbers from 1.
inline constexpr std::array<KernelDelivery, 19> kernel_deliveries{{
    {1, application::DeliverySystem::dvb_c},
    {2, application::DeliverySystem::dvb_c_annex_b},
    {3, application::DeliverySystem::dvb_t},
    {4, application::DeliverySystem::dss},
    {5, application::DeliverySystem::dvb_s},
    {6, application::DeliverySystem::dvb_s2},
    {7, application::DeliverySystem::dvb_h},
    {8, application::DeliverySystem::isdb_t},
    {9, application::DeliverySystem::isdb_s},
    {10, application::DeliverySystem::isdb_c},
    {11, application::DeliverySystem::atsc},
    {12, application::DeliverySystem::atsc_mh},
    {13, application::DeliverySystem::dtmb},
    {14, application::DeliverySystem::cmmb},
    {15, application::DeliverySystem::dab},
    {16, application::DeliverySystem::dvb_t2},
    {17, application::DeliverySystem::dvb_s_turbo},
    {18, application::DeliverySystem::dvb_c_annex_c},
    {19, application::DeliverySystem::dvb_c2},
}};

/// @brief Pairs a capability bit of `dvb_frontend_info::caps` with the modulation it states.
struct KernelModulation {
    /// @brief The bit, a `FE_CAN_*` value of the kernel header.
    std::uint32_t bit;
    /// @brief The modulation.
    application::Modulation modulation;
};

/// @brief The modulations a frontend states, with their capability bits.
inline constexpr std::array<KernelModulation, 8> kernel_modulations{{
    {0x400, application::Modulation::qpsk},
    {0x800, application::Modulation::qam_16},
    {0x1000, application::Modulation::qam_32},
    {0x2000, application::Modulation::qam_64},
    {0x4000, application::Modulation::qam_128},
    {0x8000, application::Modulation::qam_256},
    {0x200000, application::Modulation::vsb_8},
    {0x400000, application::Modulation::vsb_16},
}};

/// @brief The frontend detects the error correction itself (`FE_CAN_FEC_AUTO`).
inline constexpr std::uint32_t can_fec_auto = 0x200;
/// @brief The frontend selects among several pipes of a carrier (`FE_CAN_MULTISTREAM`).
inline constexpr std::uint32_t can_multistream = 0x4000000;

/// @brief FE_CAN_2G_MODULATION: the frontend takes the constellations a second generation satellite system adds.
inline constexpr std::uint32_t can_2g_modulation = 0x10000000;

} // namespace qvn::adapters::linuxdvb
