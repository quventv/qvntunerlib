#include <cstddef>

#include "cabi/arguments.hpp"
#include "cabi/boundary.hpp"
#include "cabi/handles.hpp"
#include "cabi/publication.hpp"
#include "cabi/records.hpp"
#include "qvntuner/qvntuner.h"

using qvn::cabi::Arguments;
using qvn::cabi::Boundary;
using qvn::cabi::Publication;
using qvn::cabi::Records;

namespace {

/// @brief Gets the event of an entry of a guide snapshot, or nothing for a position or slot it does not have.
/// @param guide The snapshot, or null.
/// @param index The position of the entry.
/// @param slot 0 for the event on the air, 1 for the next one.
/// @return The event, or null.
const qvntuner::GuideEvent* event_of(const qvn_guide* guide, uint64_t index, uint32_t slot)
{
    if (guide == nullptr || index >= guide->entries.size() || slot > 1) { return nullptr; }
    const auto& entry = guide->entries[static_cast<std::size_t>(index)];
    const auto& held = slot == 0 ? entry.now : entry.next;
    return held ? &*held : nullptr;
}

} // namespace

uint64_t qvn_strings_count(const qvn_strings* strings)
{
    return strings == nullptr ? 0 : strings->items.size();
}

const char* qvn_strings_get(const qvn_strings* strings, uint64_t index)
{
    if (strings == nullptr || index >= strings->items.size()) { return nullptr; }
    return strings->items[static_cast<std::size_t>(index)].c_str();
}

void qvn_strings_destroy(qvn_strings* strings)
{
    delete strings;
}

const char* qvn_text_data(const qvn_text* text)
{
    return text == nullptr ? nullptr : text->text.c_str();
}

uint64_t qvn_text_size(const qvn_text* text)
{
    return text == nullptr ? 0 : text->text.size();
}

void qvn_text_destroy(qvn_text* text)
{
    delete text;
}

uint64_t qvn_plans_count(const qvn_plans* plans)
{
    return plans == nullptr ? 0 : plans->items.size();
}

qvn_status qvn_plans_get(const qvn_plans* plans, uint64_t index, qvn_plan_info* out)
{
    if (!Arguments().all(plans, out) || index >= plans->items.size()) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary().run("plan record", [&]() -> qvn_status {
        return Publication().into(out, Records().of(plans->items[static_cast<std::size_t>(index)]));
    });
}

const char* qvn_plans_country(const qvn_plans* plans, uint64_t index, uint32_t country)
{
    if (plans == nullptr || index >= plans->items.size()) { return nullptr; }
    const auto& countries = plans->items[static_cast<std::size_t>(index)].countries;
    return country < countries.size() ? countries[country].c_str() : nullptr;
}

const char* qvn_plans_system(const qvn_plans* plans, uint64_t index, uint32_t system)
{
    if (plans == nullptr || index >= plans->items.size()) { return nullptr; }
    const auto& systems = plans->items[static_cast<std::size_t>(index)].systems;
    return system < systems.size() ? systems[system].c_str() : nullptr;
}

void qvn_plans_destroy(qvn_plans* plans)
{
    delete plans;
}

uint64_t qvn_channels_count(const qvn_channels* channels)
{
    return channels == nullptr ? 0 : channels->channels.size();
}

qvn_status qvn_channels_get(const qvn_channels* channels, uint64_t index, qvn_channel* out)
{
    if (!Arguments().all(channels, out) || index >= channels->channels.size()) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary().run("channel record", [&]() -> qvn_status {
        return Publication().into(out, Records().of(channels->channels[static_cast<std::size_t>(index)]));
    });
}

qvn_status qvn_channels_component(const qvn_channels* channels, uint64_t channel, uint64_t component, qvn_component* out)
{
    if (!Arguments().all(channels, out) || channel >= channels->components.size()) { return QVN_STATUS_INVALID_ARGUMENT; }
    const auto& components = channels->components[static_cast<std::size_t>(channel)];
    if (component >= components.size()) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary().run("component record", [&]() -> qvn_status { return Publication().into(out, components[static_cast<std::size_t>(component)]); });
}

