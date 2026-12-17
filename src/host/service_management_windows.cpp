#include "host/service_management.hpp"
#include "host/stop_deadline.hpp"

#include "application/handled_exception.hpp"

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <type_traits>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace qvn::host {
namespace {

/// @brief The wait the service manager is told of while the host starts, in milliseconds.
constexpr DWORD start_hint_ms = 60000;
/// @brief The wait the service manager is told of while the host stops, in milliseconds.
constexpr DWORD stop_hint_ms = 5000;
/// @brief The longest a service is waited for to stop before its removal.
constexpr std::chrono::seconds removal_wait{5};
/// @brief The pause between two looks at a service that is stopping.
constexpr std::chrono::milliseconds removal_poll{50};

/// @brief The name of the service.
constexpr wchar_t service_name[] = L"qvntuner";

/// @brief Closes a handle of the service manager.
struct CloseService final {
    /// @brief Closes the handle.
    /// @param handle The handle.
    void operator()(SC_HANDLE handle) const noexcept { CloseServiceHandle(handle); }
};
/// @brief Owns a handle of the service manager that is closed when it goes.
using ServiceHandle = std::unique_ptr<std::remove_pointer_t<SC_HANDLE>, CloseService>;

/// @brief Words a refusal of the service manager.
/// @param operation What was asked.
/// @param code The Windows error.
/// @return A sentence that asks for elevation when it was denied, and names the error otherwise.
[[nodiscard]] std::string manager_error(std::string_view operation, DWORD code)
{
    return code == ERROR_ACCESS_DENIED ? std::string(operation) + " requires Windows administrator elevation"
                                     : std::string(operation) + " failed: Windows error " + std::to_string(code);
}

/// @brief Runs until SCM asks the service to stop and publishes SCM status transitions.
class ScmLifecycle final : public application::HostLifecycle {
public:
    /// @brief Makes the lifecycle.
    /// @param signal Set by the signal handlers; it outlives the lifecycle.
    explicit ScmLifecycle(const std::atomic_bool& signal) : signal_(signal) {}

    /// @brief Registers the handler of the controls and tells the manager the start is pending.
    /// @return `true` if both were done; otherwise, `false`.
    [[nodiscard]] bool register_handler()
    {
        handle_ = RegisterServiceCtrlHandlerExW(service_name, &ScmLifecycle::control, this);
        return handle_ && status(SERVICE_START_PENDING, 0);
    }

    /// @inheritdoc
    void ready(const application::ReadyNotice&) override
    {
        const std::scoped_lock lock(mutex_);
        if (!stop_requested() && !status(SERVICE_RUNNING, 0)) {
            throw std::runtime_error("SCM rejected ready status");
        }
    }

    /// @inheritdoc
    [[nodiscard]] bool stop_requested() const override
    {
        return signal_.load(std::memory_order_relaxed) || stop_.load(std::memory_order_relaxed);
    }

    /// @brief Tells the manager the service stopped.
    /// @param outcome The exit status of the host; zero for none.
    void finish(int outcome)
    {
        const std::scoped_lock lock(mutex_);
        static_cast<void>(status(SERVICE_STOPPED, outcome));
    }

private:
    /// @brief Takes a control of the manager: a stop or a shutdown sets the flag, an interrogation is answered.
    /// @param code The control.
    /// @param context The lifecycle.
    /// @return The result the manager reads.
    static DWORD WINAPI control(DWORD code, DWORD, LPVOID, LPVOID context)
    {
        auto& self = *static_cast<ScmLifecycle*>(context);
        const std::scoped_lock lock(self.mutex_);
        if (code == SERVICE_CONTROL_STOP || code == SERVICE_CONTROL_SHUTDOWN) {
            self.stop_.store(true, std::memory_order_relaxed);
            static_cast<void>(self.status(SERVICE_STOP_PENDING, 0));
            return NO_ERROR;
        }
        if (code == SERVICE_CONTROL_INTERROGATE) {
            static_cast<void>(SetServiceStatus(self.handle_, &self.current_));
            return NO_ERROR;
        }
        return ERROR_CALL_NOT_IMPLEMENTED;
    }

    /// @brief Tells the manager the state of the service.
    /// @param state The state.
    /// @param outcome The exit status of the host; zero for none.
    /// @return `true` if the manager took it; otherwise, `false`.
    [[nodiscard]] bool status(DWORD state, int outcome)
    {
        current_ = {};
        current_.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
        current_.dwCurrentState = state;
        current_.dwControlsAccepted = state == SERVICE_RUNNING ? SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN : 0;
        current_.dwWin32ExitCode = outcome == 0 ? NO_ERROR : ERROR_SERVICE_SPECIFIC_ERROR;
        current_.dwServiceSpecificExitCode = static_cast<DWORD>(outcome);
        current_.dwWaitHint = state == SERVICE_START_PENDING ? start_hint_ms : (state == SERVICE_STOP_PENDING ? stop_hint_ms : 0);
        current_.dwCheckPoint = current_.dwWaitHint == 0 ? 0 : 1;
        return SetServiceStatus(handle_, &current_) != FALSE;
    }

    /// @brief Set by the signal handlers.
    const std::atomic_bool& signal_;
    /// @brief Set when the manager asks to stop.
    std::atomic_bool stop_ = false;
    /// @brief The handle the state is told through.
    SERVICE_STATUS_HANDLE handle_ = nullptr;
    /// @brief The state last told.
    SERVICE_STATUS current_{};
    /// @brief Serializes the controls and the states.
    std::mutex mutex_;
};

/// @brief What the entry of the service needs and what it brings back.
struct ServiceDispatch final {
    /// @brief Set by the signal handlers.
    const std::atomic_bool& signal;
    /// @brief The host body.
    const PlatformService::RunHost& run;
    /// @brief The exit status of the host or the refusal.
    std::expected<int, std::string> outcome = 1;
};

/// @brief The dispatch of the service in progress; the manager supplies no context to its entry.
ServiceDispatch* active_dispatch = nullptr;

/// @brief The entry of the service: registers with the manager and runs the host.
void WINAPI service_main(DWORD, LPWSTR*)
{
    auto& dispatch = *active_dispatch;
    ScmLifecycle lifecycle(dispatch.signal);
    if (!lifecycle.register_handler()) {
        dispatch.outcome = std::unexpected(manager_error("SCM handler registration", GetLastError()));
        return;
    }
    const StopDeadline deadline([&lifecycle] { return lifecycle.stop_requested(); }, [&lifecycle] { lifecycle.finish(0); std::_Exit(0); });
    try {
        const int outcome = dispatch.run(lifecycle);
        lifecycle.finish(outcome);
        dispatch.outcome = outcome;
    } catch (...) {
        lifecycle.finish(1);
        dispatch.outcome = std::unexpected("SCM host failed: " + application::HandledException().text());
    }
}

} // namespace

std::expected<std::filesystem::path, std::string> PlatformService::executable_path() const
{
    std::wstring path(32768, L'\0');
    const DWORD size = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (size == 0 || size >= path.size()) {
        return std::unexpected("cannot resolve executable path for service registration");
    }
    path.resize(size);
    return std::filesystem::path(path);
}

std::expected<void, std::string> PlatformService::install(const ServiceDefinition& definition, ServiceScope scope) const
{
    if (scope == ServiceScope::user) {
        return std::unexpected("--user service installation is only supported by systemd");
    }
    const ServiceHandle manager(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CREATE_SERVICE));
    if (!manager) {
        return std::unexpected(manager_error("SCM installation", GetLastError()));
    }
    const auto command = definition.windows_command();
    const ServiceHandle service(CreateServiceW(manager.get(), service_name, L"Quven tuner", SERVICE_QUERY_STATUS,
        SERVICE_WIN32_OWN_PROCESS, SERVICE_AUTO_START, SERVICE_ERROR_NORMAL, command.c_str(), nullptr, nullptr, nullptr,
        L"NT AUTHORITY\\LocalService", nullptr));
    if (!service) {
        return std::unexpected(manager_error("SCM installation", GetLastError()));
    }
    return {};
}

