#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <utility>

#include "cabi/arguments.hpp"
#include "cabi/boundary.hpp"
#include "cabi/hand_over.hpp"
#include "cabi/handles.hpp"
#include "cabi/records.hpp"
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

qvn_status qvn_stream_components(const qvn_stream* stream, qvn_components** out)
{
    if (!Arguments().all(stream, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *out = nullptr;
    return Boundary(stream->log.get()).run("stream components", [&]() -> qvn_status {
        auto snapshot = std::make_unique<qvn_components>();
        snapshot->streams = stream->stream.components();
        snapshot->records.reserve(snapshot->streams.size());
        for (const auto& component : snapshot->streams) { snapshot->records.push_back(qvn::cabi::Records().of(component)); }
        qvn::cabi::HandOver().give(out, std::move(snapshot));
        return QVN_STATUS_OK;
    });
}