#include "host/service_management.hpp"
#include "host/stop_deadline.hpp"

#include "application/handled_exception.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <fstream>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#if defined(__linux__)
#include <cerrno>
#include <csignal>
#include <cstddef>
#include <cstring>
#include <fcntl.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace qvn::host {
#if defined(__linux__)
namespace {

/// @brief The name of the unit.
constexpr std::string_view service_name = "qvntuner.service";
/// @brief The first line of a unit this program wrote.
constexpr std::string_view marker = "# qvntuner managed service";
/// @brief The longest the service manager may take to answer.
constexpr std::chrono::seconds manager_wait{20};
/// @brief The pause between two looks at the manager.
constexpr std::chrono::milliseconds manager_poll{100};
/// @brief The permissions of a unit file, readable by every user.
constexpr mode_t unit_mode = 0644;

/// @brief Finds where the unit file of the service lives.
/// @param scope The scope the service is registered in.
/// @return The path under the system folder, or under the user's configuration folder; the refusal when the scope cannot be served.
[[nodiscard]] std::expected<std::filesystem::path, std::string> unit_path(ServiceScope scope)
{
    if (scope == ServiceScope::system) {
        if (geteuid() != 0) {
            return std::unexpected("systemd system service registration requires root or --user");
        }
        return std::filesystem::path("/etc/systemd/system") / service_name;
    }
    const char* const configured = std::getenv("XDG_CONFIG_HOME");
    const char* const home = std::getenv("HOME");
    std::filesystem::path root;
    if (configured && std::filesystem::path(configured).is_absolute()) {
        root = configured;
    } else if (home && std::filesystem::path(home).is_absolute()) {
        root = std::filesystem::path(home) / ".config";
    } else {
        return std::unexpected("systemd --user requires an absolute HOME or XDG_CONFIG_HOME");
    }
    return root / "systemd/user" / service_name;
}

/// @brief Finds the service manager's command among the folders a system installs it in; the search path is never read.
/// @return The absolute path, or nothing when the system has none.
[[nodiscard]] std::optional<std::string_view> systemctl_path()
{
    constexpr std::array<std::string_view, 4> locations{"/usr/bin/systemctl", "/bin/systemctl", "/usr/sbin/systemctl", "/sbin/systemctl"};
    const auto found = std::ranges::find_if(locations, [](std::string_view candidate) { return access(std::string(candidate).c_str(), X_OK) == 0; });
    return found == locations.end() ? std::nullopt : std::optional<std::string_view>(*found);
}

/// @brief Writes every byte, going on after an interrupted or partial write.
/// @param file The open file.
/// @param bytes The bytes.
/// @return `true` if all were written.
[[nodiscard]] bool write_all(int file, std::string_view bytes) noexcept
{
    while (!bytes.empty()) {
        const auto written = write(file, bytes.data(), bytes.size());
        if (written < 0 && errno == EINTR) { continue; }
        if (written <= 0) { return false; }
        bytes.remove_prefix(static_cast<std::size_t>(written));
    }
    return true;
}

/// @brief Runs the service manager's command and waits for it, at most `manager_wait`.
/// @param scope The scope the command acts on; `--user` is added for the user scope.
/// @param options The command and its arguments, which must not be empty.
/// @return Nothing when the command exited with zero; otherwise the refusal. A command that outlives the wait is killed.
[[nodiscard]] std::expected<void, std::string> manager(ServiceScope scope, std::span<const std::string_view> options)
{
    const auto command = systemctl_path();
    if (!command) {
        return std::unexpected("systemctl was not found; systemd is required");
    }
    std::vector<std::string> arguments{std::string(*command)};
    if (scope == ServiceScope::user) {
        arguments.emplace_back("--user");
    }
    for (const auto option : options) {
        arguments.emplace_back(option);
    }
    std::vector<char*> argv;
    for (auto& argument : arguments) {
        argv.push_back(argument.data());
    }
    argv.push_back(nullptr);
    pid_t process{};
    const int spawned = posix_spawn(&process, argv.front(), nullptr, nullptr, argv.data(), environ);
    if (spawned != 0) {
        return std::unexpected("systemctl could not start: " + std::string(std::strerror(spawned)));
    }
    const auto deadline = std::chrono::steady_clock::now() + manager_wait;
    int status{};
    while (true) {
        const pid_t waited = waitpid(process, &status, WNOHANG);
        if (waited == process) {
            if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
                return {};
            }
            return std::unexpected("systemctl " + arguments[scope == ServiceScope::user ? 2 : 1] + " failed");
        }
        if (waited < 0 && errno != EINTR) {
            return std::unexpected("systemctl wait failed");
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            static_cast<void>(kill(process, SIGKILL));
            while (waitpid(process, &status, 0) < 0 && errno == EINTR) {}
            return std::unexpected("systemctl timed out");
        }
        std::this_thread::sleep_for(manager_poll);
    }
}

