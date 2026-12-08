#pragma once

#include <atomic>
#include <mutex>
#include <stdexcept>
#include <spdlog/sinks/base_sink.h>

namespace qvn::testing {

/// @brief Forces a logger failure and records its attempted delivery.
class RejectingLogSink final : public spdlog::sinks::base_sink<std::mutex> {
public:
    [[nodiscard]] unsigned attempts() const noexcept { return attempts_.load(); }
private:
    void sink_it_(const spdlog::details::log_msg&) override
    {
        ++attempts_;
        throw std::runtime_error("Diagnostic fixture unavailable");
    }
    void flush_() override {}
    std::atomic<unsigned> attempts_{0};
};

} // namespace qvn::testing
