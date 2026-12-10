#pragma once

#include <cstring>
#include <type_traits>

#include "qvntuner/qvntuner.h"

namespace qvn::cabi {

/// @brief Writes a record into the structure of a caller, which declares the size it was compiled with.
/// @details A caller whose structure is smaller than the first version is refused. A later version of the library that adds fields
/// at the end copies no more than the caller's `struct_size` holds; this version has one size.
class Publication final {
public:
    /// @brief Copies a record to the caller's structure and keeps the `struct_size` the caller set.
    /// @tparam Record A structure of the header that starts with `struct_size`.
    /// @param out The caller's structure; not null.
    /// @param value The record.
    /// @return `QVN_STATUS_OK`, or `QVN_STATUS_INVALID_ARGUMENT` when the caller's structure is smaller than `Record`.
    template <typename Record>
        requires std::is_trivially_copyable_v<Record> && requires(Record record) { record.struct_size; }
    [[nodiscard]] qvn_status into(Record* out, const Record& value) const noexcept
    {
        if (out->struct_size < sizeof(Record)) { return QVN_STATUS_INVALID_ARGUMENT; }
        Record published = value;
        published.struct_size = out->struct_size;
        std::memcpy(out, &published, sizeof(Record));
        return QVN_STATUS_OK;
    }
};

} // namespace qvn::cabi