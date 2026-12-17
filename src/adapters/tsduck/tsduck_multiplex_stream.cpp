#include "adapters/tsduck/tsduck_multiplex_stream.hpp"

#include "adapters/tsduck/tsduck_event_reader.hpp"

#include <future>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "adapters/tsduck/tsduck_session.hpp"
#include "application/handled_exception.hpp"
#include "application/reception_watch.hpp"
#include "tsAbortInterface.h"
#include "tsTSPacket.h"
#include "tsTuner.h"

namespace qvn::adapters {

namespace {

using application::TunerError;

constexpr std::size_t packets_per_read = 512;
constexpr std::chrono::seconds signal_interval{1};

/// @brief Adapts a stop token to the TSDuck receive abort role.
class StopRequested final : public ts::AbortInterface {
public:
    explicit StopRequested(std::stop_token token) : token_(std::move(token)) {}

    /// @inheritdoc
    bool aborting() const override { return token_.stop_requested(); }

private:
    std::stop_token token_;
};

} // namespace

TsduckMultiplexStream::TsduckMultiplexStream(std::string device, std::chrono::milliseconds lock_wait, application::PacketFanOut& packets,
    const application::ReceptionParts& parts, std::size_t tuner, std::shared_ptr<const TsduckPlatform> platform,
    std::shared_ptr<application::StreamDiagnostic> diagnostic)
    : TsduckMultiplexStream(std::move(device), lock_wait, stream_output(packets, parts, tuner, std::move(diagnostic)), platform)
{
}

TsduckMultiplexStream::TsduckMultiplexStream(std::string device, std::chrono::milliseconds lock_wait, StreamOutput output, std::shared_ptr<const TsduckPlatform> platform)
    : device_(std::move(device)), lock_wait_(lock_wait), output_(std::move(output)), platform_(std::move(platform))
{
    if (!platform_) { throw std::invalid_argument("platform"); }
}

TsduckMultiplexStream::~TsduckMultiplexStream()
{
    stop();
}

/// @brief Says how a reading ended: the reason when it failed, and whether it did.
struct TsduckMultiplexStream::Ending {
    /// @brief The reason the reading ended, meaningful once it failed or the receive gave nothing.
    TunerError failure = TunerError::failed;
    /// @brief Whether the reading ended on a fault or a lost signal and not on a request to stop.
    bool failed = false;
    /// @brief What TSDuck said when the reading ended, empty when it said nothing.
    std::string detail;
};

std::expected<void, TunerError> TsduckMultiplexStream::start(const domain::Multiplex& multiplex)
{
    stop();
    std::promise<std::expected<void, TunerError>> tuned;
    auto answer = tuned.get_future();
    reading_ = std::jthread([this, &multiplex, tuned = std::move(tuned)](std::stop_token stop) mutable { run(stop, multiplex, tuned); });
    const auto locked = answer.get();
    if (!locked) {
        reading_.join();
    }
    return locked;
}

void TsduckMultiplexStream::run(std::stop_token stop, const domain::Multiplex& multiplex, std::promise<std::expected<void, TunerError>>& tuned)
{
    bool announced = false;
    Ending ending;
    try {
        TsduckSession session(device_, lock_wait_, *platform_);
        const auto locked = lock(session, multiplex);
        tuned.set_value(locked);
        announced = true;
        if (!locked) {
            if (!output_.diagnostic) { return; }
            if (stop.stop_requested()) { output_.diagnostic->ended(); }
            else { output_.diagnostic->failed(locked.error(), session.last_failure()); }
            return;
        }
        ending = read(stop, session);
    } catch (...) {
        ending.failed = true;
        ending.detail = application::HandledException().text();
        if (!announced) {
            tuned.set_value(std::unexpected(TunerError::failed));
            if (output_.diagnostic) { output_.diagnostic->failed(TunerError::failed, ending.detail); }
            return;
        }
    }
    finish(stop, ending);
}

std::expected<void, TunerError> TsduckMultiplexStream::lock(TsduckSession& session, const domain::Multiplex& multiplex) const
{
    auto locked = session.tune(multiplex);
    if (locked) { locked = session.verify_reception(multiplex); }
    if (locked && !session.tuner().setReceiveTimeout(signal_interval)) { return std::unexpected(TunerError::failed); }
    return locked;
}

TsduckMultiplexStream::Ending TsduckMultiplexStream::read(const std::stop_token& stop, TsduckSession& session)
{
    Ending ending;
    try {
        const StopRequested stop_requested(stop);
        TsduckEventReader guide(output_.event, output_.time);
        std::vector<ts::TSPacket> buffer(packets_per_read);
        auto next_signal = std::chrono::steady_clock::now();
        application::ReceptionWatch watch(lock_wait_, next_signal);
        while (!stop.stop_requested()) {
            const std::size_t received = session.tuner().receive(buffer.data(), buffer.size(), &stop_requested);
            const auto now = std::chrono::steady_clock::now();
            if (received == 0) {
                ending.failure = session.failure_reason();
                ending.detail = session.last_failure();
                // Silence is a fade until the watch gives up.
                if (ending.failure != TunerError::no_signal || watch.lost(now)) { break; }
                session.clear_failure();
            } else {
                const std::span<const std::uint8_t> read(buffer.front().b, received * ts::PKT_SIZE);
                guide.read(read);
                output_.packets(read);
                watch.received(now);
            }
            if (now < next_signal) { continue; }
            next_signal = now + signal_interval;
            if (const auto reading = session.read_signal()) {
                output_.signal(*reading);
                watch.sampled(reading->locked, now);
            }
            if (watch.lost(now)) {
                ending.failure = TunerError::no_signal;
                ending.detail.clear();
                ending.failed = true;
                break;
            }
        }
    } catch (...) {
        ending.failed = true;
        ending.detail = application::HandledException().text();
    }
    return ending;
}

void TsduckMultiplexStream::finish(const std::stop_token& stop, Ending ending)
{
    try { output_.end(); } catch (...) {
        ending.failed = true;
        ending.detail = application::HandledException().text();
    }
    if (!output_.diagnostic) { return; }
    if (ending.failed || !stop.stop_requested()) { output_.diagnostic->failed(ending.failure, ending.detail); }
    else { output_.diagnostic->ended(); }
}
void TsduckMultiplexStream::stop() noexcept
{
    if (reading_.joinable()) {
        reading_.request_stop();
        reading_.join();
    }
}

} // namespace qvn::adapters
