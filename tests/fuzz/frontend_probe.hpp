#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>

#include "delivery/delivery_frontend.hpp"

namespace qvn::delivery::testing {

/// @brief Runs the actual configured route handlers without opening any network socket.
class FrontendProbe final {
public:
    /// @brief Mounts the routes of a frontend on the probe server.
    /// @param frontend The frontend.
    explicit FrontendProbe(HttpDeliveryFrontend& frontend) { frontend.configure(server_); }

    /// @brief Runs one request through the configured routes.
    /// @param request The bytes of the request.
    /// @return What the server wrote, up to the limit of the stream.
    std::string exercise(std::span<const std::uint8_t> request)
    {
        MemoryStream stream(request);
        server_.exercise(stream);
        return stream.output();
    }

private:
    /// @brief A stream that reads a request from memory and keeps what is written, up to a limit.
    class MemoryStream final : public httplib::Stream {
    public:
        /// @brief Makes a stream.
        /// @param input The bytes of the request.
        explicit MemoryStream(std::span<const std::uint8_t> input) : input_(input) {}

        /// @inheritdoc
        bool is_readable() const override { return !input_.empty(); }
        /// @inheritdoc
        bool wait_readable() const override { return is_readable(); }
        /// @inheritdoc
        bool wait_writable() const override { return written_ < output_limit; }
        /// @inheritdoc
        ssize_t read(char* destination, std::size_t count) override
        {
            const auto taken = std::min(input_.size(), count);
            if (taken != 0) {
                std::memcpy(destination, input_.data(), taken);
                input_ = input_.subspan(taken);
            }
            return static_cast<ssize_t>(taken);
        }
        /// @inheritdoc
        ssize_t write(const char* source, std::size_t count) override
        {
            if (count > output_limit - written_) {
                written_ = output_limit;
                return -1;
            }
            written_ += count;
            output_.append(source, count);
            return static_cast<ssize_t>(count);
        }
        /// @brief Gets what was written.
        /// @return The bytes.
        [[nodiscard]] const std::string& output() const noexcept { return output_; }
        /// @inheritdoc
        void get_remote_ip_and_port(std::string& ip, int& port) const override { ip = "127.0.0.1"; port = 1; }
        /// @inheritdoc
        void get_local_ip_and_port(std::string& ip, int& port) const override { ip = "127.0.0.1"; port = 2; }
        /// @inheritdoc
        socket_t socket() const override { return INVALID_SOCKET; }
        /// @inheritdoc
        time_t duration() const override { return 0; }

    private:
        /// @brief The most the stream keeps.
        static constexpr std::size_t output_limit = 32 * 1024;
        /// @brief What is left to read.
        std::span<const std::uint8_t> input_;
        /// @brief How many bytes were written.
        std::size_t written_ = 0;
        /// @brief What was written.
        std::string output_;
    };

    /// @brief A server that handles a request read from a stream.
    class ProbeServer final : public httplib::Server {
    public:
        /// @brief Handles the request of a stream.
        /// @param stream The stream.
        void exercise(httplib::Stream& stream)
        {
            bool closed = false;
            static_cast<void>(process_request(stream, "127.0.0.1", 1, "127.0.0.1", 2, true, closed,
                [](httplib::Request&) {}, nullptr));
        }
    };

    /// @brief The server the routes are mounted on.
    ProbeServer server_;
};

} // namespace qvn::delivery::testing
