#include "application/sharing_guide_tuners.hpp"

#include <utility>

namespace qvn::application {

namespace {

/// @brief Holds a refresh share of a tuner.
class SharedTuner final : public GuideTunerLease {
public:
    /// @brief Holds the share of a tuner.
    /// @param lease The share.
    explicit SharedTuner(Lease<RefreshClaim> lease) noexcept : lease_(std::move(lease)) {}

    /// @inheritdoc
    [[nodiscard]] std::size_t tuner() const override { return lease_.tuner(); }

    /// @inheritdoc
    [[nodiscard]] bool revoked() const noexcept override { return lease_.revoked(); }

private:
    /// @brief The share of the tuner.
    Lease<RefreshClaim> lease_;
};

} // namespace

std::expected<std::unique_ptr<GuideTunerLease>, LeaseError> SharingGuideTuners::reserve()
{
    auto lease = sharing_.reserve_for_refresh();
    if (!lease) { return std::unexpected(lease.error()); }
    return std::make_unique<SharedTuner>(std::move(*lease));
}

} // namespace qvn::application
