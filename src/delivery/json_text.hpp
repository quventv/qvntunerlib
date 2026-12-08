#pragma once

#include <string>
#include <string_view>

namespace qvn::delivery {

/// @brief Writes text as a JSON string.
class JsonText final {
public:
    /// @brief Quotes text.
    /// @param text The text, potentially containing invalid UTF-8.
    /// @return The quoted and escaped text, replacing invalid UTF-8 with U+FFFD.
    [[nodiscard]] std::string quoted(std::string_view text) const;
};

} // namespace qvn::delivery