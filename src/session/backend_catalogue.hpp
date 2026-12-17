#pragma once

#include <expected>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "application/tuner_backend.hpp"

namespace qvn::session {

/// @brief Names why a backend was not made.
enum class BackendRefusal {
    /// @brief The catalogue holds no backend of the name.
    unknown,
    /// @brief The catalogue holds the name, and its maker made no backend.
    not_made,
};

/// @brief Gets the stable code of a refusal, which the public error of the same meaning writes too.
/// @param refusal The refusal.
/// @return The code, with static storage.
[[nodiscard]] constexpr std::string_view code_of(BackendRefusal refusal) noexcept
{
    switch (refusal) {
    case BackendRefusal::unknown: return "backend.unknown";
    case BackendRefusal::not_made: return "backend.unavailable";
    }
    std::unreachable();
}

/// @brief Names the ways of receiving this build holds and makes the one asked for.
/// @details It is the one place that knows the names: the host, the session and the public catalogue ask it, so a name that
/// is listed is a name that is made, and a name that is not is refused with the same refusal everywhere.
class BackendCatalogue final {
public:
    /// @brief Makes a backend from what it is told.
    using Maker = std::function<std::unique_ptr<application::TunerBackend>(application::BackendRequest)>;

    /// @brief Says why a backend of the build is not in the catalogue.
    struct Absence {
        /// @brief The name the backend would have been asked by.
        std::string name;
        /// @brief The step that failed and the code the system gave, with no path.
        std::string reason;
    };

    /// @brief Initializes a catalogue with no backend.
    BackendCatalogue() = default;

    /// @brief Adds a backend under its name.
    /// @param name The name a command line asks it by.
    /// @param maker Makes it.
    /// @return True for a new nonempty name and callable maker; otherwise false.
    bool add(std::string name, const Maker& maker);

    /// @brief Records that a backend of the build could not be added, so that asking for it is refused as not made and the reason can be told.
    /// @param name The name the backend would have been asked by.
    /// @param reason The step that failed and the code the system gave; it names no path.
    /// @return True for a new nonempty name that the catalogue does not hold; otherwise false.
    bool record_absence(std::string name, std::string reason);

    /// @brief Gets the backends of the build that could not be added.
    /// @return The absences, in the order they were recorded.
    [[nodiscard]] const std::vector<Absence>& absences() const noexcept { return absences_; }

    /// @brief Makes the backend of a name.
    /// @param name The name, matched exactly.
    /// @param request What the backend is told.
    /// @return The nonnull backend, or `unknown` for a name the catalogue does not hold, or `not_made` for a maker that made none or a
    /// name whose absence was recorded.
    [[nodiscard]] std::expected<std::unique_ptr<application::TunerBackend>, BackendRefusal> make(std::string_view name,
        application::BackendRequest request) const;

    /// @brief Tells whether a name is held.
    /// @param name The name, matched exactly.
    /// @return True when `make` would call a maker for it.
    [[nodiscard]] bool holds(std::string_view name) const;

    /// @brief Gets the names held.
    /// @return The names, in alphabetical order.
    [[nodiscard]] std::vector<std::string> names() const;

    /// @brief Writes the names held for a line of text.
    /// @return The names in alphabetical order, separated by a comma and a space; empty when none is held.
    [[nodiscard]] std::string listing() const;

private:
    /// @brief The makers, by name.
    std::map<std::string, Maker, std::less<>> makers_;
    /// @brief The backends of the build that could not be added.
    std::vector<Absence> absences_;
};

} // namespace qvn::session