#pragma once

#include <string>
#include <string_view>

#include <httplib.h>

namespace qvn::delivery {

/// @brief Writes the answers every route group of the native interface gives: a JSON document or a refusal.
class JsonReply final {
public:
    /// @brief The content type of every document.
    static constexpr const char* content_type = "application/json";

    /// @brief Makes the writer of one response.
    /// @param response The response to fill; it outlives this object.
    explicit JsonReply(httplib::Response& response) noexcept : response_(response) {}

    /// @brief Sets the body of the response, whose status is left as it was.
    /// @param body The JSON text.
    void document(std::string body) const;

    /// @brief Refuses the request with the document `{"code":"<code>"}`.
    /// @param status The HTTP status.
    /// @param code The stable code of the refusal; it is written as a JSON string.
    void refuse(int status, std::string_view code) const;

    /// @brief Asks every cache not to keep the response.
    void uncached() const;

private:
    /// @brief The response filled.
    httplib::Response& response_;
};

} // namespace qvn::delivery
