#include "adapters/linuxdvb/posix_kernel_calls.hpp"

#include <array>
#include <cerrno>
#include <format>

#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace qvn::adapters::linuxdvb {

int PosixKernelCalls::open_frontend(std::size_t adapter, std::size_t frontend) noexcept
{
    std::array<char, 64> node{};
    std::format_to_n(node.data(), node.size() - 1, "/dev/dvb/adapter{}/frontend{}", adapter, frontend);
    const int descriptor = ::open(node.data(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    return descriptor >= 0 ? descriptor : -errno;
}

int PosixKernelCalls::control(int descriptor, unsigned long request, void* argument) noexcept
{
    int result = 0;
    do {
        result = ::ioctl(descriptor, request, argument);
    } while (result < 0 && errno == EINTR);
    return result < 0 ? -errno : 0;
}

void PosixKernelCalls::close(int descriptor) noexcept
{
    static_cast<void>(::close(descriptor));
}

} // namespace qvn::adapters::linuxdvb
