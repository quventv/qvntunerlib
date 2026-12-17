#include "application/teletext/lineup_teletext_pids.hpp"

#include <algorithm>

#include "domain/service_component.hpp"

namespace qvn::application::teletext {

namespace {

/// @brief Gives the PID of a teletext stream and nothing for any other kind.
class TeletextStreamPid final : public domain::ServiceComponentVisitor<std::optional<std::uint16_t>> {
public:
    /// @inheritdoc
    std::optional<std::uint16_t> visit(const domain::VideoComponent&) override { return std::nullopt; }

    /// @inheritdoc
    std::optional<std::uint16_t> visit(const domain::AudioComponent&) override { return std::nullopt; }

    /// @inheritdoc
    std::optional<std::uint16_t> visit(const domain::SubtitleComponent&) override { return std::nullopt; }

    /// @inheritdoc
    std::optional<std::uint16_t> visit(const domain::TeletextComponent& component) override { return component.pid(); }

    /// @inheritdoc
    std::optional<std::uint16_t> visit(const domain::DataComponent&) override { return std::nullopt; }
};

} // namespace

bool LineupTeletextPids::lists(std::uint32_t channel) const
{
    const auto services = lineup_.services();
    return std::ranges::any_of(services, [channel](const NumberedService& numbered) { return numbered.number == channel; });
}

bool LineupTeletextPids::described(std::uint32_t channel) const
{
    const auto services = lineup_.services();
    return std::ranges::any_of(services, [channel](const NumberedService& numbered) { return numbered.number == channel && numbered.service.details.components.has_value(); });
}

std::optional<std::uint16_t> LineupTeletextPids::pid_of(std::uint32_t channel) const
{
    for (const auto& numbered : lineup_.services()) {
        if (numbered.number != channel) { continue; }
        const auto& components = numbered.service.details.components;
        if (!components.has_value()) { return std::nullopt; }
        TeletextStreamPid reading;
        for (const auto& component : *components) {
            if (const auto pid = component->accept(reading)) { return pid; }
        }
        return std::nullopt;
    }
    return std::nullopt;
}

} // namespace qvn::application::teletext