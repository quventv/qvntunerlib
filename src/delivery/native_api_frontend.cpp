#include "delivery/native_api_frontend.hpp"

#include <array>
#include <algorithm>
#include <format>
#include <optional>
#include <stdexcept>
#include <thread>
#include <utility>
#include <variant>

#include "application/carrier_grammar.hpp"
#include "application/handled_exception.hpp"
#include "delivery/json_reply.hpp"
#include "delivery/json_text.hpp"
#include "delivery/lineup_origin_text.hpp"
#include "delivery/logo_routes.hpp"
#include "delivery/recording_lease_documents.hpp"
#include "delivery/route_group.hpp"
#include "delivery/scan_request_documents.hpp"
#include "delivery/service_documents.hpp"
#include "delivery/server_sent_events.hpp"
#include "application/usb_identifier_text.hpp"

namespace qvn::delivery {

namespace {

std::string described(const application::ScanStatus& status)
{
    std::string issues = "[";
    for (const auto& issue : status.issues) {
        if (issues.size() > 1) {
            issues += ',';
        }
        const auto plp = issue.multiplex.plp ? std::to_string(static_cast<unsigned>(issue.multiplex.plp->value())) : "null";
        issues += std::format(R"({{"frequency":{},"delivery":"{}","plp":{},"code":"{}"}})",
            issue.multiplex.frequency.hertz(), application::code_of(issue.multiplex.delivery), plp, application::code_of(issue.reason));
    }
    issues += ']';
    std::string band = "[";
    for (const auto& entry : status.band) {
        if (band.size() > 1) { band += ','; }
        band += std::format(R"({{"frequency":{},"channels":{}}})", entry.frequency.hertz(),
            entry.channels ? std::to_string(*entry.channels) : "null");
    }
    band += ']';
    std::string preview = "[";
    for (const auto& name : status.preview) {
        if (preview.size() > 1) { preview += ','; }
        preview += JsonText().quoted(name);
    }
    preview += ']';
    const auto resumed = status.resumed_from ? std::to_string(*status.resumed_from) : "null";
    const auto plan = status.source.plan.empty() ? std::string(JsonText::null) : JsonText().quoted(status.source.plan);
    return std::format(R"({{"running":{},"asked":{},"total":{},"services":{},"outcome":"{}","resumedFrom":{},"issues":{},"band":{},"preview":{},"generation":{},"origin":"{}","plan":{}}})",
        status.running, status.asked, status.total, status.services, application::code_of(status.outcome), resumed, issues, band, preview, status.generation,
        application::code_of(status.source.origin), plan);
}

std::string usb_id(std::optional<std::uint16_t> id)
{
    const auto digits = application::UsbIdentifierText().written(id);
    return digits ? '"' + *digits + '"' : std::string("null");
}
int status_of(application::ScanStartError error) noexcept
{
    using application::ScanStartError;
    switch (error) {
    case ScanStartError::already_running:
    case ScanStartError::tuner_busy:
    case ScanStartError::generation_exhausted:
        return httplib::StatusCode::Conflict_409;
    case ScanStartError::persistence_refused:
    case ScanStartError::worker_unavailable:
        return httplib::StatusCode::ServiceUnavailable_503;
    }
    return httplib::StatusCode::ServiceUnavailable_503;
}

/// @brief The plan a request chose and what it named, or the refusal that answers it.
struct ChosenPlan {
    std::shared_ptr<const application::CarrierPlan> plan;
    application::ScanSource source;
};

static_assert(application::LogoKinds::most_bytes < HttpDeliveryFrontend::largest_request, "a logo must fit the largest request");

/// @brief Why a request named no plan.
struct PlanRefusal {
    int status;
    std::string_view code;
};

int status_of(application::BandPlanError error) noexcept;

/// @brief Makes the plan a request named.
/// @param asked The body, which names a plan.
/// @param registry The plan table.
/// @return The plan with its source, or the refusal.
std::expected<ChosenPlan, PlanRefusal> chosen_plan(const NamedScanBody& asked, const application::BandPlanRegistry& registry)
{
    auto made = registry.make(asked.plan);
    if (!made) { return std::unexpected(PlanRefusal{status_of(made.error()), application::code_of(made.error())}); }
    return ChosenPlan{std::move(*made), application::ScanSource{application::ScanOrigin::named_plan, asked.plan}};
}

/// @brief Makes the plan of the carriers a request listed.
/// @param asked The body, which lists carriers.
/// @return The plan with its source, or the refusal.
std::expected<ChosenPlan, PlanRefusal> chosen_plan(const CarrierScanBody& asked, const application::BandPlanRegistry&)
{
    auto carriers = application::ExplicitCarrierPlan::choose(asked.carriers);
    if (!carriers) { return std::unexpected(PlanRefusal{httplib::StatusCode::BadRequest_400, "scan.invalid_carrier"}); }
    return ChosenPlan{std::make_shared<const application::ExplicitCarrierPlan>(std::move(*carriers)), application::ScanSource{application::ScanOrigin::chosen_carriers, {}}};
}

/// @brief Refuses the configured plan, which names no plan to make; the caller starts it with the control of the device instead.
/// @return The refusal.
std::expected<ChosenPlan, PlanRefusal> chosen_plan(const ConfiguredScanBody&, const application::BandPlanRegistry&)
{
    return std::unexpected(PlanRefusal{httplib::StatusCode::BadRequest_400, "scan.plan_unavailable"});
}

/// @brief Makes the plan a request asked for, for whichever alternative the body holds.
/// @param asked The body.
/// @param registry The plan table.
/// @return The plan with its source, or the refusal; a new alternative of the body fails to compile until it has its own overload.
std::expected<ChosenPlan, PlanRefusal> chosen_plan(const ScanBody& asked, const application::BandPlanRegistry& registry)
{
    return std::visit([&registry](const auto& body) { return chosen_plan(body, registry); }, asked);
}

int status_of(application::BandPlanError error) noexcept
{
    using application::BandPlanError;
    switch (error) {
    case BandPlanError::unknown_plan:
        return httplib::StatusCode::NotFound_404;
    case BandPlanError::syntax:
    case BandPlanError::range:
    case BandPlanError::unknown_kind:
    case BandPlanError::duplicate_name:
    case BandPlanError::empty:
    case BandPlanError::too_large:
        return httplib::StatusCode::BadRequest_400;
    }
    return httplib::StatusCode::BadRequest_400;
}

} // namespace

NativeApiFrontend::NativeApiFrontend(const application::GuideSource& guide, const application::LineupSource& lineup, const application::LogoCatalogue& logos,
    ScanDesk scans, application::RecordingLeases& recordings, std::string token, const application::SignalReadings& signal, const application::DeviceInventory& devices,
    std::shared_ptr<application::Diagnostics> diagnostics,
    std::chrono::milliseconds signal_pace, LogFailures log_failures, RouteGroups groups)
    : HttpDeliveryFrontend(std::move(diagnostics)), guide_(guide), lineup_(lineup), logos_(logos), scans_(std::move(scans)), recordings_(recordings), token_(std::move(token)), signal_(signal),
      owned_views_(std::make_unique<application::InventoryViews>(devices)), views_(*owned_views_), signal_pace_(signal_pace),
      log_failures_(std::move(log_failures)), groups_(std::move(groups))
{
    if (std::ranges::any_of(groups_, [](const auto& group) { return !group; })) { throw std::invalid_argument("route group"); }
}

NativeApiFrontend::NativeApiFrontend(const application::GuideSource& guide, const application::LineupSource& lineup, const application::LogoCatalogue& logos,
    ScanDesk scans, application::RecordingLeases& recordings, std::string token, const application::SignalReadings& signal, const application::DeviceViews& views,
    std::shared_ptr<application::Diagnostics> diagnostics,
    std::chrono::milliseconds signal_pace, LogFailures log_failures, RouteGroups groups)
    : HttpDeliveryFrontend(std::move(diagnostics)), guide_(guide), lineup_(lineup), logos_(logos), scans_(std::move(scans)), recordings_(recordings), token_(std::move(token)), signal_(signal),
      views_(views), signal_pace_(signal_pace), log_failures_(std::move(log_failures)), groups_(std::move(groups))
{
    if (std::ranges::any_of(groups_, [](const auto& group) { return !group; })) { throw std::invalid_argument("route group"); }
}

NativeApiFrontend::~NativeApiFrontend()
{
    // Stop before destroying route dependencies.
    stop();
}

std::string_view NativeApiFrontend::log_route(const httplib::Request& request) const
{
    constexpr std::array<std::string_view, 7> routes{"/api/v1/guide.xml", "/api/v1/health", "/api/v1/lineup",
        "/api/v1/devices", "/api/v1/signal", "/api/v1/scan", "/api/v1/recordings/leases"};
    if (request.path.starts_with("/api/v1/recordings/leases/")) {
        return "/api/v1/recordings/leases/<id>";
    }
    if (std::ranges::contains(routes, std::string_view(request.path))) { return request.path; }
    for (const auto& group : groups_) {
        if (const auto route = group->log_route(request)) { return *route; }
    }
    return "<unmatched>";
}

std::size_t NativeApiFrontend::body_limit(const httplib::Request& request) const noexcept
{
    return LogoRoutes::uploads_image(request) ? application::LogoKinds::most_bytes : HttpDeliveryFrontend::body_limit(request);
}

void NativeApiFrontend::refuse_oversized(const httplib::Request& request, httplib::Response& response) const
{
    if (LogoRoutes::uploads_image(request)) {
        LogoRoutes::refuse_oversized(response);
        return;
    }
    HttpDeliveryFrontend::refuse_oversized(request, response);
}

void NativeApiFrontend::mount(httplib::Server& server)
{
    using Request = httplib::Request;
    using Response = httplib::Response;
    for (const auto& group : groups_) { group->mount(server, token_); }
    server.Get("/api/v1/guide.xml", [this](const Request&, Response& response) { serve_guide(response); });
    server.Get("/api/v1/health", [this](const Request&, Response& response) { serve_health(response); });
    server.Get("/api/v1/lineup", [this](const Request&, Response& response) { serve_lineup(response); });
    server.Get("/api/v1/devices", [this](const Request&, Response& response) { serve_devices(response); });
    server.Get("/api/v1/signal", [this](const Request& request, Response& response) { serve_signal(request, response); });
    server.Get("/api/v1/recordings/leases", [this](const Request& request, Response& response) { serve_leases(request, response); });
    server.Post("/api/v1/recordings/leases", [this](const Request& request, Response& response) { serve_lease_taken(request, response); });
    server.Delete(R"(/api/v1/recordings/leases/([^/]+))", [this](const Request& request, Response& response) { serve_lease_released(request, response); });
    server.Get("/api/v1/scan", [this](const Request&, Response& response) { JsonReply(response).document(described(scans_.control().status())); });
    server.Post("/api/v1/scan", [this](const Request& request, Response& response) { serve_scan_started(request, response); });
    server.Delete("/api/v1/scan", [this](const Request& request, Response& response) { serve_scan_stopped(request, response); });
}

void NativeApiFrontend::serve_guide(httplib::Response& response) const
{
    const std::string document = guide_.document();
    diagnostics().debug("native.guide_served", "The guide was served: {} bytes.", document.size());
    response.set_content(document, "application/xml; charset=utf-8");
}

void NativeApiFrontend::serve_health(httplib::Response& response) const
{
    const auto origin = code_of(lineup_.origin());
    if (!origin) {
        diagnostics().error("native.lineup_origin_unknown", "The lineup returned an unknown origin.");
        JsonReply(response).refuse(httplib::StatusCode::ServiceUnavailable_503, "lineup.unknown");
        return;
    }
    auto document = std::format(R"({{"status":"ok","api":1,"lineup":"{}","version":"{}"}})", *origin, product_version);
    if (const auto refusal = scans_.control().status().start_refusal) {
        document.insert(document.size() - 1, std::format(R"(,"scanRefusal":"{}")", application::code_of(*refusal)));
    }
    if (log_failures_) {
        if (const auto count = log_failures_(); count != 0) {
            document.insert(document.size() - 1, std::format(R"(,"logFailures":{})", count));
        }
    }
    JsonReply(response).document(std::move(document));
}

void NativeApiFrontend::serve_lineup(httplib::Response& response) const
{
    std::string document = "[";
    for (const application::NumberedService& listed : lineup_.services()) {
        if (document.size() > 1) {
            document += ',';
        }
        document += ServiceDocuments().entry(listed, logos_);
    }
    document += ']';
    JsonReply(response).document(document);
}

void NativeApiFrontend::serve_devices(httplib::Response& response) const
{
    std::expected<std::vector<application::DeviceView>, application::TunerError> devices = std::unexpected(application::TunerError::failed);
    try { devices = views_.list(); }
    catch (...) { diagnostics().error("native.enumeration_failed", "Tuner enumeration could not complete: {}.", application::HandledException().text()); }
    if (!devices) {
        diagnostics().warning("native.inventory_failed", "Tuner inventory failed: {}.", application::code_of(devices.error()));
        JsonReply(response).refuse(httplib::StatusCode::ServiceUnavailable_503, application::code_of(devices.error()));
        return;
    }
    diagnostics().debug("native.tuners_listed", "{} tuners were listed.", devices->size());
    std::string document = "[";
    for (const application::DeviceView& view : *devices) {
        if (document.size() > 1) {
            document += ',';
        }
        const application::TunerDevice& device = view.device;
        std::string systems;
        for (const std::string& system : device.systems) {
            systems += (systems.empty() ? "" : ",") + JsonText().quoted(system);
        }
        document += std::format(R"({{"name":{},"detail":{},"systems":[{}],"vendorId":{},"productId":{},"state":"{}","connection":"{}"}})", JsonText().quoted(device.name),
            JsonText().quoted(device.detail), systems, usb_id(device.vendor_id), usb_id(device.product_id), application::code_of(view.status),
            application::code_of(device.link));
    }
    document += ']';
    JsonReply(response).document(document);
}

void NativeApiFrontend::serve_signal(const httplib::Request& request, httplib::Response& response) const
{
    if (!request.get_header_value("Accept").contains("text/event-stream")) {
        JsonReply(response).document(signal_document());
        return;
    }
    // A stream holds a worker: streams are capped.
    if (signal_streams_.fetch_add(1) >= most_signal_streams) {
        signal_streams_.fetch_sub(1);
        diagnostics().info("native.signal_stream_refused", "A signal stream was refused: {} are open.", most_signal_streams);
        JsonReply(response).refuse(httplib::StatusCode::ServiceUnavailable_503, "signal.busy");
        return;
    }
    response.set_header("Cache-Control", "no-store");
    response.set_chunked_content_provider("text/event-stream", [this, first = true](std::size_t, httplib::DataSink& sink) mutable {
        try {
            if (!first) {
                std::this_thread::sleep_for(signal_pace_);
            }
            first = false;
            const std::string event = ServerSentEvents().data(signal_document());
            return sink.write(event.data(), event.size());
        } catch (...) {
            diagnostics().error("native.signal_stream_failed", "Signal stream could not continue.");
            return false;
        }
    }, [this](bool) { signal_streams_.fetch_sub(1); });
}

void NativeApiFrontend::serve_leases(const httplib::Request& request, httplib::Response& response) const
{
    if (!permits_recordings(request, response)) {
        return;
    }
    std::string document = "[";
    for (const auto& lease : recordings_.list()) {
        if (document.size() > 1) {
            document += ',';
        }
        document += RecordingLeaseDocuments().render(lease);
    }
    document += ']';
    JsonReply(response).document(document);
}

void NativeApiFrontend::serve_lease_taken(const httplib::Request& request, httplib::Response& response) const
{
    if (!permits_recordings(request, response)) {
        return;
    }
    const RecordingLeaseDocuments documents;
    const auto channel = documents.channel(request.body);
    if (!channel) {
        JsonReply(response).refuse(httplib::StatusCode::BadRequest_400, "recording.invalid");
        return;
    }
    const auto lease = recordings_.take(*channel);
    if (!lease) {
        documents.refuse(lease.error(), response);
        return;
    }
    response.status = httplib::StatusCode::Created_201;
    JsonReply(response).document(documents.render(*lease));
}

void NativeApiFrontend::serve_lease_released(const httplib::Request& request, httplib::Response& response) const
{
    if (!permits_recordings(request, response)) {
        return;
    }
    const auto released = recordings_.release(request.matches[1].str());
    if (!released && released.error() != application::ChannelOpenError::lease_unknown) {
        RecordingLeaseDocuments().refuse(released.error(), response);
        return;
    }
    response.status = httplib::StatusCode::NoContent_204;
}

void NativeApiFrontend::serve_scan_started(const httplib::Request& request, httplib::Response& response) const
{
    if (!permits_scan(request, response)) {
        return;
    }
    const auto asked = ScanRequestDocuments().request(request.body);
    if (!asked) {
        diagnostics().debug("native.scan_refused", "A scan request was refused: {}.", code_of(asked.error()));
        JsonReply(response).refuse(httplib::StatusCode::BadRequest_400, code_of(asked.error()));
        return;
    }
    if (!start_scan(*asked, response)) {
        return;
    }
    diagnostics().info("native.scan_started", "A scan was started.");
    response.status = httplib::StatusCode::Accepted_202;
    JsonReply(response).document(described(scans_.control().status()));
}

void NativeApiFrontend::serve_scan_stopped(const httplib::Request& request, httplib::Response& response) const
{
    if (!permits_scan(request, response)) { return; }
    scans_.control().request_stop();
    response.status = httplib::StatusCode::NoContent_204;
}
bool NativeApiFrontend::start_scan(const ScanBody& asked, httplib::Response& response) const
{
    std::expected<void, application::ScanStartError> started;
    if (std::holds_alternative<ConfiguredScanBody>(asked)) {
        started = scans_.control().start();
    } else {
        const auto& choice = scans_.choice();
        if (!choice) {
            diagnostics().debug("native.scan_plan_unavailable", "A scan of a named plan or of carriers was asked of a device that cannot choose one.");
            JsonReply(response).refuse(httplib::StatusCode::BadRequest_400, "scan.plan_unavailable");
            return false;
        }
        const auto chosen = chosen_plan(asked, choice->registry);
        if (!chosen) {
            diagnostics().debug("native.scan_plan_refused", "A scan request was refused: {}.", chosen.error().code);
            JsonReply(response).refuse(chosen.error().status, chosen.error().code);
            return false;
        }
        started = choice->control.start(chosen->plan, chosen->source);
    }
    if (started) { return true; }
    diagnostics().info("native.scan_not_started", "A scan was not started: {}.", application::code_of(started.error()));
    JsonReply(response).refuse(status_of(started.error()), application::code_of(started.error()));
    return false;
}

bool NativeApiFrontend::permits_scan(const httplib::Request& request, httplib::Response& response) const
{
    if (TokenGate(token_).admits(request, response, "scan.disabled")) { return true; }
    diagnostics().warning("native.scan_unauthorized", "A scan control request without the token was refused.");
    return false;
}

std::string NativeApiFrontend::signal_document() const
{
    const auto measure = [](const std::optional<application::SignalMeasure>& value, bool percent_only = false) {
        using application::SignalUnit;
        if (!value || (percent_only && value->unit != SignalUnit::percent)) { return std::string("null"); }
        switch (value->unit) {
        case SignalUnit::percent:
            if (value->value < 0 || value->value > 100) { return std::string("null"); }
            [[fallthrough]];
        case SignalUnit::counter:
        case SignalUnit::millidecibel:
            return std::format(R"({{"value":{},"unit":"{}"}})", value->value, application::code_of(value->unit));
        }
        return std::string("null");
    };
    std::string document = "[";
    for (std::size_t tuner = 0; tuner < signal_.tuners(); ++tuner) {
        if (tuner > 0) {
            document += ',';
        }
        const auto reading = signal_.read(tuner);
        document += reading ? std::format(R"({{"tuner":{},"open":true,"locked":{},"strength":{},"noiseRatio":{},"quality":{}{}}})", tuner,
                                  reading->locked, measure(reading->strength), measure(reading->noise_ratio), measure(reading->quality, true),
                                  reading->probe ? R"(,"probe":true)" : "")
                            : std::format(R"({{"tuner":{},"open":false}})", tuner);
    }
    document += ']';
    return document;
}

bool NativeApiFrontend::permits_recordings(const httplib::Request& request, httplib::Response& response) const
{
    JsonReply(response).uncached();
    if (!recordings_.available()) {
        JsonReply(response).refuse(httplib::StatusCode::Forbidden_403, "recording.disabled");
        return false;
    }
    return TokenGate(token_).admits(request, response, "recording.disabled");
}

} // namespace qvn::delivery
