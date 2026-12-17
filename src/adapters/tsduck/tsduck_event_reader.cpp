#include "adapters/tsduck/tsduck_event_reader.hpp"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>

#include "adapters/tsduck/dvb_time.hpp"
#include "adapters/tsduck/event_descriptor_reader.hpp"
#include "domain/transport_packet.hpp"
#include "tsDuckContext.h"
#include "tsSection.h"
#include "tsSectionDemux.h"
#include "tsSectionHandlerInterface.h"
#include "tsTSPacket.h"
#include "tsUString.h"

namespace qvn::adapters {

namespace {

/// @brief The PID and the table identifiers of the event information tables, in ETSI EN 300 468.
constexpr ts::PID event_information_pid = 0x0012;
constexpr std::uint8_t first_event_table = 0x4E;
constexpr std::uint8_t last_event_table = 0x6F;
/// @brief The PID and the table identifiers of the time and date table and the time offset table.
constexpr ts::PID time_pid = 0x0014;
constexpr std::uint8_t time_and_date_table = 0x70;
constexpr std::uint8_t time_offset_table = 0x73;
/// @brief The bytes of an event entry before its descriptors.
constexpr std::size_t event_header = 12;

/// @brief Reads a big-endian word.
/// @param at The first of two bytes.
/// @return The word.
[[nodiscard]] std::uint16_t word(const std::uint8_t* at)
{
    return static_cast<std::uint16_t>((at[0] << 8) | at[1]);
}

} // namespace

/// @brief Demultiplexes the event information sections and the time sections of a stream, and decodes their events.
class TsduckEventReader::Sections final : private ts::SectionHandlerInterface {
public:
    /// @brief Makes the reader that writes no line.
    /// @param accept Takes each event read.
    explicit Sections(std::function<void(application::GuideEvent)> accept)
        : accept_(std::move(accept)), diagnostics_(quiet_), demux_(duck_, nullptr, this),
          descriptors_([this](std::span<const std::uint8_t> text) { return decoded(text.data(), text.size()); }, quiet_)
    {
        demux_.addPID(event_information_pid);
    }

    /// @brief Makes the reader that writes what it leaves out to a sink.
    /// @param accept Takes each event read.
    /// @param diagnostics Takes the lines; it outlives the reader.
    Sections(std::function<void(application::GuideEvent)> accept, application::Diagnostics& diagnostics)
        : accept_(std::move(accept)), diagnostics_(diagnostics), demux_(duck_, nullptr, this),
          descriptors_([this](std::span<const std::uint8_t> text) { return decoded(text.data(), text.size()); }, diagnostics)
    {
        demux_.addPID(event_information_pid);
    }

    /// @brief Starts reading the time tables.
    /// @param time Takes the instant of each table; it outlives this object.
    void listen_to(application::TimeObserver& time)
    {
        time_ = &time;
        demux_.addPID(time_pid);
    }

