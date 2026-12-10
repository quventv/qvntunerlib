#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include <httplib.h>

namespace qvn::delivery {

/// @brief Holds the secret a request that changes the device carries.
class BearerToken final {
public:
    /// @brief Makes the token of a host.
    /// @param secret The secret; empty when the host configured none.
    explicit BearerToken(std::string secret) noexcept : secret_(std::move(secret)) {}

    /// @brief Determines whether the host configured a secret.
    /// @return `true` if a secret is set; otherwise, `false`.
    [[nodiscard]] bool configured() const noexcept { return !secret_.empty(); }

    /// @brief Determines whether a request carries the secret in one `Authorization: Bearer` header.
    /// @param request The request.
    /// @return `true` if it does; `false` for any other header, and always when no secret is set.
    /// @details Every character is compared, so the time taken does not tell how many matched.
    [[nodiscard]] bool carried_by(const httplib::Request& request) const
    {
        constexpr std::string_view scheme = "Bearer ";
        if (request.get_header_value_count("Authorization") != 1) { return false; }
        const std::string sent = request.get_header_value("Authorization");
        if (secret_.empty() || sent.size() != scheme.size() + secret_.size() || !sent.starts_with(scheme)) { return false; }
        unsigned difference = 0;
        for (std::size_t at = 0; at < secret_.size(); ++at) {
            difference |= static_cast<unsigned>(sent[scheme.size() + at] ^ secret_[at]);
        }
        return difference == 0;
    }

private:
    std::string secret_;
};

/// @brief Serves the routes of one area of the native interface.
/// @details A group is mounted once, before the frontend starts, and outlives it; its handlers run on the
/// worker threads of the frontend.
class RouteGroup {
public:
    virtual ~RouteGroup() = default;

    /// @brief Mounts the routes of the group.
    /// @param server The server of the native interface; every path starts with `/api/v1`.
    /// @param token The secret a route that changes the device asks for.
    virtual void mount(httplib::Server& server, const BearerToken& token) = 0;

    /// @brief Gets the name a request of the group is logged by.
    /// @param request The request.
    /// @return A fixed route name without its arguments, or nothing when the request is not of this group.
    [[nodiscard]] virtual std::optional<std::string_view> log_route(const httplib::Request& request) const = 0;

protected:
    RouteGroup() = default;
    RouteGroup(const RouteGroup&) = default;
    RouteGroup& operator=(const RouteGroup&) = default;
};

} // namespace qvn::delivery