/// @brief Publishes readiness and observes manager stop requests through process signals.
class SystemdLifecycle final : public application::HostLifecycle {
public:
    /// @brief Makes the lifecycle of a host the service manager started.
    /// @param stop Set when a stop is requested; it must outlive the lifecycle.
    /// @param address The notification socket the manager named: an absolute path, or `@` and an abstract name.
    SystemdLifecycle(const std::atomic_bool& stop, std::string address) : stop_(stop), address_(std::move(address)) {}

    /// @brief Tells the manager the host is stopping, when it had announced itself ready.
    ~SystemdLifecycle() override
    {
        if (ready_) {
            static_cast<void>(notify("STOPPING=1"));
        }
    }

    /// @inheritdoc
    void ready(const application::ReadyNotice&) override
    {
        if (!stop_requested()) {
            if (!notify("READY=1")) {
                throw std::runtime_error("systemd refused ready notification");
            }
            ready_ = true;
        }
    }

    /// @inheritdoc
    [[nodiscard]] bool stop_requested() const override { return stop_.load(std::memory_order_relaxed); }

private:
    /// @brief Sends one state line to the notification socket of the manager.
    /// @param message The state line, such as `READY=1`.
    /// @return `true` when the whole datagram was sent; `false` when the address is not usable or the send failed.
    [[nodiscard]] bool notify(std::string_view message) const
    {
        sockaddr_un target{};
        target.sun_family = AF_UNIX;
        if (address_.empty() || address_.size() >= sizeof(target.sun_path) || (address_.front() != '/' && address_.front() != '@')) {
            return false;
        }
        std::memcpy(target.sun_path, address_.data(), address_.size());
        const bool abstract = address_.front() == '@';
        if (abstract) {
            target.sun_path[0] = '\0';
        }
        const auto size = static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + address_.size() + (abstract ? 0 : 1));
        const int socket_fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
        if (socket_fd < 0) {
            return false;
        }
        const auto sent = sendto(socket_fd, message.data(), message.size(), MSG_NOSIGNAL, reinterpret_cast<const sockaddr*>(&target), size);
        close(socket_fd);
        return sent == static_cast<ssize_t>(message.size());
    }

    /// @brief Set when a stop is requested.
    const std::atomic_bool& stop_;
    /// @brief The notification socket the manager named.
    std::string address_;
    /// @brief Whether the host announced itself ready.
    bool ready_ = false;
};

/// @brief Creates the unit file, refusing to follow a link or to replace a file.
/// @param path The path of the unit.
/// @param unit The contents.
/// @return Nothing, or the refusal; a file that could not be written completely is removed.
[[nodiscard]] std::expected<void, std::string> write_unit(const std::filesystem::path& path, const std::string& unit)
{
    const int file = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, unit_mode);
    if (file < 0) { return std::unexpected("systemd unit creation refused: " + std::string(std::strerror(errno))); }
    const bool complete = write_all(file, unit) && fsync(file) == 0;
    const bool closed = close(file) == 0;
    if (!complete || !closed) {
        static_cast<void>(unlink(path.c_str()));
        return std::unexpected("systemd unit could not be written");
    }
    return {};
}

/// @brief Registers a written unit with the manager and, when that fails, takes the registration back.
/// @param path The path of the unit.
/// @param scope The manager.
/// @return Nothing, or the refusal; one that could not be taken back in full says so.
[[nodiscard]] std::expected<void, std::string> enable_unit(const std::filesystem::path& path, ServiceScope scope)
{
    const std::string_view reload[]{"daemon-reload"};
    const std::string_view enable[]{"enable", service_name};
    if (auto loaded = manager(scope, reload); !loaded) {
        static_cast<void>(unlink(path.c_str()));
        return loaded;
    }
    auto enabled = manager(scope, enable);
    if (enabled) { return {}; }
    const std::string_view disable[]{"disable", service_name};
    const auto disabled = manager(scope, disable);
    const bool removed = unlink(path.c_str()) == 0;
    const auto reloaded = manager(scope, reload);
    if (!disabled || !removed || !reloaded) { return std::unexpected(enabled.error() + "; registration rollback incomplete"); }
    return enabled;
}

} // namespace
#endif

