#pragma once

#include <optional>
#include <span>
#include <string>

#include "application/guide_now.hpp"
#include "application/guide_refresh.hpp"
#include "application/network_clock.hpp"
#include "domain/event_details.hpp"

namespace qvn::delivery {

/// @brief Writes what the guide knows as JSON for the native interface.
class GuideDocuments final {
public:
    /// @brief Writes what each channel has on the air and what follows.
    /// @param answers One answer for each channel, in the order they are listed.
    /// @return A JSON array of `{"number","name","now","next"}`; `now` and `next` are `null` when the guide holds no such event,
    /// otherwise the event document with the instants in Unix seconds, each main genre named once, each rating from 1 to 15 as
    /// `{"country","age"}`, a CRID or `null` in `seriesCrid` and `episodeCrid` and one of the six codes in `runningStatus`.
    [[nodiscard]] std::string now(std::span<const application::ChannelNow> answers) const;

    /// @brief Writes the events of one channel that overlap a window.
    /// @param events The events, ordered by start time.
    /// @return A JSON array of the event document `now` writes, `[]` when there is none.
    [[nodiscard]] std::string window(std::span<const application::GuideEvent> events) const;

    /// @brief Writes how the local clock stood against the broadcast time.
    /// @param reading The last comparison.
    /// @return `{"known","skewSeconds","observed","suspect","toleranceSeconds"}`; `skewSeconds` is the broadcast time minus the local time and
    /// `observed` the local instant in Unix seconds, both `null` while `known` is false.
    [[nodiscard]] std::string clock(const std::optional<application::ClockReading>& reading) const;

    /// @brief Writes where a guide refresh stands.
    /// @param status The status.
    /// @return `{"running","total","visited","skipped","events","outcome","refusal"}`; `refusal` is the code of the last refused start, or `null`.
    [[nodiscard]] std::string refresh(const application::GuideRefreshStatus& status) const;

private:
    /// @brief Writes the main genres of an event, each named once.
    /// @param content The content nibbles of the event.
    /// @return A JSON array of names; a level that names no genre is left out.
    [[nodiscard]] std::string genres(std::span<const domain::ContentNibble> content) const;

    /// @brief Writes the ratings of an event that name an age.
    /// @param held The ratings of the event.
    /// @return A JSON array of `{"country","age"}`; a rating with no age is left out.
    [[nodiscard]] std::string ratings(std::span<const domain::ParentalRating> held) const;

    /// @brief Writes one event.
    /// @param held The event.
    /// @return `{"event","start","stop","title","description","extendedDescription","genres","ratings","seriesCrid","episodeCrid","runningStatus"}`; a CRID is `null` when
    /// the event has none and the running status is one of the six codes.
    [[nodiscard]] std::string event(const application::GuideEvent& held) const;

    /// @brief Writes an event that may be absent.
    /// @param held The event, or nothing.
    /// @return The document of `event`, or `null`.
    [[nodiscard]] std::string event(const std::optional<application::GuideEvent>& held) const;

    /// @brief Writes a CRID.
    /// @param text The CRID, empty when the event has none.
    /// @return A JSON string, or `null` for an empty text.
    [[nodiscard]] static std::string crid(const std::string& text);
};

} // namespace qvn::delivery
