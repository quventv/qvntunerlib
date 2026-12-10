#pragma once

#include <cerrno>
#include <cstddef>

#include "adapters/linuxdvb/frontend_session.hpp"

namespace qvn::adapters::linuxdvb {

/// @brief Holds the system calls a frontend session makes, so a test can stand in for the kernel.
/// @details A call reports a failure as a negative error number, never through `errno`, which belongs to the thread.
class KernelCalls {
public:
    virtual ~KernelCalls() = default;

    /// @brief Opens a frontend for reading, without taking it from another program.
    /// @param adapter The adapter number.
    /// @param frontend The frontend number on the adapter.
    /// @return The descriptor, or the negative error number.
    [[nodiscard]] virtual int open_frontend(std::size_t adapter, std::size_t frontend) noexcept = 0;

    /// @brief Makes a control call on an open frontend.
    /// @param descriptor The descriptor `open_frontend` returned.
    /// @param request The request code of the kernel header.
    /// @param argument The structure the request reads and fills; the one the request names, at the size it names.
    /// @return Zero, or the negative error number.
    [[nodiscard]] virtual int control(int descriptor, unsigned long request, void* argument) noexcept = 0;

    /// @brief Closes a frontend.
    /// @param descriptor The descriptor `open_frontend` returned.
    virtual void close(int descriptor) noexcept = 0;

protected:
    KernelCalls() = default;
    KernelCalls(const KernelCalls&) = default;
    KernelCalls& operator=(const KernelCalls&) = default;
};

/// @brief Reads what a failed system call means for a frontend.
class KernelError final {
public:
    /// @brief Makes the error of a call.
    /// @param code The negative error number the call returned.
    explicit constexpr KernelError(int code) noexcept : code_(code < 0 ? -code : code) {}

    /// @brief Names the fault the error stands for.
    /// @return `gone` when the node or the device is not there, `busy` when another program holds it, `unsupported` when the
    /// request is not offered, otherwise `failed`.
    [[nodiscard]] constexpr FrontendFault fault() const noexcept
    {
        switch (code_) {
        case ENOENT:
        case ENODEV:
        case ENXIO: return FrontendFault::gone;
        case EBUSY: return FrontendFault::busy;
        case ENOTTY:
        case EOPNOTSUPP:
        case EINVAL: return FrontendFault::unsupported;
        default: return FrontendFault::failed;
        }
    }

private:
    int code_;
};

} // namespace qvn::adapters::linuxdvb
