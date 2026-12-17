#include <catch2/catch_test_macros.hpp>

#include "adapters/satip/satip_status.hpp"

TEST_CASE("SAT>IP cancellation keeps its distinct wire and application meanings", "[satip][cancel]")
{
    const qvn::adapters::SatIpStatus status;
    CHECK(status.write(qvn::application::TunerError::cancelled) == QVN_SI_CANCELLED);
    CHECK(status.tuner(QVN_SI_CANCELLED) == qvn::application::TunerError::cancelled);
    CHECK(status.write(qvn::application::ChannelOpenError::cancelled) == QVN_SI_CANCELLED);
    CHECK(status.channel(QVN_SI_CANCELLED) == qvn::application::ChannelOpenError::cancelled);
}

TEST_CASE("SAT>IP removal keeps its distinct wire and application meanings", "[satip][gone]")
{
    const qvn::adapters::SatIpStatus status;
    CHECK(status.write(qvn::application::TunerError::gone) == QVN_SI_GONE);
    CHECK(status.write(qvn::application::ChannelOpenError::tuner_gone) == QVN_SI_GONE);
    CHECK(status.channel(QVN_SI_GONE) == qvn::application::ChannelOpenError::tuner_gone);
    CHECK(status.write(qvn::application::ChannelOpenError::failed) == QVN_SI_FAILED);
    CHECK(status.channel(QVN_SI_FAILED) != qvn::application::ChannelOpenError::tuner_gone);
}