#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>

#include "adapters/tsduck/stream_component_reader.hpp"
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
    /// @brief Starts an empty collection.
    /// @param duck The decoder context; it outlives the collection.
    explicit ServiceProgrammes(ts::DuckContext& duck);

    ServiceProgrammes(const ServiceProgrammes&) = delete;
    ServiceProgrammes& operator=(const ServiceProgrammes&) = delete;

    /// @brief Feeds one packet.
    /// @param packet The packet.
    void feed(const ts::TSPacket& packet);

    /// @brief Tells whether every service of the association table has its programme map.
    /// @return False until the association table is read and each listed map has arrived.
    [[nodiscard]] bool complete() const noexcept;

    /// @brief Gets the programme maps read so far.
    /// @return The maps by service identifier.
    [[nodiscard]] const std::map<std::uint16_t, std::shared_ptr<const ts::PMT>>& programmes() const noexcept { return programmes_; }

private:
    void handleTable(ts::SectionDemux& demux, const ts::BinaryTable& table) override;

    /// @brief Takes a programme association table: forgets the maps of services it drops or moves and listens to the new maps.
    /// @param table The table.
    void take_association(const ts::BinaryTable& table);

    /// @brief Takes a programme map.
    /// @param table The table.
    void take_map(const ts::BinaryTable& table);

    ts::DuckContext& duck_;
    ts::SectionDemux demux_;
    std::optional<std::set<std::uint16_t>> listed_;
    std::map<std::uint16_t, ts::PID> pids_;
    std::map<std::uint16_t, std::shared_ptr<const ts::PMT>> programmes_;
};

/// @brief Builds the description of each service of a multiplex from its service and programme tables.
class ServiceDetailsReader final {
public:
    /// @brief Describes the services the tables name.
    /// @param duck The decoder context.
    /// @param sdt The service description table of the multiplex, or null when none was read.
    /// @param programmes The programme maps, or null when none were read.
    /// @return The descriptions by service identifier: one for each service either source names.
    [[nodiscard]] std::map<std::uint16_t, domain::ServiceDetails> read(ts::DuckContext& duck, const ts::SDT* sdt,
        const ServiceProgrammes* programmes) const;

private:
    StreamComponentReader streams_;
};

} // namespace qvn::adapters
