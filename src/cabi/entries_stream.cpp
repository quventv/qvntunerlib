#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>

#include "cabi/arguments.hpp"
#include "cabi/boundary.hpp"
#include "cabi/handles.hpp"
#include "cabi/value_codes.hpp"
#include "qvntuner/qvntuner.h"

using qvn::cabi::Arguments;
using qvn::cabi::Boundary;

qvn_status qvn_stream_read(qvn_stream* stream, uint8_t* into, uint64_t capacity, uint32_t wait_ms, uint64_t* written, uint32_t* end)
{
    if (!Arguments().all(stream, into, written, end)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *written = 0;
    *end = QVN_STREAM_OPEN;
    if (capacity < QVN_TRANSPORT_PACKET_SIZE) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary(stream->log.get()).run("channel read", [&]() -> qvn_status {
        const auto read = stream->stream.read(std::span<std::uint8_t>(into, static_cast<std::size_t>(capacity)), std::chrono::milliseconds(wait_ms));
        if (read) { *written = *read; } else { *end = qvn::cabi::ValueCodes().of(read.error()); }
        return QVN_STATUS_OK;
    });
}

void qvn_stream_destroy(qvn_stream* stream)
{
    delete stream;
}