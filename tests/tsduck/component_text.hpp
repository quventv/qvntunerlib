#pragma once

#include <memory>
#include <string>
#include <vector>

#include "domain/service_component.hpp"
#include "domain/service_details.hpp"

namespace qvn::testing {

/// @brief Names a component in one line, so a case compares whole components.
class ComponentText final : public domain::ServiceComponentVisitor<std::string> {
public:
    /// @inheritdoc
    std::string visit(const domain::VideoComponent& component) override
    {
        return "video " + number(component.pid()) + " " + number(static_cast<int>(component.codec()));
    }

    /// @inheritdoc
    std::string visit(const domain::AudioComponent& component) override
    {
        return "audio " + number(component.pid()) + " " + number(static_cast<int>(component.codec())) + " " + component.language().text() +
            " " + number(static_cast<int>(component.purpose()));
    }

    /// @inheritdoc
    std::string visit(const domain::SubtitleComponent& component) override
    {
        return "subtitle " + number(component.pid()) + " " + component.language().text() + " " + number(static_cast<int>(component.style())) +
            " " + number(component.composition_page()) + " " + number(component.ancillary_page());
    }

    /// @inheritdoc
    std::string visit(const domain::TeletextComponent& component) override
    {
        return "teletext " + number(component.pid()) + " " + component.language().text() + " " + number(static_cast<int>(component.purpose())) +
            " " + number(component.page());
    }

    /// @inheritdoc
    std::string visit(const domain::DataComponent& component) override
    {
        return "data " + number(component.pid()) + " " + number(component.stream_type());
    }

    /// @brief Names every component of a service, one line each.
    /// @param details The description of the service.
    /// @return The lines, none when its streams were never read.
    [[nodiscard]] std::vector<std::string> of(const domain::ServiceDetails& details)
    {
        std::vector<std::string> listed;
        for (const auto& component : details.components.value_or(std::vector<std::shared_ptr<const domain::ServiceComponent>>{})) {
            listed.push_back(component->accept(*this));
        }
        return listed;
    }

private:
    /// @brief Writes a number.
    /// @param value The number.
    /// @return Its digits.
    static std::string number(int value) { return std::to_string(value); }
};

} // namespace qvn::testing
