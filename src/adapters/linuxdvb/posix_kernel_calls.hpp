#pragma once

#include "adapters/linuxdvb/kernel_calls.hpp"

namespace qvn::adapters::linuxdvb {

/// @brief Makes the system calls of a Linux machine.
class PosixKernelCalls final : public KernelCalls {
public:
    /// @inheritdoc
    [[nodiscard]] int open_frontend(std::size_t adapter, std::size_t frontend) noexcept override;

    /// @inheritdoc
    [[nodiscard]] int control(int descriptor, unsigned long request, void* argument) noexcept override;

    /// @inheritdoc
    void close(int descriptor) noexcept override;
};

} // namespace qvn::adapters::linuxdvb
