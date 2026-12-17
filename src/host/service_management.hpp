#pragma once

#include <atomic>
#include <expected>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "application/host_lifecycle.hpp"

namespace qvn::host {

/// @brief The action requested of the service manager.
enum class ServiceAction {
    /// @brief Start the ordinary console or child host.
    none,
    /// @brief Run under the service manager.
    run,
    /// @brief Register the service.
    install,
    /// @brief Unregister the service.
    remove,
};

/// @brief Names the systemd manager a service belongs to.
enum class ServiceScope {
    /// @brief The manager of the machine, which needs the privileges of the system.
    system,
    /// @brief The manager of one user, which is started from that user's own folders.
    user,
};

/// @brief Names a service action and its registration inputs.
struct ServiceCommand {
    /// @brief Requested management operation.
    ServiceAction action = ServiceAction::none;
    /// @brief The systemd manager the requested registration belongs to.
    ServiceScope scope = ServiceScope::system;
    /// @brief The absolute configuration file for registration.
    std::filesystem::path configuration;
    /// @brief Optional assertion of the data directory specified by the configuration.
    std::filesystem::path data;
    /// @brief The arguments left for the host option reader.
    std::vector<std::string_view> host_arguments;
};

/// @brief Separates service management from ordinary host arguments.
class ServiceCommandReader final {
public:
    /// @brief Reads the mutually exclusive service action and its arguments.
    /// @param arguments The arguments following the program name.
    /// @return The action or a named refusal.
    [[nodiscard]] std::expected<ServiceCommand, std::string> read(std::span<const std::string_view> arguments) const;
};

/// @brief Represents the executable and configuration a manager starts.
class ServiceDefinition final {
public:
    /// @brief Creates a definition for an absolute executable and configuration path.
    /// @param executable The executable to start.
    /// @param configuration The configuration it reads.
    /// @return The definition or a named path refusal.
    [[nodiscard]] static std::expected<ServiceDefinition, std::string> make(
        std::filesystem::path executable, std::filesystem::path configuration);

    /// @brief Gets the SCM binary path with Windows argument escaping.
    /// @return The binary path, including --service and --config.
    [[nodiscard]] std::wstring windows_command() const;

    /// @brief Gets the systemd unit definition without embedding credentials.
    /// @param scope The manager the unit belongs to.
    /// @return The unit contents.
    [[nodiscard]] std::string systemd_unit(ServiceScope scope) const;

    /// @brief Gets the optional environment file beside the configuration.
    /// @return Configuration path with the suffix .env.
    [[nodiscard]] std::filesystem::path environment_file() const;

private:
    /// @brief Holds paths already checked.
    /// @param executable The executable to start.
    /// @param configuration The configuration it reads.
    ServiceDefinition(std::filesystem::path executable, std::filesystem::path configuration);

    /// @brief The executable to start.
    std::filesystem::path executable_;
    /// @brief The configuration it reads.
    std::filesystem::path configuration_;
};

/// @brief Registers or runs the platform service using the host's lifecycle port.
class PlatformService final {
public:
    /// @brief Runs the host against the service manager's lifetime.
    using RunHost = std::function<int(application::HostLifecycle&)>;

    /// @brief Resolves the running executable independently of argv[0] and PATH.
    /// @return Absolute executable path or a named refusal.
    [[nodiscard]] std::expected<std::filesystem::path, std::string> executable_path() const;

    /// @brief Checks that an existing systemd environment file is owner-only.
    /// @param definition The service whose optional credentials file is inspected.
    /// @param scope The manager the service belongs to.
    /// @return Success when absent or private, otherwise a named refusal.
    [[nodiscard]] std::expected<void, std::string> validate_environment(const ServiceDefinition& definition, ServiceScope scope) const;

    /// @brief Installs a service without starting it.
    /// @param definition What the manager will run.
    /// @param scope The manager to install the unit in.
    /// @return Success or a named refusal.
    [[nodiscard]] std::expected<void, std::string> install(const ServiceDefinition& definition, ServiceScope scope) const;

    /// @brief Removes a service registration, preserving configuration and data.
    /// @param scope The manager to remove the unit from.
    /// @return Success or a named refusal.
    [[nodiscard]] std::expected<void, std::string> remove(ServiceScope scope) const;

    /// @brief Runs the configured host under the platform service manager.
    /// @param stop The process signal flag.
    /// @param run The host body.
    /// @return The host exit status or a manager refusal.
    [[nodiscard]] std::expected<int, std::string> run(const std::atomic_bool& stop, const RunHost& run) const;
};

} // namespace qvn::host
