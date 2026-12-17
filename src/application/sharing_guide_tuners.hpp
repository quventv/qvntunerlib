#pragma once

#include "application/guide_refresh.hpp"
#include "application/multiplex_sharing.hpp"

namespace qvn::application {

/// @brief Gives a refresh the tuners of a sharing that nobody holds.
/// @details The share is a refresh share: a viewer or a recording takes it away, and the lease says so.
class SharingGuideTuners final : public GuideTunerSource {
public:
    /// @brief Makes the source of a sharing.
    /// @param sharing The sharing of the tuners; it outlives this object and the leases it gives.
    explicit SharingGuideTuners(MultiplexSharing& sharing) noexcept : sharing_(sharing) {}

    /// @inheritdoc
    [[nodiscard]] std::expected<std::unique_ptr<GuideTunerLease>, LeaseError> reserve() override;

private:
    /// @brief The sharing the tuners come from.
    MultiplexSharing& sharing_;
};

} // namespace qvn::application
