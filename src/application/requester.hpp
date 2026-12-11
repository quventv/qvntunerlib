#pragma once

#include <string_view>
#include <utility>

namespace qvn::application {

/// @brief Names what a share of a tuner was taken for, which decides who may take it away.
enum class Requester {
    /// @brief A person watching a channel; a recording or a scan may take the tuner from the viewers, and a refresh gives way to them.
    viewer,
    /// @brief A recording; it is never taken away, and it takes the tuner from viewers, a scan and a guide refresh.
    recording,
    /// @brief A guide refresh of a whole tuner; a viewer or a recording takes the tuner from it.
    refresh,
    /// @brief A scan of a whole tuner; only a recording takes the tuner from it.
    scan,
    /// @brief A signal probe of a whole tuner, held to point an antenna; anyone who asks for a tuner takes it from the probe first.
    probe,
};

/// @brief Gets the lowercase name of a requester.
/// @param requester The requester.
/// @return The name, with static storage.
[[nodiscard]] constexpr std::string_view name_of(Requester requester) noexcept
{
    switch (requester) {
    case Requester::viewer: return "viewer";
    case Requester::recording: return "recording";
    case Requester::refresh: return "refresh";
    case Requester::scan: return "scan";
    case Requester::probe: return "probe";
    }
    std::unreachable();
}

} // namespace qvn::application
