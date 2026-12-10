#pragma once

#include <expected>

#include "qvntuner/error.hpp"
#include "qvntuner/session.hpp"
#include "session/backend_catalogue.hpp"

namespace qvn::host {

/// @brief Opens sessions over the backends of a catalogue, with what a host gives them: the log of the caller, the data
/// folder, the platform's probe and the system clocks.
/// @details The catalogue is the one that lists the names, so a name that is listed is made here and a name that is not is
/// `Error::unknown_backend`. The options are checked before a backend is made.
class SessionOpener final {
public:
    /// @brief Makes the opener of a catalogue.
    /// @param catalogue The backends; the opener keeps its own copy.
    explicit SessionOpener(session::BackendCatalogue catalogue) noexcept : catalogue_(std::move(catalogue)) {}

    /// @brief Gets the catalogue the opener opens from.
    /// @return The catalogue.
    [[nodiscard]] const session::BackendCatalogue& catalogue() const noexcept { return catalogue_; }

    /// @brief Opens a session.
    /// @param options What the session is made from.
    /// @return The session, or the refusal of the options, of the catalogue or of the assembly.
    [[nodiscard]] std::expected<qvntuner::Session, qvntuner::Error> open(const qvntuner::Options& options) const;

private:
    session::BackendCatalogue catalogue_;
};

} // namespace qvn::host