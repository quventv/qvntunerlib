#pragma once

#include "application/guide_source.hpp"
#include "application/guide_store.hpp"
#include "application/lineup_source.hpp"

namespace qvn::application {

/// @brief Builds a lineup guide from stored events.
class LineupGuide final : public GuideSource {
public:
    /// @brief Initializes the guide of a line-up.
    /// @param lineup The line-up; it outlives this object.
    /// @param events The store; it outlives this object.
    LineupGuide(const LineupSource& lineup, const GuideEventSource& events);

    /// @brief Writes the guide as it stands.
    /// @return XMLTV with numbered channels and their stored events.
    [[nodiscard]] std::string document() const override;

private:
    const LineupSource& lineup_;
    const GuideEventSource& events_;
};

} // namespace qvn::application
