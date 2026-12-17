#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>

#include "adapters/tsduck/stream_component_reader.hpp"
#include "application/diagnostics.hpp"
#include "application/silent_diagnostics.hpp"
#include "domain/service_details.hpp"
#include "tsDuckContext.h"
#include "tsPMT.h"
#include "tsSDT.h"
#include "tsSectionDemux.h"
#include "tsTSPacket.h"
#include "tsTableHandlerInterface.h"

namespace qvn::adapters {

/// @brief Collects the programme association table and the programme maps it lists from a stream of packets.
class ServiceProgrammes final : private ts::TableHandlerInterface {
public:
    /// @brief Starts an empty collection that writes no line.
    /// @param duck The decoder context; it outlives the collection.
    explicit ServiceProgrammes(ts::DuckContext& duck);

    /// @brief Starts an empty collection that writes the tables it passes over to a sink.
    /// @param duck The decoder context; it outlives the collection.
    /// @param diagnostics Takes the lines; it outlives the collection.
    ServiceProgrammes(ts::DuckContext& duck, application::Diagnostics& diagnostics);

    ServiceProgrammes(const ServiceProgrammes&) = delete;
    ServiceProgrammes& operator=(const ServiceProgrammes&) = delete;

    /// @brief Feeds one packet.
    /// @param packet The packet.
    void feed(const ts::TSPacket& packet);

    /// @brief The packets with no new programme map that end the wait for the missing ones.
    static constexpr std::uint64_t quiet_packets = 50'000;

    /// @brief Tells whether the wait for programme maps is over.
    /// @return True once the association table is read and every listed map has arrived or `quiet_packets` passed with no new map.
    [[nodiscard]] bool complete() const noexcept;

    /// @brief Gets the programme maps read so far.
    /// @return The maps by service identifier.
    [[nodiscard]] const std::map<std::uint16_t, std::shared_ptr<const ts::PMT>>& programmes() const noexcept { return programmes_; }

private:
    /// @inheritdoc
    void handleTable(ts::SectionDemux& demux, const ts::BinaryTable& table) override;

    /// @brief Takes a programme association table: forgets the maps of services it drops or moves and listens to the new maps.
    /// @param table The table.
    void take_association(const ts::BinaryTable& table);

    /// @brief Takes a programme map.
    /// @param table The table.
    void take_map(const ts::BinaryTable& table);

    application::SilentDiagnostics quiet_;
    application::Diagnostics& diagnostics_;
    ts::DuckContext& duck_;
    ts::SectionDemux demux_;
    std::optional<std::set<std::uint16_t>> listed_;
    std::map<std::uint16_t, ts::PID> pids_;
    std::map<std::uint16_t, std::shared_ptr<const ts::PMT>> programmes_;
    std::uint64_t still_ = 0;
};

/// @brief Builds the description of each service of a multiplex from its service and programme tables.
class ServiceDetailsReader final {
public:
    /// @brief Makes a reader that writes no line.
    ServiceDetailsReader() noexcept : diagnostics_(quiet_) {}

    /// @brief Makes a reader that writes what it leaves out to a sink.
    /// @param diagnostics Takes the lines; it outlives the reader.
    explicit ServiceDetailsReader(application::Diagnostics& diagnostics) noexcept : diagnostics_(diagnostics) {}

    ServiceDetailsReader(const ServiceDetailsReader&) = delete;
    ServiceDetailsReader& operator=(const ServiceDetailsReader&) = delete;

    /// @brief Describes the services the tables name.
    /// @param duck The decoder context.
    /// @param sdt The service description table of the multiplex, or null when none was read.
    /// @param programmes The programme maps, or null when none were read.
    /// @return The descriptions by service identifier: one for each service either source names.
    [[nodiscard]] std::map<std::uint16_t, domain::ServiceDetails> read(ts::DuckContext& duck, const ts::SDT* sdt,
        const ServiceProgrammes* programmes) const;

private:
    /// @brief Describes the services the service description table names.
    /// @param duck The decoder context.
    /// @param sdt The table, or null.
    /// @param described Receives the descriptions by service identifier.
    void describe_from_services(ts::DuckContext& duck, const ts::SDT* sdt, std::map<std::uint16_t, domain::ServiceDetails>& described) const;

    /// @brief Describes the services the programme maps name, with their streams.
    /// @param programmes The maps.
    /// @param described Receives and completes the descriptions by service identifier.
    void describe_from_programmes(const ServiceProgrammes& programmes, std::map<std::uint16_t, domain::ServiceDetails>& described) const;

    application::SilentDiagnostics quiet_;
    application::Diagnostics& diagnostics_;
    StreamComponentReader streams_;
};

} // namespace qvn::adapters
