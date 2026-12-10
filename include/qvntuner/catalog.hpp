#pragma once

/// @file
/// @brief Defines the catalog of the ways of receiving a build brings, which sessions are opened from.

#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "qvntuner/error.hpp"
#include "qvntuner/export.hpp"
#include "qvntuner/session.hpp"

namespace qvntuner {

/// @brief Holds the ways of receiving this build brings, and opens a session over one of them.
/// @details The names it lists are the values `Options::backend` accepts: the one registry answers both, so a name that is
/// listed opens and a name that is not is `Error::unknown_backend`. Making a catalog opens no device. Copies share what the first
/// one holds, and every member function may be called from any thread at the same time as any other.
class QVNTUNER_API BackendCatalog {
public:
    /// @brief Makes the catalog of the backends this build holds.
    /// @exception std::bad_alloc Memory ran out.
    BackendCatalog();

    /// @brief Makes a catalog that shares what another holds.
    /// @param other The catalog to share with.
    BackendCatalog(const BackendCatalog& other) noexcept;
    /// @brief Takes over what another holds, which is left empty and may only be destroyed or assigned to.
    /// @param other The catalog to take from.
    BackendCatalog(BackendCatalog&& other) noexcept;
    /// @brief Shares what another holds.
    /// @param other The catalog to share with.
    /// @return This catalog.
    BackendCatalog& operator=(const BackendCatalog& other) noexcept;
    /// @brief Takes over what another holds.
    /// @param other The catalog to take from, which is left empty.
    /// @return This catalog.
    BackendCatalog& operator=(BackendCatalog&& other) noexcept;
    /// @brief Destroys the catalog; sessions opened from it stay.
    ~BackendCatalog();

    /// @brief Lists the names of the backends.
    /// @return The names, in alphabetical order.
    [[nodiscard]] std::vector<std::string> names() const;

    /// @brief Tells whether a name is one of the backends.
    /// @param name The name, matched exactly.
    /// @return True when `Options::backend` may be `name`.
    [[nodiscard]] bool holds(std::string_view name) const;

    /// @brief Opens a session over the backend the options name.
    /// @param options What the session is made from.
    /// @return The session, or `Error::invalid_option` for an option out of range, `Error::unknown_backend` for a name this
    /// catalog does not hold, `Error::backend_unavailable` for a backend that could not be made (a library it needs may be missing),
    /// that has no tuner, or when the backends of this build could not all be added,
    /// `Error::unknown_plan` or `Error::invalid_plan_table` for the plan the options name.
    [[nodiscard]] std::expected<Session, Error> open(const Options& options) const;

private:
    struct State;
    std::shared_ptr<const State> state_;
};

} // namespace qvntuner