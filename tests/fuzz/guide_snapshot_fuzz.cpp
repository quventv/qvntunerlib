/// @file Fuzzes any bytes as a guide snapshot; accepted ones round-trip.
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>

#include <spdlog/logger.h>

#include "host/guide_snapshot_codec.hpp"
#include "host/snapshot_log.hpp"

/// @brief Runs one input of the fuzzer.
/// @param data The bytes of the input.
/// @param size The number of bytes.
/// @return Always 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    static const qvn::host::GuideSnapshotLimits limits;
    static const qvn::host::GuideSnapshotCodec codec(limits);
    static qvn::host::SnapshotLog log(std::make_shared<spdlog::logger>("fuzz"), "Guide");

    const auto events = codec.restored(std::string(reinterpret_cast<const char*>(data), size), log);
    if (events && !events->empty()) {
        // Accepted events survive a write and a read, in number.
        const auto again = codec.restored(codec.written(*events, std::chrono::sys_seconds{}), log);
        if (!again || again->size() != events->size()) { std::abort(); }
    }
    return 0;
}