#include <bit>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <set>

#include <catch2/catch_test_macros.hpp>

#include "adapters/linuxdvb/kernel_calls.hpp"
#include "adapters/linuxdvb/kernel_dvb_codes.hpp"

using namespace qvn::adapters::linuxdvb;
using qvn::application::DeliverySystem;
using qvn::application::Modulation;

TEST_CASE("The kernel delivery table numbers each system once, from 1, and covers every system the passport names", "[linuxdvb][codes]")
{
    std::set<DeliverySystem> systems;
    for (std::size_t at = 0; at < kernel_deliveries.size(); ++at) {
        CHECK(kernel_deliveries[at].number == at + 1);
        systems.insert(kernel_deliveries[at].system);
    }
    CHECK(systems.size() == kernel_deliveries.size());
    for (const auto each : {DeliverySystem::dvb_s, DeliverySystem::dvb_s2, DeliverySystem::dvb_s_turbo, DeliverySystem::dvb_t,
             DeliverySystem::dvb_t2, DeliverySystem::dvb_c, DeliverySystem::dvb_c_annex_b, DeliverySystem::dvb_c_annex_c, DeliverySystem::dvb_c2,
             DeliverySystem::dvb_h, DeliverySystem::isdb_s, DeliverySystem::isdb_t, DeliverySystem::isdb_c, DeliverySystem::atsc,
             DeliverySystem::atsc_mh, DeliverySystem::dtmb, DeliverySystem::cmmb, DeliverySystem::dab, DeliverySystem::dss}) {
        INFO(code_of(each));
        CHECK(systems.contains(each));
    }
}

TEST_CASE("The kernel modulation table has one bit and one modulation for each entry and covers every modulation", "[linuxdvb][codes]")
{
    std::set<std::uint32_t> bits;
    std::set<Modulation> modulations;
    for (const auto& each : kernel_modulations) {
        CHECK(std::has_single_bit(each.bit));
        bits.insert(each.bit);
        modulations.insert(each.modulation);
    }
    CHECK(bits.size() == kernel_modulations.size());
    CHECK(modulations.size() == kernel_modulations.size());
    CHECK(std::has_single_bit(can_fec_auto));
    CHECK(std::has_single_bit(can_multistream));
    CHECK(std::has_single_bit(can_2g_modulation));
    CHECK_FALSE(bits.contains(can_fec_auto));
    CHECK_FALSE(bits.contains(can_multistream));
    CHECK_FALSE(bits.contains(can_2g_modulation));
    for (const auto each : {Modulation::qpsk, Modulation::qam_16, Modulation::qam_32, Modulation::qam_64, Modulation::qam_128,
             Modulation::qam_256, Modulation::vsb_8, Modulation::vsb_16}) {
        CHECK(modulations.contains(each));
    }
}

TEST_CASE("A system error number stands for one fault, whatever its sign", "[linuxdvb][codes]")
{
    CHECK(KernelError(-ENOENT).fault() == FrontendFault::gone);
    CHECK(KernelError(-ENODEV).fault() == FrontendFault::gone);
    CHECK(KernelError(-ENXIO).fault() == FrontendFault::gone);
    CHECK(KernelError(ENOENT).fault() == FrontendFault::gone);
    CHECK(KernelError(-EBUSY).fault() == FrontendFault::busy);
    CHECK(KernelError(-ENOTTY).fault() == FrontendFault::unsupported);
    CHECK(KernelError(-EOPNOTSUPP).fault() == FrontendFault::unsupported);
    CHECK(KernelError(-EINVAL).fault() == FrontendFault::unsupported);
    CHECK(KernelError(-EIO).fault() == FrontendFault::failed);
    CHECK(KernelError(-EACCES).fault() == FrontendFault::failed);
    CHECK(KernelError(0).fault() == FrontendFault::failed);
}

TEST_CASE("Only a fault of the tuner has a tuner failure", "[linuxdvb][codes]")
{
    using qvn::application::TunerError;
    CHECK_FALSE(tuner_error_of(FrontendFault::unsupported));
    CHECK(tuner_error_of(FrontendFault::busy) == TunerError::busy);
    CHECK(tuner_error_of(FrontendFault::gone) == TunerError::gone);
    CHECK(tuner_error_of(FrontendFault::failed) == TunerError::failed);
}
