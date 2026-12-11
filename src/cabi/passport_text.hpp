#pragma once

#include <cstddef>
#include <expected>
#include <string>

#include "qvntuner/error.hpp"
#include "qvntuner/session.hpp"

namespace qvn::cabi {

/// @brief Writes the passport of a device as the document the HTTP interface serves.
/// @details The document is made by the writer of the HTTP interface, so the two interfaces cannot tell different things of one device.
class PassportText final {
public:
    /// @brief Reads the passport of a device and writes it.
    /// @param session The session.
    /// @param ordinal The position of the device in the list the session gives.
    /// @return The compact JSON document of version 1, or `Error::unknown_device`, `Error::tuner_gone`,
    /// `Error::passport_unavailable` or the tuner error that stopped the read.
    [[nodiscard]] std::expected<std::string, qvntuner::Error> of(const qvntuner::Session& session, std::size_t ordinal) const;
};

} // namespace qvn::cabi