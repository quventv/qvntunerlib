#pragma once

#include <expected>
#include <string>
#include <string_view>
#include <vector>

#include "qvntuner/catalog.hpp"
#include "qvntuner/error.hpp"
#include "qvntuner/session.hpp"

namespace qvn::cabi {

/// @brief Names the ways of receiving and opens a session over one of them, for the catalog handle of the C interface.
/// @details The library makes the catalog of its build; a test makes one over backends that need no device.
class CatalogSource {
public:
    /// @brief Destroys the source.
    virtual ~CatalogSource() = default;

    /// @brief Lists the names of the backends.
    /// @return The names, in alphabetical order.
    [[nodiscard]] virtual std::vector<std::string> names() const = 0;

    /// @brief Tells whether a name is one of the backends.
    /// @param name The name, matched exactly.
    /// @return True when `Options::backend` may be `name`.
    [[nodiscard]] virtual bool holds(std::string_view name) const = 0;

    /// @brief Opens a session over the backend the options name.
    /// @param options What the session is made from.
    /// @return The session, or the reason it was not opened.
    [[nodiscard]] virtual std::expected<qvntuner::Session, qvntuner::Error> open(const qvntuner::Options& options) const = 0;

protected:
    CatalogSource() = default;
    CatalogSource(const CatalogSource&) = default;
    CatalogSource& operator=(const CatalogSource&) = default;
};

/// @brief The catalog of the backends this build holds.
class BuiltInCatalogSource final : public CatalogSource {
public:
    /// @brief Lists the names the catalog of the build holds.
    /// @return The names, in alphabetical order.
    [[nodiscard]] std::vector<std::string> names() const override { return catalog_.names(); }

    /// @brief Tells whether the catalog of the build holds a name.
    /// @param name The name, matched exactly.
    /// @return True when it does.
    [[nodiscard]] bool holds(std::string_view name) const override { return catalog_.holds(name); }

    /// @brief Opens a session over a backend of the build.
    /// @param options What the session is made from.
    /// @return The session, or the reason it was not opened.
    [[nodiscard]] std::expected<qvntuner::Session, qvntuner::Error> open(const qvntuner::Options& options) const override
    {
        return catalog_.open(options);
    }

private:
    /// @brief The catalog of the build.
    qvntuner::BackendCatalog catalog_;
};

} // namespace qvn::cabi