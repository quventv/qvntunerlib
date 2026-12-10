#pragma once

#include <expected>
#include <string_view>

#include "application/diagnostics.hpp"
#include "delivery/delivery_frontend.hpp"
#include "qvntuner/error.hpp"

namespace qvntuner {

/// @brief Turns a frontend that could not listen into the error of the server and says why in the diagnostics.
class FrontendRefusal final {
public:
    /// @brief Writes the refusal as an error line.
    /// @param diagnostics The port that receives the line.
    /// @param frontend What the frontend is called in the line; it names no address.
    /// @param error The reason the frontend gave.
    /// @return `Error::listen_failed`, ready to be returned.
    [[nodiscard]] std::unexpected<Error> of(qvn::application::Diagnostics& diagnostics, std::string_view frontend,
        qvn::delivery::FrontendError error) const;
};

} // namespace qvntuner
