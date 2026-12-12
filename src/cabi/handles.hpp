#pragma once

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "cabi/callback_sink.hpp"
#include "cabi/catalog_source.hpp"
#include "cabi/teletext_sink.hpp"
#include "qvntuner/guide.hpp"
#include "qvntuner/scan_request.hpp"
#include "qvntuner/server.hpp"
#include "qvntuner/tuners.hpp"
#include "qvntuner/qvntuner.h"
#include "qvntuner/session.hpp"
#include "qvntuner/types.hpp"

/// @file
/// @brief Defines the handles the header of the C interface names; each holds the object of the C++ interface it stands for.

/// @brief A catalog of the ways of receiving; it is shared with nothing, and sessions opened from it keep their own state.
struct qvn_catalog {
    /// @brief Names the backends and opens the sessions.
    std::shared_ptr<const qvn::cabi::CatalogSource> source;
};

/// @brief A session, with the sink the caller gave it, which the session holds for as long as it lives.
/// @details The relay is declared first, so that it is destroyed last: whatever the session writes while it ends still has a sink.
struct qvn_session {
    /// @brief Makes the handle of a session.
    /// @param made The session.
    /// @param relay The relay of the log, or null.
    qvn_session(qvntuner::Session made, std::shared_ptr<qvntuner::LogSink> relay) : log(std::move(relay)), session(std::move(made)) {}

    /// @brief The relay of the log, or null when the caller gave no function.
    std::shared_ptr<qvntuner::LogSink> log;
    /// @brief The session.
    qvntuner::Session session;
};

/// @brief The stream of a channel, with the sink of the session that opened it, which outlives the stream.
struct qvn_stream {
    /// @brief Makes the handle of a stream.
    /// @param made The stream.
    /// @param relay The relay of the log, or null.
    qvn_stream(qvntuner::ChannelStream made, std::shared_ptr<qvntuner::LogSink> relay) : log(std::move(relay)), stream(std::move(made)) {}

    /// @brief The relay of the log, or null.
    std::shared_ptr<qvntuner::LogSink> log;
    /// @brief The stream.
    qvntuner::ChannelStream stream;
};

/// @brief A list of texts.
struct qvn_strings {
    /// @brief The texts.
    std::vector<std::string> items;
};

/// @brief One text.
struct qvn_text {
    /// @brief The text.
    std::string text;
};

/// @brief The channels of a line-up with the components of each, made once and never changed.
struct qvn_channels {
    /// @brief The channels; the texts of the components point into them, so the vector is never resized after it is built.
    std::vector<qvntuner::Channel> channels;
    /// @brief The components of each channel, in the order of `channels`.
    std::vector<std::vector<qvn_component>> components;
};

/// @brief The logo of a service with its image, made once and never changed.
struct qvn_logo {
    /// @brief The logo; the record borrows its texts and its image.
    qvntuner::Logo logo;
};

/// @brief The state of a scan.
struct qvn_scan_report {
    /// @brief The state.
    qvntuner::ScanStatus status;
};

/// @brief What each channel shows now and what follows.
struct qvn_guide {
    /// @brief One entry for each channel.
    std::vector<qvntuner::ChannelGuide> entries;
};

/// @brief The plans of the plan table with what is known of each.
struct qvn_plans {
    /// @brief The plans; the texts of the records point into them, so the vector is never resized after it is built.
    std::vector<qvntuner::PlanInfo> items;
};

/// @brief The events of one channel in a window of time.
struct qvn_guide_events {
    /// @brief The events, ordered by start time; the texts of the records point into them.
    std::vector<qvntuner::GuideEvent> events;
};

/// @brief What each tuner measures.
struct qvn_signal {
    /// @brief One entry for each tuner.
    std::vector<std::optional<qvntuner::SignalReading>> readings;
};

/// @brief The devices of the machine.
struct qvn_devices {
    /// @brief The devices; the texts of the records point into them, so the vector is never resized after it is built.
    std::vector<qvntuner::Device> items;
};

/// @brief What holds each tuner.
struct qvn_tuners {
    /// @brief The tuners, in index order.
    std::vector<qvntuner::TunerOccupancy> items;
};

/// @brief The recording leases that are held.
struct qvn_leases {
    /// @brief The leases; the identifiers the records point to live in them.
    std::vector<qvntuner::RecordingLeaseInfo> items;
};

/// @brief A recording lease, with the sink of the session that made it, which outlives the lease.
struct qvn_lease {
    /// @brief Makes the handle of a lease.
    /// @param made The lease.
    /// @param relay The relay of the log, or null.
    qvn_lease(qvntuner::RecordingLease made, std::shared_ptr<qvntuner::LogSink> relay) : log(std::move(relay)), lease(std::move(made)) {}

    /// @brief The relay of the log, or null.
    std::shared_ptr<qvntuner::LogSink> log;
    /// @brief The lease.
    qvntuner::RecordingLease lease;
};

/// @brief The components a stream delivers, made once and never changed.
struct qvn_components {
    /// @brief The streams; the texts of the records point into them, so the vector is never resized after it is built.
    std::vector<qvntuner::Stream> streams;
    /// @brief The record of each stream, in the same order.
    std::vector<qvn_component> records;
};

/// @brief The connection of the callbacks of a caller to the events of a session.
struct qvn_subscription {
    /// @brief The functions of the caller; the subscription holds them too, and they outlive it by this handle.
    std::shared_ptr<qvn::cabi::CallbackSink> sink;
    /// @brief The connection; it is cancelled before the sink goes.
    qvntuner::Subscription subscription;
    /// @brief The relay of the log, or null.
    std::shared_ptr<qvntuner::LogSink> log;
};

/// @brief The pages a channel has sent, made once and never changed.
struct qvn_teletext_index {
    /// @brief The index.
    qvntuner::TeletextIndex index;
};

/// @brief One decoded teletext page, made once and never changed.
struct qvn_teletext_page {
    /// @brief The page.
    qvntuner::TeletextPage page;
};

/// @brief The connection of the function of a caller to the teletext of a channel.
struct qvn_teletext_subscription {
    /// @brief The function of the caller; the subscription holds it too, and it outlives it by this handle.
    std::shared_ptr<qvn::cabi::TeletextCallbackSink> sink;
    /// @brief The connection; it is cancelled before the sink goes.
    qvntuner::Subscription subscription;
    /// @brief The relay of the log, or null.
    std::shared_ptr<qvntuner::LogSink> log;
};

/// @brief The frontends of a session, with the sink of the session that they serve, which outlives them.
struct qvn_server {
    /// @brief Makes the handle of a server.
    /// @param made The frontends.
    /// @param relay The relay of the log, or null.
    qvn_server(qvntuner::Server made, std::shared_ptr<qvntuner::LogSink> relay) : log(std::move(relay)), server(std::move(made)) {}

    /// @brief The relay of the log, or null.
    std::shared_ptr<qvntuner::LogSink> log;
    /// @brief The frontends.
    qvntuner::Server server;
};