#include <catch2/catch_test_macros.hpp>

#include "adapters/tsduck/tsduck_failure.hpp"

using qvn::adapters::tuner_error_from_report;
using qvn::application::TunerError;

TEST_CASE("A locator rejecting the requested pipe is distinct from a busy or missing tuner", "[tsduck][failure]")
{
    CHECK(tuner_error_from_report("IDVBTLocator2::put_PhysicalLayerPipeId failed") == TunerError::plp_unsupported);
    CHECK(tuner_error_from_report("error setting PhysicalLayerPipeId") == TunerError::plp_unsupported);
    CHECK(tuner_error_from_report("cannot start DirectShow graph") == TunerError::busy);
    CHECK(tuner_error_from_report("Device or resource busy") == TunerError::busy);
    CHECK(tuner_error_from_report("receive timeout on device") == TunerError::no_signal);
    CHECK(tuner_error_from_report("no input DVB signal after 8000 ms") == TunerError::no_signal);
    CHECK(tuner_error_from_report("no such device") == TunerError::gone);
    CHECK(tuner_error_from_report("unclassified") == TunerError::failed);
    CHECK(tuner_error_from_report("") == TunerError::failed);
}

TEST_CASE("Only a device that is not found has left; whatever else is not found is a failure", "[tsduck][failure]")
{
    static_assert(tuner_error_from_report("device \"WinTV-soloHD DVBT Tuner\" not found") == TunerError::gone);
    static_assert(tuner_error_from_report("device /dev/dvb/adapter0 not found") == TunerError::gone);
    static_assert(tuner_error_from_report("device index 3 not found") == TunerError::gone);

    static_assert(tuner_error_from_report("service id 0x0001 (1) not found in PAT") == TunerError::failed);
    static_assert(tuner_error_from_report("service \"Rai 1\" not found in SDT") == TunerError::failed);
    static_assert(tuner_error_from_report("receiver filter \"capture\" not found") == TunerError::failed);
    static_assert(tuner_error_from_report("Model for TSDuck HF Band XML files not found") == TunerError::failed);
    static_assert(tuner_error_from_report("not found") == TunerError::failed);
    // Reversed, the words name no lost device.
    static_assert(tuner_error_from_report("PMT not found on device 2") == TunerError::failed);
    SUCCEED();
}
