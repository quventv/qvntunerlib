#include "application/sharing_guide_tuners.hpp"

#include <utility>

namespace qvn::application {

namespace {

/// @brief Holds a scan share for a refresh.
class SharedTuner final : public GuideTunerLease {
public:
    explicit SharedTuner(Lease<ScanClaim> lease) noexcept : lease_(std::move(lease)) {}

    [[nodiscard]] std::size_t tuner() const override { return lease_.tuner(); }
    [[nodiscard]] bool revoked() const noexcept override { return lease_.revoked(); }

private:
    Lease<ScanClaim> lease_;
};

} // namespace

std::expected<std::unique_ptr<GuideTunerLease>, LeaseError> SharingGuideTuners::reserve()
{
    auto lease = sharing_.reserve();
    if (!lease) { return std::unexpected(lease.error()); }
    return std::make_unique<SharedTuner>(std::move(*lease));
}

} // namespace qvn::application
