#include "host/repeat_log_sink.hpp"
#include "application/utf8_scalar.hpp"

#include <algorithm>
#include <format>
#include <exception>
#include <limits>
#include <stdexcept>
#include <utility>

#include <spdlog/formatter.h>

namespace qvn::host {

std::optional<std::uint64_t> RepeatGate::consume(Window& state, Clock::time_point now) const
{
    std::uint64_t suppressed = 0;
    if (state.admitted == 0 || (state.start <= Clock::time_point::max() - window && now >= state.start + window)) {
        suppressed = state.suppressed;
        state.start = now;
        state.admitted = 0;
        state.suppressed = 0;
    }
    if (state.admitted >= limit) {
        if (state.suppressed < std::numeric_limits<std::uint64_t>::max()) { ++state.suppressed; }
        return std::nullopt;
    }
    ++state.admitted;
    return suppressed;
}

std::optional<std::uint64_t> RepeatGate::allow(const spdlog::details::log_msg& message, Clock::time_point now)
{
    const auto& source = message.source;
    const bool located = !source.empty() && source.filename != nullptr;
    Site site{located ? std::string(source.filename) : std::string(message.logger_name.data(), message.logger_name.size()),
        located ? source.line : 0, message.level};
    const auto found = sites_.find(site);
    if (found != sites_.end()) { return consume(found->second, now); }
    if (sites_.size() >= maximum_sites) { return consume(overflow_, now); }
    return consume(sites_.try_emplace(std::move(site)).first->second, now);
}

RepeatLogSink::RepeatLogSink(std::vector<spdlog::sink_ptr> outputs, Now now) : outputs_(std::move(outputs)), now_(std::move(now))
{
    if (!now_ || outputs_.empty() || std::ranges::any_of(outputs_, [](const auto& output) { return !output; })) {
        throw std::invalid_argument("The repeat cap requires output sinks and a clock");
    }
}

void RepeatLogSink::sink_it_(const spdlog::details::log_msg& message)
{
    const auto admitted = gate_.allow(message, now_());
    if (!admitted) { return; }
    const std::string suffix = *admitted == 0 ? std::string() : std::format(" ({} similar suppressed)", *admitted);
    const auto budget = maximum_payload_bytes - suffix.size();
    const std::string_view payload(message.payload.data(), message.payload.size());
    std::string bounded;
    bounded.reserve(std::min(payload.size(), budget));
    for (std::size_t at = 0; at < payload.size() && bounded.size() < budget;) {
        const auto byte = static_cast<unsigned char>(payload[at]);
        if (byte < 0x80) {
            bounded += byte < 0x20 || byte == 0x7f ? ' ' : payload[at];
            ++at;
            continue;
        }
        const application::Utf8Scalar scalar(payload.substr(at));
        const auto size = scalar.length == 0 ? std::size_t{3} : scalar.length;
        if (size > budget - bounded.size()) { break; }
        if (scalar.length == 0) { bounded += "\xEF\xBF\xBD"; ++at; }
        else { bounded.append(payload.substr(at, scalar.length)); at += scalar.length; }
    }
    bounded += suffix;
    auto forwarded = message;
    forwarded.payload = spdlog::string_view_t(bounded.data(), bounded.size());
    std::exception_ptr failure;
    for (const auto& output : outputs_) {
        try {
            if (output->should_log(forwarded.level)) { output->log(forwarded); }
        } catch (...) { if (!failure) { failure = std::current_exception(); } }
    }
    if (failure) { std::rethrow_exception(failure); }
}

void RepeatLogSink::flush_()
{
    std::exception_ptr failure;
    for (const auto& output : outputs_) {
        try { output->flush(); }
        catch (...) { if (!failure) { failure = std::current_exception(); } }
    }
    if (failure) { std::rethrow_exception(failure); }
}

void RepeatLogSink::set_pattern_(const std::string& pattern)
{
    for (const auto& output : outputs_) { output->set_pattern(pattern); }
}

void RepeatLogSink::set_formatter_(std::unique_ptr<spdlog::formatter> formatter)
{
    for (const auto& output : outputs_) { output->set_formatter(formatter->clone()); }
}

} // namespace qvn::host
