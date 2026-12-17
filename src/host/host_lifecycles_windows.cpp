#include "host/host_lifecycles.hpp"

#include <utility>
#include <csignal>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <tlhelp32.h>

namespace qvn::host {

namespace {

/// @brief The flag the handlers set.
std::atomic_bool* process_stop = nullptr;

/// @brief Sets the stop flag; the handler of the signals.
extern "C" void signal_stop(int) { process_stop->store(true, std::memory_order_relaxed); }

/// @brief Sets the stop flag on a console event that asks to stop.
/// @param event The event.
/// @return True when the event was handled.
BOOL WINAPI console_stop(DWORD event)
{
    if (event == CTRL_C_EVENT || event == CTRL_BREAK_EVENT) {
        process_stop->store(true, std::memory_order_relaxed);
        return TRUE;
    }
    return FALSE;
}

} // namespace

void install_stop_handlers(std::atomic_bool& stop)
{
    process_stop = &stop;
    std::signal(SIGINT, signal_stop);
    std::signal(SIGTERM, signal_stop);
    // New Windows process groups can inherit ignored CTRL_C.
    SetConsoleCtrlHandler(nullptr, FALSE);
    SetConsoleCtrlHandler(console_stop, TRUE);
}

/// @brief Watches the parent process by a handle on it.
class ChildLifecycle::ParentWatch final {
public:
    /// @brief Closes a handle.
    struct Closer {
        /// @brief Closes the handle.
        /// @param handle The handle.
        void operator()(void* handle) const noexcept { CloseHandle(handle); }
    };

    /// @brief Owns a handle that is closed when it goes.
    using Handle = std::unique_ptr<void, Closer>;

    /// @brief Watches a parent.
    /// @param handle The handle on the parent.
    explicit ParentWatch(Handle handle) noexcept : handle_(std::move(handle)) {}

    /// @brief Tells whether the parent ended.
    /// @return True when the process is no longer running.
    [[nodiscard]] bool gone() const { return WaitForSingleObject(handle_.get(), 0) != WAIT_TIMEOUT; }

private:
    /// @brief The handle on the parent.
    Handle handle_;
};

ChildLifecycle::ChildLifecycle(std::unique_ptr<ParentWatch> parent, const std::atomic_bool& stop, std::ostream& output) noexcept
    : parent_(std::move(parent)), stop_(stop), output_(output) {}

ChildLifecycle::~ChildLifecycle() = default;

std::expected<std::unique_ptr<ChildLifecycle>, std::string> ChildLifecycle::watch(
    std::uint32_t parent, const std::atomic_bool& stop, std::ostream& output)
{
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return std::unexpected("--child cannot determine parent process");
    }
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    DWORD actual = 0;
    for (BOOL more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry)) {
        if (entry.th32ProcessID == GetCurrentProcessId()) {
            actual = entry.th32ParentProcessID;
            break;
        }
    }
    CloseHandle(snapshot);
    if (parent == 0 || actual != parent) {
        return std::unexpected("--child does not name the parent process");
    }
    ParentWatch::Handle handle(OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, parent));
    if (!handle) {
        return std::unexpected("--child cannot watch parent process");
    }
    FILETIME born{}, exited{}, kernel{}, user{}, self_born{};
    if (!GetProcessTimes(handle.get(), &born, &exited, &kernel, &user)
        || !GetProcessTimes(GetCurrentProcess(), &self_born, &exited, &kernel, &user)
        || CompareFileTime(&born, &self_born) > 0 || WaitForSingleObject(handle.get(), 0) != WAIT_TIMEOUT) {
        return std::unexpected("--child parent process is no longer running");
    }
    return std::unique_ptr<ChildLifecycle>(new ChildLifecycle(std::make_unique<ParentWatch>(std::move(handle)), stop, output));
}

bool ChildLifecycle::parent_gone() const { return parent_->gone(); }

} // namespace qvn::host
