#pragma once

#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "application/diagnostics_slot.hpp"
#include "application/guide_source.hpp"
#include "application/guide_store.hpp"
#include "application/lineup_source.hpp"

namespace qvn::application {

/// @brief Builds a lineup guide from stored events.
class LineupGuide final : public GuideSource {
public:
    /// @brief Initializes the guide of a line-up, with no log.
    /// @param lineup The line-up; it outlives this object.
    /// @param events The store; it outlives this object.
    LineupGuide(const LineupSource& lineup, const GuideEventSource& events);

    /// @brief Initializes the guide of a line-up that writes what it builds.
    /// @param lineup The line-up; it outlives this object.
    /// @param events The store; it outlives this object.
    /// @param diagnostics The port; it outlives this object.
    LineupGuide(const LineupSource& lineup, const GuideEventSource& events, Diagnostics& diagnostics);

    /// @brief Writes the guide as it stands.
    /// @details Builds the document again only when the line-up or the event revision changed.
    /// @return XMLTV with numbered channels and their stored events.
    [[nodiscard]] std::string document() const override;

private:
    /// @brief The last document with its revision and line-up.
    struct Built {
        /// @brief The revision of the events it was built from.
        std::uint64_t revision;
        /// @brief The line-up it was built from.
        std::vector<NumberedService> lineup;
        /// @brief The document.
        std::string document;
    };

    /// @brief Writes the document of a line-up from the events held now.
    /// @param lineup The line-up.
    /// @return The document; with no programmes when the events cannot be written.
    [[nodiscard]] std::string build(const std::vector<NumberedService>& lineup) const;

    DiagnosticsSlot slot_;
    const LineupSource& lineup_;
    const GuideEventSource& events_;
    mutable std::mutex mutex_;
    mutable std::optional<Built> built_;
};

} // namespace qvn::application