    /// @brief Feeds the packets of the event and time PIDs to the demultiplexer.
    /// @param packets Whole transport packets; other PIDs, flagged packets and a partial packet at the end are passed over.
    void read(std::span<const std::uint8_t> packets)
    {
        for (std::size_t at = 0; at + ts::PKT_SIZE <= packets.size(); at += ts::PKT_SIZE) {
            const auto header = domain::TransportPacketHeader::parse(std::span<const std::uint8_t, domain::transport_packet_size>(packets.data() + at, domain::transport_packet_size));
            if (!header || header->transport_error()) { continue; }
            const auto pid = static_cast<ts::PID>(header->pid());
            if (pid != event_information_pid && !(time_ && pid == time_pid)) { continue; }
            ts::TSPacket packet;
            std::copy_n(packets.begin() + static_cast<std::ptrdiff_t>(at), ts::PKT_SIZE, packet.b);
            demux_.feedPacket(packet);
        }
    }

private:
    /// @inheritdoc
    void handleSection(ts::SectionDemux&, const ts::Section& section) override
    {
        if (section.sourcePID() == time_pid) {
            read_time(section);
            return;
        }
        const std::uint8_t table = section.tableId();
        if (!section.isValid() || !section.isLongSection() || table < first_event_table || table > last_event_table
            || section.payloadSize() < 6) {
            return;
        }

        const std::uint8_t* const payload = section.payload();
        const std::size_t size = section.payloadSize();
        const std::uint16_t service = section.tableIdExtension();
        const std::uint16_t transport_stream = word(payload);
        const std::uint16_t original_network = word(payload + 2);
        for (std::size_t at = 6; at + event_header <= size;) {
            const std::uint8_t* const event = payload + at;
            const std::size_t descriptors = word(event + 10) & 0x0FFFu;
            at += event_header;
            if (descriptors > size - at) {
                diagnostics_.debug("event.section", "An event claimed a descriptor loop past the end of its section, which was left at it ({} such events so far).", ++overlong_loops_);
                return;
            }

            const auto start = DvbTime().instant({event + 2, DvbTime::instant_size});
            const auto length = DvbTime().length({event + 7, DvbTime::clock_size});
            if (start && length) {
                application::GuideEvent read{original_network, transport_stream, domain::ServiceId(service), word(event), *start, *length, {}, {}};
                read_descriptors({payload + at, descriptors}, read);
                read.details.running_status = domain::running_status_of(static_cast<std::uint8_t>(event[10] >> 5));
                accept_(std::move(read));
            }
            at += descriptors;
        }
    }

    /// @brief Hands over the instant of a time and date table or a time offset table.
    /// @param section The short section.
    void read_time(const ts::Section& section) const
    {
        const std::uint8_t table = section.tableId();
        if (!time_ || !section.isValid() || (table != time_and_date_table && table != time_offset_table) || section.payloadSize() < DvbTime::instant_size) { return; }
        if (const auto utc = DvbTime().instant({section.payload(), DvbTime::instant_size})) { time_->observe(*utc); }
    }

    /// @brief Reads the descriptors of one event into it.
    /// @param loop The bytes of the descriptor loop.
    /// @param event The event to complete.
    void read_descriptors(std::span<const std::uint8_t> loop, application::GuideEvent& event) const
    {
        const auto split = split_descriptors(loop);
        auto reading = descriptors_.read(split.descriptors);
        event.title = std::move(reading.title);
        event.description = std::move(reading.description);
        event.details = std::move(reading.details);
    }

    /// @brief Decodes broadcast text and replaces line breaks with spaces.
    /// @param text The encoded bytes.
    /// @param size The byte count.
    /// @return The decoded text.
    [[nodiscard]] std::string decoded(const std::uint8_t* text, std::size_t size) const
    {
        ts::UString read = duck_.decoded(text, size);
        std::erase_if(read, [](char16_t each) { return each >= 0x80 && each <= 0x9F && each != 0x8A; });
        std::ranges::replace_if(read, [](char16_t each) { return each == 0x8A || each == u'\n' || each == u'\r'; }, u' ');
        return read.toUTF8();
    }

    std::function<void(application::GuideEvent)> accept_;
    application::TimeObserver* time_ = nullptr;
    application::SilentDiagnostics quiet_;
    application::Diagnostics& diagnostics_;
    std::uint64_t overlong_loops_ = 0;
    ts::DuckContext duck_;
    ts::SectionDemux demux_;
    EventDescriptorReader descriptors_;
};

TsduckEventReader::TsduckEventReader(const application::ReceptionParts& parts)
    : sections_(std::make_unique<Sections>([&events = parts.events, &clock = parts.clock](application::GuideEvent event) {
        static_cast<void>(events.put(std::move(event), clock.now()));
    }, parts.diagnostics))
{
    sections_->listen_to(parts.time);
}

TsduckEventReader::TsduckEventReader(std::function<void(application::GuideEvent)> accept)
    : sections_(std::make_unique<Sections>(std::move(accept)))
{
}

TsduckEventReader::TsduckEventReader(std::function<void(application::GuideEvent)> accept, application::TimeObserver& time)
    : TsduckEventReader(std::move(accept))
{
    sections_->listen_to(time);
}

TsduckEventReader::~TsduckEventReader() = default;

void TsduckEventReader::read(std::span<const std::uint8_t> packets)
{
    sections_->read(packets);
}

} // namespace qvn::adapters
