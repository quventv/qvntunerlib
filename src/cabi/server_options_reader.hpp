#pragma once

#include <expected>

#include "qvntuner/qvntuner.h"
#include "qvntuner/server.hpp"

namespace qvn::cabi {

/// @brief Reads what the frontends of a session are made from.
class ServerOptionsReader final {
public:
    /// @brief Gives the structure a caller starts from: the defaults of the C++ interface.
    /// @return The structure, with `struct_size` set and every text null.
    [[nodiscard]] qvn_server_options defaults() const noexcept;

    /// @brief Turns the options structure into the options of the C++ interface.
    /// @details A field a later version adds is read only when `struct_size` covers it and keeps its default when it does not. A null
    /// text takes the default of its option. The checks the C++ interface makes when the server starts, such as the length of the
    /// token or a port asked twice, are made there.
    /// @param options The structure.
    /// @return The options, `QVN_STATUS_INVALID_ARGUMENT` for a structure smaller than the first version, or `QVN_STATUS_INVALID_OPTION`
    /// for a port above 65535.
    [[nodiscard]] std::expected<qvntuner::ServerOptions, qvn_status> read(const qvn_server_options& options) const;
};

} // namespace qvn::cabi