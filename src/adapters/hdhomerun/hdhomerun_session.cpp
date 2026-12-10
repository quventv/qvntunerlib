#include "adapters/hdhomerun/hdhomerun_session.hpp"

#include <limits>
#include <thread>
#include <utility>

#include <hdhomerun.h>

#include "adapters/hdhomerun/hdhomerun_channel.hpp"
#include "adapters/hdhomerun/hdhomerun_signal.hpp"
#include "domain/transport_packet.hpp"

namespace qvn::adapters {

namespace {

using application::TunerError;

class SocketRuntime final {
public:
    SocketRuntime()
    {
#if defined(_WIN32)
        WSADATA data{};
        ready_ = WSAStartup(MAKEWORD(2, 2), &data) == 0;
#endif
    }

    ~SocketRuntime()
    {
#if defined(_WIN32)
        if (ready_) {
            WSACleanup();
        }
#endif
    }

    [[nodiscard]] bool ready() const noexcept { return ready_; }

private:
    bool ready_ = true;
};

using DeviceHandle = std::unique_ptr<hdhomerun_device_t, decltype(&hdhomerun_device_destroy)>;
using DiscoveryHandle = std::unique_ptr<hdhomerun_discover_t, decltype(&hdhomerun_discover_destroy)>;

/// @brief How many bytes one read of the stream asks for: 512 packets.
constexpr std::size_t stream_batch_bytes = domain::transport_packet_size * 512;

DeviceHandle make_device(const std::string& source)
{
    const bool valid = !source.empty() && source.size() < 64 && !source.contains('\0');
    return DeviceHandle(valid ? hdhomerun_device_create_from_str(source.c_str(), nullptr) : nullptr, hdhomerun_device_destroy);
}

} // namespace

struct HdHomeRunSession::Device {
    SocketRuntime runtime;
    DeviceHandle handle{nullptr, hdhomerun_device_destroy};
    bool locked = false;
    bool streaming = false;
};

HdHomeRunSession::HdHomeRunSession(std::string source, std::size_t index, std::chrono::milliseconds wait, application::Diagnostics& diagnostics)
    : source_(std::move(source)), index_(index), wait_(wait), diagnostics_(diagnostics)
{
}

HdHomeRunSession::~HdHomeRunSession()
{
    stop();
}

std::expected<void, TunerError> HdHomeRunSession::start(const domain::Multiplex& multiplex)
{
    stop();
    const auto channel = HdHomeRunChannel().encode(multiplex);
    if (!channel) { return std::unexpected(channel.error()); }
    if (index_ > std::numeric_limits<unsigned>::max()) { return std::unexpected(TunerError::failed); }
    auto started = open_device()
                       .and_then([this] { return lock_tuner(); })
                       .and_then([this, &channel] { return tune_channel(*channel); })
                       .and_then([this] { return await_lock(); })
                       .and_then([this] { return start_stream(); });
    if (!started) {
        diagnostics_.debug("hdhomerun.session", "The tuner could not be started: {}.", application::code_of(started.error()));
        stop();
    }
    return started;
}

std::expected<void, TunerError> HdHomeRunSession::open_device()
{
    device_ = std::make_unique<Device>();
    if (!device_->runtime.ready()) { return std::unexpected(TunerError::failed); }
    device_->handle = make_device(source_);
    if (!device_->handle || hdhomerun_device_set_tuner(device_->handle.get(), static_cast<unsigned>(index_)) <= 0) {
        return std::unexpected(TunerError::failed);
    }
    return {};
}

std::expected<void, TunerError> HdHomeRunSession::lock_tuner()
{
    const int lock = hdhomerun_device_tuner_lockkey_request(device_->handle.get(), nullptr);
    if (lock <= 0) { return std::unexpected(lock == 0 ? TunerError::busy : TunerError::gone); }
    device_->locked = true;
    return {};
}

std::expected<void, TunerError> HdHomeRunSession::tune_channel(const std::string& channel)
{
    const int tuned = hdhomerun_device_set_tuner_channel(device_->handle.get(), channel.c_str());
    if (tuned <= 0) { return std::unexpected(tuned == 0 ? TunerError::failed : TunerError::gone); }
    return {};
}

std::expected<void, TunerError> HdHomeRunSession::await_lock()
{
    const auto until = std::chrono::steady_clock::now() + wait_;
    for (;;) {
        const auto reading = signal();
        if (!reading) { return std::unexpected(reading.error()); }
        if (reading->locked) { return {}; }
        if (std::chrono::steady_clock::now() >= until) { return std::unexpected(TunerError::no_signal); }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}

std::expected<void, TunerError> HdHomeRunSession::start_stream()
{
    const int streamed = hdhomerun_device_stream_start(device_->handle.get());
    if (streamed <= 0) { return std::unexpected(streamed == 0 ? TunerError::failed : TunerError::gone); }
    device_->streaming = true;
    hdhomerun_device_stream_flush(device_->handle.get());
    return {};
}
void HdHomeRunSession::stop() noexcept
{
    if (device_) {
        if (device_->streaming) {
            hdhomerun_device_stream_stop(device_->handle.get());
        }
        if (device_->locked) {
            hdhomerun_device_tuner_lockkey_release(device_->handle.get());
        }
        device_.reset();
    }
}

std::span<const std::uint8_t> HdHomeRunSession::packets()
{
    if (!device_ || !device_->streaming) {
        return {};
    }
    std::size_t size = 0;
    const auto* bytes = hdhomerun_device_stream_recv(device_->handle.get(), stream_batch_bytes, &size);
    if (!bytes) { return {}; }
    if (size % domain::transport_packet_size != 0) {
        ++dropped_batches_;
        if (const auto fresh = drops_.due(dropped_batches_, application::DropReport::Clock::now())) {
            diagnostics_.warning("hdhomerun.stream", "{} received batches were dropped: not whole transport packets.", *fresh);
        }
        return {};
    }
    return std::span<const std::uint8_t>(bytes, size);
}

std::expected<application::SignalReading, TunerError> HdHomeRunSession::signal()
{
    if (!device_ || !device_->handle) {
        return std::unexpected(TunerError::gone);
    }
    hdhomerun_tuner_status_t status{};
    char* reported = nullptr;
    const int read = hdhomerun_device_get_tuner_status(device_->handle.get(), &reported, &status);
    if (read <= 0) {
        return std::unexpected(read == 0 ? TunerError::failed : TunerError::gone);
    }
    return HdHomeRunSignal().read(status.lock_supported && status.lock_str[0] != '\0', reported ? std::string_view(reported) : std::string_view{});
}

std::expected<std::size_t, TunerError> HdHomeRunSession::count(const std::string& source)
{
    const SocketRuntime runtime;
    if (!runtime.ready()) {
        return std::unexpected(TunerError::failed);
    }
    const auto device = make_device(source);
    if (!device) {
        return std::unexpected(TunerError::failed);
    }
    const DiscoveryHandle discovery(hdhomerun_discover_create(nullptr), hdhomerun_discover_destroy);
    if (!discovery) {
        return std::unexpected(TunerError::failed);
    }
    sockaddr_storage address{};
    const auto id = hdhomerun_device_get_device_id_requested(device.get());
    int found = 0;
    if (hdhomerun_device_get_device_addr_requested(device.get(), &address)) {
        const std::uint32_t type = HDHOMERUN_DEVICE_TYPE_TUNER;
        found = hdhomerun_discover2_find_devices_targeted(discovery.get(), reinterpret_cast<const sockaddr*>(&address), &type, 1);
    } else if (id != HDHOMERUN_DEVICE_ID_WILDCARD) {
        found = hdhomerun_discover2_find_device_id_broadcast(discovery.get(), HDHOMERUN_DISCOVER_FLAGS_IPV4_GENERAL |
            HDHOMERUN_DISCOVER_FLAGS_IPV4_LOCALHOST | HDHOMERUN_DISCOVER_FLAGS_IPV6_GENERAL, id);
    }
    if (found == 0) { return std::size_t{0}; }
    if (found < 0) {
        return std::unexpected(TunerError::failed);
    }
    const auto first = hdhomerun_discover2_iter_device_first(discovery.get());
    if (!first) { return std::unexpected(TunerError::failed); }
    return hdhomerun_discover2_device_get_tuner_count(first);
}

} // namespace qvn::adapters