void qvn_channels_destroy(qvn_channels* channels)
{
    delete channels;
}

qvn_status qvn_logo_get_info(const qvn_logo* logo, qvn_logo_info* out)
{
    if (!Arguments().all(logo, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary().run("logo record", [&]() -> qvn_status { return Publication().into(out, Records().of(logo->logo)); });
}

void qvn_logo_destroy(qvn_logo* logo)
{
    delete logo;
}

qvn_status qvn_scan_report_status(const qvn_scan_report* report, qvn_scan_status* out)
{
    if (!Arguments().all(report, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary().run("scan report", [&]() -> qvn_status { return Publication().into(out, Records().of(report->status)); });
}

qvn_status qvn_scan_report_band(const qvn_scan_report* report, uint64_t index, qvn_scan_band* out)
{
    if (!Arguments().all(report, out) || index >= report->status.band.size()) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary().run("band record", [&]() -> qvn_status { return Publication().into(out, Records().of(report->status.band[static_cast<std::size_t>(index)])); });
}

const char* qvn_scan_report_preview(const qvn_scan_report* report, uint64_t index)
{
    if (report == nullptr || index >= report->status.preview.size()) { return nullptr; }
    return report->status.preview[static_cast<std::size_t>(index)].c_str();
}

void qvn_scan_report_destroy(qvn_scan_report* report)
{
    delete report;
}

uint64_t qvn_guide_count(const qvn_guide* guide)
{
    return guide == nullptr ? 0 : guide->entries.size();
}

qvn_status qvn_guide_get(const qvn_guide* guide, uint64_t index, qvn_channel_guide* out)
{
    if (!Arguments().all(guide, out) || index >= guide->entries.size()) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary().run("guide record", [&]() -> qvn_status { return Publication().into(out, Records().of(guide->entries[static_cast<std::size_t>(index)])); });
}

qvn_status qvn_guide_get_event(const qvn_guide* guide, uint64_t index, uint32_t slot, qvn_guide_event* out)
{
    const auto* event = event_of(guide, index, slot);
    if (event == nullptr || out == nullptr) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary().run("event record", [&]() -> qvn_status { return Publication().into(out, Records().of(*event)); });
}

const char* qvn_guide_get_genre(const qvn_guide* guide, uint64_t index, uint32_t slot, uint32_t genre)
{
    const auto* event = event_of(guide, index, slot);
    if (event == nullptr || genre >= event->genres.size()) { return nullptr; }
    return event->genres[genre].c_str();
}

qvn_status qvn_guide_get_rating(const qvn_guide* guide, uint64_t index, uint32_t slot, uint32_t rating, qvn_guide_rating* out)
{
    const auto* event = event_of(guide, index, slot);
    if (event == nullptr || out == nullptr || rating >= event->ratings.size()) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary().run("rating record", [&]() -> qvn_status { return Publication().into(out, Records().of(event->ratings[rating])); });
}

void qvn_guide_destroy(qvn_guide* guide)
{
    delete guide;
}

uint64_t qvn_guide_events_count(const qvn_guide_events* events)
{
    return events == nullptr ? 0 : events->events.size();
}

qvn_status qvn_guide_events_get(const qvn_guide_events* events, uint64_t index, qvn_guide_event* out)
{
    if (!Arguments().all(events, out) || index >= events->events.size()) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary().run("event record", [&]() -> qvn_status { return Publication().into(out, Records().of(events->events[static_cast<std::size_t>(index)])); });
}

const char* qvn_guide_events_genre(const qvn_guide_events* events, uint64_t index, uint32_t genre)
{
    if (events == nullptr || index >= events->events.size()) { return nullptr; }
    const auto& genres = events->events[static_cast<std::size_t>(index)].genres;
    return genre < genres.size() ? genres[genre].c_str() : nullptr;
}

qvn_status qvn_guide_events_rating(const qvn_guide_events* events, uint64_t index, uint32_t rating, qvn_guide_rating* out)
{
    if (!Arguments().all(events, out) || index >= events->events.size()) { return QVN_STATUS_INVALID_ARGUMENT; }
    const auto& ratings = events->events[static_cast<std::size_t>(index)].ratings;
    if (rating >= ratings.size()) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary().run("rating record", [&]() -> qvn_status { return Publication().into(out, Records().of(ratings[rating])); });
}

void qvn_guide_events_destroy(qvn_guide_events* events)
{
    delete events;
}

uint64_t qvn_signal_count(const qvn_signal* signal)
{
    return signal == nullptr ? 0 : signal->readings.size();
}

qvn_status qvn_signal_get(const qvn_signal* signal, uint64_t index, qvn_signal_reading* out)
{
    if (!Arguments().all(signal, out) || index >= signal->readings.size()) { return QVN_STATUS_INVALID_ARGUMENT; }
    const auto position = static_cast<std::size_t>(index);
    return Boundary().run("signal record", [&]() -> qvn_status { return Publication().into(out, Records().of(position, signal->readings[position])); });
}

void qvn_signal_destroy(qvn_signal* signal)
{
    delete signal;
}

uint64_t qvn_devices_count(const qvn_devices* devices)
{
    return devices == nullptr ? 0 : devices->items.size();
}

qvn_status qvn_devices_get(const qvn_devices* devices, uint64_t index, qvn_device* out)
{
    if (!Arguments().all(devices, out) || index >= devices->items.size()) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary().run("device record", [&]() -> qvn_status { return Publication().into(out, Records().of(devices->items[static_cast<std::size_t>(index)])); });
}

const char* qvn_devices_system(const qvn_devices* devices, uint64_t device, uint64_t system)
{
    if (devices == nullptr || device >= devices->items.size()) { return nullptr; }
    const auto& systems = devices->items[static_cast<std::size_t>(device)].systems;
    return system >= systems.size() ? nullptr : systems[static_cast<std::size_t>(system)].c_str();
}

void qvn_devices_destroy(qvn_devices* devices)
{
    delete devices;
}

uint64_t qvn_tuners_count(const qvn_tuners* tuners)
{
    return tuners == nullptr ? 0 : tuners->items.size();
}

qvn_status qvn_tuners_get(const qvn_tuners* tuners, uint64_t index, qvn_tuner* out)
{
    if (!Arguments().all(tuners, out) || index >= tuners->items.size()) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary().run("tuner record", [&]() -> qvn_status { return Publication().into(out, Records().of(tuners->items[static_cast<std::size_t>(index)])); });
}

void qvn_tuners_destroy(qvn_tuners* tuners)
{
    delete tuners;
}

uint64_t qvn_leases_count(const qvn_leases* leases)
{
    return leases == nullptr ? 0 : leases->items.size();
}

qvn_status qvn_leases_get(const qvn_leases* leases, uint64_t index, qvn_lease_info* out)
{
    if (!Arguments().all(leases, out) || index >= leases->items.size()) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary().run("lease record", [&]() -> qvn_status { return Publication().into(out, Records().of(leases->items[static_cast<std::size_t>(index)])); });
}

void qvn_leases_destroy(qvn_leases* leases)
{
    delete leases;
}

uint64_t qvn_components_count(const qvn_components* components)
{
    return components == nullptr ? 0 : components->records.size();
}

qvn_status qvn_components_get(const qvn_components* components, uint64_t index, qvn_component* out)
{
    if (!Arguments().all(components, out) || index >= components->records.size()) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary().run("component record", [&]() -> qvn_status { return Publication().into(out, components->records[static_cast<std::size_t>(index)]); });
}

void qvn_components_destroy(qvn_components* components)
{
    delete components;
}