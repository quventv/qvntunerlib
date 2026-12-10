#pragma once

#include <optional>
#include <span>
#include <string>

#include "application/guide_now.hpp"
#include "application/guide_refresh.hpp"
#include "application/network_clock.hpp"

namespace qvn::delivery {

/// @brief Writes what the guide knows as JSON for the native interface.
class GuideDocuments final {
public:
    /// @brief Writes what each channel has on the air and what follows.
    /// @param answers One answer for each channel, in the order they are listed.
    /// @return A JSON array of `{"number","name","now","next"}`; `now` and `next` are `null` when the guide holds no such event,
    /// otherwise `{"event","start","stop","title","description","extendedDescription","genres","ratings"}` with the
    /// instants in Unix seconds, each main genre named once and each rating from 1 to 15 as `{"country","age"}`.
    [[nodiscard]] std::string now(std::span<const application::ChannelNow> answers) const;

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
    [[nodiscard]] std::string event(const std::optional<application::GuideEvent>& held) const;
};

} // namespace qvn::delivery