std::expected<void, std::string> PlatformService::validate_environment(const ServiceDefinition&, ServiceScope) const
{
    return {};
}

std::expected<void, std::string> PlatformService::remove(ServiceScope scope) const
{
    if (scope == ServiceScope::user) {
        return std::unexpected("--user service removal is only supported by systemd");
    }
    const ServiceHandle manager(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT));
    if (!manager) {
        return std::unexpected(manager_error("SCM removal", GetLastError()));
    }
    const ServiceHandle service(OpenServiceW(manager.get(), service_name, SERVICE_STOP | SERVICE_QUERY_STATUS | DELETE));
    if (!service) {
        return std::unexpected(manager_error("SCM removal", GetLastError()));
    }
    SERVICE_STATUS status{};
    if (!QueryServiceStatus(service.get(), &status)) {
        return std::unexpected(manager_error("SCM service status", GetLastError()));
    }
    if (status.dwCurrentState != SERVICE_STOPPED && status.dwCurrentState != SERVICE_STOP_PENDING
        && !ControlService(service.get(), SERVICE_CONTROL_STOP, &status) && GetLastError() != ERROR_SERVICE_NOT_ACTIVE) {
        return std::unexpected(manager_error("SCM stop before removal", GetLastError()));
    }
    const auto deadline = std::chrono::steady_clock::now() + removal_wait;
    while (status.dwCurrentState != SERVICE_STOPPED) {
        if (std::chrono::steady_clock::now() >= deadline) {
            return std::unexpected("SCM service did not stop within five seconds");
        }
        std::this_thread::sleep_for(removal_poll);
        if (!QueryServiceStatus(service.get(), &status)) {
            return std::unexpected(manager_error("SCM service status", GetLastError()));
        }
    }
    if (!DeleteService(service.get())) {
        return std::unexpected(manager_error("SCM removal", GetLastError()));
    }
    return {};
}

std::expected<int, std::string> PlatformService::run(const std::atomic_bool& stop, const RunHost& run_host) const
{
    ServiceDispatch dispatch{stop, run_host};
    active_dispatch = &dispatch;
    SERVICE_TABLE_ENTRYW table[]{{const_cast<LPWSTR>(service_name), &service_main}, {nullptr, nullptr}};
    const BOOL started = StartServiceCtrlDispatcherW(table);
    const DWORD code = GetLastError();
    active_dispatch = nullptr;
    if (!started) {
        return std::unexpected(manager_error("SCM dispatcher", code));
    }
    return dispatch.outcome;
}

} // namespace qvn::host
