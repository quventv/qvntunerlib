#include <catch2/catch_test_macros.hpp>

#include "application/multiplex_sharing.hpp"
#include "application/requester.hpp"

using namespace qvn::application;

namespace {

static_assert(LeaseClaim<ViewerClaim> && LeaseClaim<RecordingClaim> && LeaseClaim<ScanClaim> && LeaseClaim<RefreshClaim>);
static_assert(SharedClaim<ViewerClaim> && SharedClaim<RecordingClaim> && !SharedClaim<ScanClaim> && !SharedClaim<RefreshClaim>);
static_assert(WholeTunerClaim<ScanClaim> && WholeTunerClaim<RefreshClaim> && !WholeTunerClaim<ViewerClaim>);
static_assert(!LeaseClaim<int> && !LeaseClaim<Requester>);

} // namespace

TEST_CASE("Every requester has its own name", "[application][requester]")
{
    CHECK(name_of(Requester::viewer) == "viewer");
    CHECK(name_of(Requester::recording) == "recording");
    CHECK(name_of(Requester::refresh) == "refresh");
    CHECK(name_of(Requester::scan) == "scan");
    CHECK(name_of(Requester::probe) == "probe");
}

TEST_CASE("Each claim says what it is taken for", "[application][requester]")
{
    CHECK(ViewerClaim::requester == Requester::viewer);
    CHECK(RecordingClaim::requester == Requester::recording);
    CHECK(ScanClaim::requester == Requester::scan);
    CHECK(RefreshClaim::requester == Requester::refresh);
    CHECK(ProbeClaim::requester == Requester::probe);
}
