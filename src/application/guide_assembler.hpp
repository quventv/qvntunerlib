#pragma once

#include <chrono>
#include <cstdint>
#include <expected>
#include <span>
#include <string>

#include "application/diagnostics.hpp"
#include "application/silent_diagnostics.hpp"
#include "domain/event_details.hpp"
#include "domain/service_id.hpp"
#include "domain/service_identity.hpp"

namespace qvn::application {

/// @brief Names a guide assembly refusal.
enum class GuideAssemblyError {
    /// @brief An event time lies outside the four-digit XMLTV calendar.
    time_overflow,
};

/// @brief Describes a broadcast service event.
struct GuideEvent {
    /// @brief The network the service was first carried by.
    std::uint16_t original_network;
    /// @brief The transport stream that carries the service.
    std::uint16_t transport_stream;
    /// @brief The service the event belongs to.
    domain::ServiceId service;
    /// @brief The identifier the service gives the event.
    std::uint16_t event;
    /// @brief The instant the event starts, in universal time.
    std::chrono::sys_seconds starts;
    /// @brief The length of the event.
    std::chrono::seconds lasts;
    /// @brief Broadcast title, potentially containing invalid UTF-8.
    std::string title;
    /// @brief Broadcast description, or empty when absent.
    std::string description;
    /// @brief What the event says beyond its title and short description.
    domain::EventDetails details{};

    /// @brief Names the service the event belongs to by its DVB triple.
    /// @return The identity.
    [[nodiscard]] constexpr domain::ServiceIdentity identity() const noexcept { return {original_network, transport_stream, service}; }

    /// @brief Compares every field.
    /// @param other The event to compare with.
    /// @return True when the events are equal in every field.
    [[nodiscard]] bool operator==(const GuideEvent& other) const = default;

    /// @brief Determines whether the positive event fits the XMLTV calendar.
    /// @return True when both endpoints lie between years 1 and 9999 inclusive.
    [[nodiscard]] bool has_xmltv_time() const noexcept;
};

/// @brief Associates a guide channel with a service.
struct GuideChannel {
    /// @brief The network the service was first carried by.
    std::uint16_t original_network;
    /// @brief The transport stream that carries the service.
    std::uint16_t transport_stream;
    /// @brief The service.
    domain::ServiceId service;
    /// @brief XMLTV channel identifier.
    std::uint32_t number;
    /// @brief Display name.
    std::string name;
};

/// @brief Writes the events of a scan as an XMLTV document.
class GuideAssembler final {
public:
    /// @brief Makes an assembler that writes no log line.
    GuideAssembler() : diagnostics_(quiet_) {}

    /// @brief Makes an assembler that writes what it did with each guide.
    /// @param diagnostics The port; it outlives the assembler.
    explicit GuideAssembler(Diagnostics& diagnostics) : diagnostics_(diagnostics) {}

    GuideAssembler(const GuideAssembler&) = delete;
    GuideAssembler& operator=(const GuideAssembler&) = delete;

    /// @brief Assembles the guide.
    /// @param events Unordered events; the last duplicate wins.
    /// @return UTF-8 XMLTV or a time-overflow refusal. Channel IDs use `network.stream.service`.
    /// Programmes are ordered by channel and UTC start. Text is escaped, invalid UTF-8 replaced
    /// by U+FFFD, and characters forbidden by XML 1.0 removed. Zero-length events are omitted. The description of a
    /// programme joins the short and the long one of its event; each main genre of the content descriptor is a category and
    /// each rating from 1 to 15 an age of that value plus three, named by its country.
    [[nodiscard]] std::expected<std::string, GuideAssemblyError> assemble(std::span<const GuideEvent> events) const;

    /// @brief Assembles a guide for the specified channels.
    /// @param events Unordered events; the last duplicate wins.
    /// @param channels Output order; the first channel for each service wins.
    /// @return XMLTV or a time-overflow refusal. Channel IDs are their numbers.
    /// Programmes follow the other overload's rules; events without a channel are omitted.
    [[nodiscard]] std::expected<std::string, GuideAssemblyError> assemble(std::span<const GuideEvent> events, std::span<const GuideChannel> channels) const;

    /// @brief Assembles a guide that lists the channels and no programme.
    /// @param channels Output order; the first channel for each service wins.
    /// @return XMLTV. It cannot be refused, since no event is checked.
    [[nodiscard]] std::string channels_only(std::span<const GuideChannel> channels) const;

private:
    /// @brief Writes one warning that counts the programmes broadcast without a title, when there is any.
    /// @param written The programmes of the document with their channels.
    void warn_of_untitled(std::span<const std::pair<const GuideChannel*, const GuideEvent*>> written) const;

    SilentDiagnostics quiet_;
    Diagnostics& diagnostics_;
};

} // namespace qvn::application
