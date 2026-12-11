#pragma once

#include "qvntuner/qvntuner.h"
#include "qvntuner/teletext.hpp"

namespace qvn::cabi {

/// @brief Turns the teletext of the C++ interface into the records of the C interface.
/// @details Every record has its `struct_size` set; the caller's size is kept by `Publication` when a record is given out.
class TeletextRecords final {
public:
    /// @brief Maps the address of a page as the records write it: the magazine times 256 plus the page number.
    /// @param address The address.
    /// @return The number, from 0x100 to 0x8FF.
    [[nodiscard]] static uint32_t number_of(const qvntuner::TeletextAddress& address) noexcept;

    /// @brief Maps a page of the index with the number of its sub-codes.
    /// @param entry The entry.
    /// @return The record.
    [[nodiscard]] qvn_teletext_entry of(const qvntuner::TeletextPageEntry& entry) const noexcept;

    /// @brief Maps the header of a page.
    /// @param page The page.
    /// @return The record.
    [[nodiscard]] qvn_teletext_info info_of(const qvntuner::TeletextPage& page) const noexcept;

    /// @brief Maps one cell of a page.
    /// @param cell The cell.
    /// @return The record.
    [[nodiscard]] qvn_teletext_cell of(const qvntuner::TeletextCell& cell) const noexcept;
};

} // namespace qvn::cabi
