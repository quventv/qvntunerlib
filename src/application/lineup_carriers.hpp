#pragma once

#include "application/guide_refresh.hpp"
#include "application/lineup.hpp"

namespace qvn::application {

/// @brief Names the carriers of a line-up, each once.
class LineupCarriers final : public CarrierSource {
public:
    /// @brief Makes the source of a line-up.
    /// @param lineup The line-up; it outlives this object.
    explicit LineupCarriers(const Lineup& lineup) noexcept : lineup_(lineup) {}

    /// @inheritdoc
    [[nodiscard]] std::vector<std::shared_ptr<const domain::Multiplex>> carriers() const override;

private:
    const Lineup& lineup_;
};

} // namespace qvn::application
