#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <iterator>

#include <linux/dvb/frontend.h>

#include "adapters/linuxdvb/frontend_session.hpp"
#include "adapters/linuxdvb/kernel_dvb_codes.hpp"

using namespace qvn::adapters::linuxdvb;

TEST_CASE("The delivery system numbers the tables repeat are the ones of the kernel header", "[linuxdvb][header]")
{
    const std::uint32_t kernel[] = {SYS_DVBC_ANNEX_A, SYS_DVBC_ANNEX_B, SYS_DVBT, SYS_DSS, SYS_DVBS, SYS_DVBS2, SYS_DVBH, SYS_ISDBT, SYS_ISDBS,
        SYS_ISDBC, SYS_ATSC, SYS_ATSCMH, SYS_DTMB, SYS_CMMB, SYS_DAB, SYS_DVBT2, SYS_TURBO, SYS_DVBC_ANNEX_C, SYS_DVBC2};

    REQUIRE(std::size(kernel) == kernel_deliveries.size());
    for (std::size_t at = 0; at < kernel_deliveries.size(); ++at) {
        INFO(at);
        CHECK(kernel_deliveries[at].number == kernel[at]);
    }
}

TEST_CASE("The capability bits the tables repeat are the ones of the kernel header", "[linuxdvb][header]")
{
    const std::uint32_t kernel[] = {FE_CAN_QPSK, FE_CAN_QAM_16, FE_CAN_QAM_32, FE_CAN_QAM_64, FE_CAN_QAM_128, FE_CAN_QAM_256, FE_CAN_8VSB, FE_CAN_16VSB};

    REQUIRE(std::size(kernel) == kernel_modulations.size());
    for (std::size_t at = 0; at < kernel_modulations.size(); ++at) {
        INFO(at);
        CHECK(kernel_modulations[at].bit == kernel[at]);
    }
    CHECK(can_fec_auto == FE_CAN_FEC_AUTO);
    CHECK(can_multistream == FE_CAN_MULTISTREAM);
    CHECK(can_2g_modulation == FE_CAN_2G_MODULATION);
}

TEST_CASE("The statistic scales and the property numbers the library names are the ones of the kernel header", "[linuxdvb][header]")
{
    CHECK(static_cast<unsigned>(StatisticScale::not_available) == FE_SCALE_NOT_AVAILABLE);
    CHECK(static_cast<unsigned>(StatisticScale::decibel) == FE_SCALE_DECIBEL);
    CHECK(static_cast<unsigned>(StatisticScale::relative) == FE_SCALE_RELATIVE);
    CHECK(static_cast<unsigned>(StatisticScale::counter) == FE_SCALE_COUNTER);
}