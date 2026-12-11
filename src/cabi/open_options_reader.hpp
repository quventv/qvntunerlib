#pragma once

#include <expected>

#include "qvntuner/qvntuner.h"
#include "qvntuner/selection.hpp"

namespace qvn::cabi {

/// @brief Reads what a caller opens a stream with.
class OpenOptionsReader final {
public:
    /// @brief Turns the options structure into the options of the C++ interface.
    /// @details The selectors are read at the stride the caller declared, byte by byte into a structure of this library, so a caller
    /// compiled against a later and larger selector works and one compiled against a smaller one is read as far as it goes.
    /// @param options The structure, or null for all components.
    /// @return The options, `QVN_STATUS_INVALID_ARGUMENT` for a structure or a selector smaller than the first version or a null
    /// array of selectors that is said to hold some, or `QVN_STATUS_INVALID_COMPONENT_SELECTION` for a selection the C++ interface refuses.
    [[nodiscard]] std::expected<qvntuner::OpenOptions, qvn_status> read(const qvn_open_options* options) const;
};

} // namespace qvn::cabi