std::expected<std::filesystem::path, std::string> PlatformService::executable_path() const
{
#if defined(__linux__)
    std::error_code error;
    const auto path = std::filesystem::canonical("/proc/self/exe", error);
    if (error) {
        return std::unexpected("cannot resolve executable path for service registration");
    }
    return path;
#else
    return std::unexpected("service registration is unsupported on macOS");
#endif
}

std::expected<void, std::string> PlatformService::install([[maybe_unused]] const ServiceDefinition& definition, [[maybe_unused]] ServiceScope scope) const
{
#if defined(__linux__)
    const auto path = unit_path(scope);
    if (!path) {
        return std::unexpected(path.error());
    }
    if (const auto privacy = validate_environment(definition, scope); !privacy) {
        return privacy;
    }
    std::error_code error;
    if (scope == ServiceScope::user) {
        std::filesystem::create_directories(path->parent_path(), error);
        if (error) {
            return std::unexpected("systemd user unit directory cannot be created: " + error.message());
        }
    }
    const auto unit = definition.systemd_unit(scope);
    if (const auto written = write_unit(*path, unit); !written) {
        return written;
    }
    return enable_unit(*path, scope);
#else
    return std::unexpected("service installation is unsupported on macOS; use console or child mode");
#endif
}

std::expected<void, std::string> PlatformService::validate_environment([[maybe_unused]] const ServiceDefinition& definition, [[maybe_unused]] ServiceScope scope) const
{
#if defined(__linux__)
    struct stat info{};
    if (lstat(definition.environment_file().c_str(), &info) != 0) {
        if (errno == ENOENT) { return {}; }
        return std::unexpected("systemd EnvironmentFile could not be inspected");
    }
    const uid_t owner = scope == ServiceScope::user ? geteuid() : 0;
    if (!S_ISREG(info.st_mode) || info.st_uid != owner || (info.st_mode & (S_IRWXG | S_IRWXO)) != 0) {
        return std::unexpected("systemd EnvironmentFile must be an owner-only regular file (no group or world permissions)");
    }
    return {};
#else
    return std::unexpected("systemd EnvironmentFile is unsupported on macOS");
#endif
}

std::expected<void, std::string> PlatformService::remove([[maybe_unused]] ServiceScope scope) const
{
#if defined(__linux__)
    const auto path = unit_path(scope);
    if (!path) {
        return std::unexpected(path.error());
    }
    struct stat info{};
    if (lstat(path->c_str(), &info) != 0 || !S_ISREG(info.st_mode)) {
        return std::unexpected("systemd unit is not a regular qvntuner service file");
    }
    std::ifstream input(*path);
    std::string first;
    std::getline(input, first);
    if (first != marker) {
        return std::unexpected("systemd unit is not managed by qvntuner");
    }
    const std::string_view disable[]{"disable", "--now", service_name};
    if (auto disabled = manager(scope, disable); !disabled) {
        return disabled;
    }
    if (unlink(path->c_str()) != 0) {
        return std::unexpected("systemd unit could not be removed");
    }
    const std::string_view reload[]{"daemon-reload"};
    return manager(scope, reload);
#else
    return std::unexpected("service removal is unsupported on macOS; use console or child mode");
#endif
}

std::expected<int, std::string> PlatformService::run([[maybe_unused]] const std::atomic_bool& stop, [[maybe_unused]] const RunHost& run_host) const
{
#if defined(__linux__)
    const char* const address = std::getenv("NOTIFY_SOCKET");
    if (!address || *address == '\0') {
        return std::unexpected("--service requires a systemd notification socket");
    }
    SystemdLifecycle lifecycle(stop, address);
    const StopDeadline deadline([&lifecycle] { return lifecycle.stop_requested(); }, [] { std::_Exit(0); });
    try {
        return run_host(lifecycle);
    } catch (...) {
        return std::unexpected("systemd host failed: " + application::HandledException().text());
    }
#else
    return std::unexpected("service mode is unsupported on macOS; use console or child mode");
#endif
}

} // namespace qvn::host
