#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include <httplib.h>

#include "delivery/json_reply.hpp"

namespace qvn::delivery {

/// @brief Holds the secret a request that changes the device carries.
class BearerToken final {
public:
    /// @brief Makes the token of a host.
    /// @param secret The secret; empty when the host configured none.
    explicit BearerToken(std::string secret) noexcept : secret_(std::move(secret)) {}

    /// @brief The fewest characters a secret may have.
    static constexpr std::size_t shortest_secret = 16;

    /// @brief Determines whether the secret may be used.
    /// @return `true` if no secret is set, which refuses every request that needs one, or if it has at least `shortest_secret` characters.
    [[nodiscard]] bool acceptable() const noexcept { return secret_.empty() || secret_.size() >= shortest_secret; }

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
    /// @brief The secret.
    std::string secret_;
};

/// @brief Admits the requests that carry the secret and refuses the others, the same way for every group that changes the device.
class TokenGate final {
public:
    /// @brief Makes the gate of a token.
    /// @param token The token; it outlives the gate.
    explicit TokenGate(const BearerToken& token) noexcept : token_(token) {}

    /// @brief Tells whether a request may change the device, and refuses it when it may not.
    /// @param request The request.
    /// @param response The response; it holds the refusal when the request is not admitted.
    /// @param disabled The code a refusal names when the host set no secret, which answers 403.
    /// @return `true` if the request carries the secret; `false` after writing 403 for a host with no secret, or 401
    /// `token.invalid` for a request that does not carry it. A refusal is not cached.
    [[nodiscard]] bool admits(const httplib::Request& request, httplib::Response& response, std::string_view disabled) const
    {
        if (token_.carried_by(request)) { return true; }
        const JsonReply reply(response);
        reply.uncached();
        if (token_.configured()) {
            reply.refuse(httplib::StatusCode::Unauthorized_401, "token.invalid");
        } else {
            reply.refuse(httplib::StatusCode::Forbidden_403, disabled);
        }
        return false;
    }

private:
    /// @brief The token checked.
    const BearerToken& token_;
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

    /// @brief Gets the largest body a request may carry when the group accepts more than the server does.
    /// @param request The request.
    /// @return The limit, or nothing when the group leaves the request to the limit of the server.
    [[nodiscard]] virtual std::optional<std::size_t> body_limit(const httplib::Request& request) const
    {
        static_cast<void>(request);
        return std::nullopt;
    }

    /// @brief Writes the refusal of a body over the limit the group states, in the words of the group.
    /// @param response The response.
    virtual void refuse_oversized(httplib::Response& response) const
    {
        JsonReply(response).refuse(httplib::StatusCode::PayloadTooLarge_413, "request.too_large");
    }

protected:
    /// @brief Only a derived class makes a group.
    RouteGroup() = default;
    RouteGroup(const RouteGroup&) = default;
    RouteGroup& operator=(const RouteGroup&) = default;
};

} // namespace qvn::delivery
