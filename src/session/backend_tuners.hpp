#pragma once

#include <cstddef>
#include <memory>

#include "application/tuner_backend.hpp"

namespace qvn::session {

/// @brief Makes the tuner a scan asks of a backend, on the thread of the scan.
class BackendTuners final {
public:
    /// @brief Makes the source of the tuners of a backend.
    /// @param backend The backend; it outlives this object.
    explicit BackendTuners(const application::TunerBackend& backend) noexcept : backend_(backend) {}

    /// @brief Makes the tuner of an index.
    /// @param tuner The zero-based index of the tuner.
    /// @return The tuner; the scan closes it before reception uses the same device.
    [[nodiscard]] std::unique_ptr<application::Tuner> operator()(std::size_t tuner) const { return backend_.tuner(tuner); }

private:
    /// @brief The backend the tuners are made by.
    const application::TunerBackend& backend_;
};

} // namespace qvn::session
