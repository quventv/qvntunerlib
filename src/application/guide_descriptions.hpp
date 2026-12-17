#pragma once

#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_set>

#include "application/diagnostics.hpp"
#include "application/guide_assembler.hpp"

namespace qvn::application {

/// @brief Writes the short and the extended description of the events of a guide as one text each.
/// @details A text split over the two descriptors can reach the guide without the space of a cut between two words.
/// The words of the other events tell such a cut from one inside a word.
class GuideDescriptions final {
public:
    /// @brief Counts what was done with the descriptions asked for.
    struct Tally {
        /// @brief The texts split by the broadcaster that were joined again.
        std::size_t rejoined = 0;
        /// @brief The ones among them that got back the space of the cut.
        std::size_t spaced = 0;
        /// @brief The events that have no description.
        std::size_t without = 0;
    };

    /// @brief Initializes the words known from the events of a guide.
    /// @param events The events, which are read and not kept.
    /// @param diagnostics Takes a line of trace for each split text; it outlives this object.
    GuideDescriptions(std::span<const GuideEvent* const> events, Diagnostics& diagnostics);

    /// @brief Gets what was done so far.
    /// @return The counts.
    [[nodiscard]] const Tally& tally() const noexcept { return tally_; }

    /// @brief Gets the description of an event.
    /// @param event The event.
    /// @return The text, or an empty string when neither description holds more than spaces and punctuation.
    [[nodiscard]] std::string of(const GuideEvent& event);

private:
    /// @brief Hashes a stored word and a looked-up view alike.
    struct Hash {
        /// @brief Lets a set look a word up by view, with no string made.
        using is_transparent = void;
        /// @brief Hashes a word.
        /// @param word The word.
        /// @return The hash.
        [[nodiscard]] std::size_t operator()(std::string_view word) const noexcept { return std::hash<std::string_view>{}(word); }
    };

    /// @brief Adds the whole words of an event to the known ones.
    /// @param event The event.
    void learn(const GuideEvent& event);

    /// @brief Determines whether a word is known.
    /// @param word The word, in small letters.
    /// @return True when an event of the guide holds it.
    [[nodiscard]] bool knows(std::string_view word) const { return words_.contains(word); }

    /// @brief Gets what stands between the two descriptions of an event.
    /// @param event The event, whose two descriptions are not empty.
    /// @return A separator with static storage.
    [[nodiscard]] std::string_view between(const GuideEvent& event) const;

    /// @brief Gets what stands at the cut of a text split in two.
    /// @param brief The first part.
    /// @param extended The second part.
    /// @return A separator with static storage.
    [[nodiscard]] std::string_view at_cut(std::string_view brief, std::string_view extended) const;

    /// @brief Gets what stands at a cut that has a letter on each side.
    /// @param brief The first part.
    /// @param extended The second part.
    /// @return A space for a cut between two words; otherwise, an empty view.
    [[nodiscard]] std::string_view between_letters(std::string_view brief, std::string_view extended) const;

    /// @brief Joins the two descriptions of an event that both say something.
    /// @param event The event.
    /// @return The joined text.
    [[nodiscard]] std::string joined(const GuideEvent& event);

    /// @brief The whole words the events of the guide hold, in small letters.
    std::unordered_set<std::string, Hash, std::equal_to<>> words_;
    Diagnostics& diagnostics_;
    Tally tally_;
};

} // namespace qvn::application
