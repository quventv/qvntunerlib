#pragma once

#include <optional>
#include <span>
#include <string>

#include "application/guide_now.hpp"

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

private:
    [[nodiscard]] std::string event(const std::optional<application::GuideEvent>& held) const;
};

} // namespace qvn::delivery
