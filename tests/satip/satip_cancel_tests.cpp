#include "adapters/satip/satip_status.hpp"
#include <catch2/catch_test_macros.hpp>

TEST_CASE("SAT>IP cancellation keeps its distinct wire and application meanings", "[satip][cancel]")
{
    const qvn::adapters::SatIpStatus status;
    CHECK(status.write(qvn::application::TunerError::cancelled) == QVN_SI_CANCELLED);
    CHECK(status.tuner(QVN_SI_CANCELLED) == qvn::application::TunerError::cancelled);
    CHECK(status.write(qvn::application::ChannelOpenError::cancelled) == QVN_SI_CANCELLED);
    CHECK(status.channel(QVN_SI_CANCELLED) == qvn::application::ChannelOpenError::cancelled);
}
