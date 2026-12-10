#include "host/host_options.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <optional>
#include <set>

#include "application/carrier_grammar.hpp"
#include "application/european_band_plan.hpp"
#include "application/tuner.hpp"

namespace qvn::host {

namespace {

constexpr std::size_t longest_name = 64;
constexpr std::string_view emulated_carrier = "474000000";
constexpr std::uint16_t longest_guide_listen = 600;

/// @brief Parses an entire unsigned integer.
/// @tparam Number The unsigned result type.
/// @param text The input digits.
/// @param base The numeric base.
/// @return The number, or none for an invalid input.
template <typename Number>
[[nodiscard]] std::optional<Number> whole(std::string_view text, int base = 10)
{
    Number value{};
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value, base);
    if (text.empty() || parsed.ec != std::errc() || parsed.ptr != text.data() + text.size()) {
        return std::nullopt;
    }
    return value;
}

[[nodiscard]] bool is_ipv4(std::string_view text)
{
    int parts = 0;
    while (!text.empty()) {
        const std::size_t dot = text.find('.');
        const std::string_view part = text.substr(0, dot);
        const auto value = whole<std::uint16_t>(part);
        if (part.size() > 3 || !value || *value > 255) {
            return false;
        }
        ++parts;
        if (dot == std::string_view::npos) {
            return parts == 4;
        }
        text.remove_prefix(dot + 1);
    }
    return false;
}

/// @brief Holds what the arguments read so far have set.
struct Draft {
    HostOptions& options;
    bool& named_backend;
    std::vector<std::string>& carrier_specs;
};

/// @brief The code of a refused value; empty for a value its option does not take.
using ValueRefusal = std::string_view;

/// @brief Takes the value of one option into a draft.
using ValueReader = std::expected<void, ValueRefusal> (*)(Draft& draft, std::string_view value);

/// @brief Pairs an option that takes a value with what reads it.
struct ValueOption {
    std::string_view name;
    ValueReader read;
};

/// @brief Pairs a switch with the flag it sets and the state it sets it to.
struct Switch {
    std::string_view name;
    bool HostOptions::* flag;
    bool state;
};

/// @brief Takes a text that only has to be present.
/// @tparam Field The option the text is kept in.
template <std::string HostOptions::* Field>
[[nodiscard]] std::expected<void, ValueRefusal> read_text(Draft& draft, std::string_view value)
{
    if (value.empty()) { return std::unexpected(ValueRefusal{}); }
    draft.options.*Field = value;
    return {};
}

/// @brief Takes a port.
/// @tparam Field The option the port is kept in.
/// @tparam AdmitsZero Whether zero, which asks the system for a port, is a value here.
template <std::uint16_t HostOptions::* Field, bool AdmitsZero>
[[nodiscard]] std::expected<void, ValueRefusal> read_port(Draft& draft, std::string_view value)
{
    const auto port = whole<std::uint16_t>(value);
    if (!port || (!AdmitsZero && *port == 0)) { return std::unexpected(ValueRefusal{}); }
    draft.options.*Field = *port;
    return {};
}

constexpr std::array value_options{
    ValueOption{"--carrier", [](Draft& draft, std::string_view value) -> std::expected<void, ValueRefusal> {
        if (const auto parsed = application::CarrierGrammar::parse(value); !parsed) {
            return std::unexpected(application::code_of(parsed.error()));
        }
        draft.carrier_specs.emplace_back(value);
        return {};
    }},
    ValueOption{"--emulate", read_text<&HostOptions::emulate>},
    ValueOption{"--backend", [](Draft& draft, std::string_view value) -> std::expected<void, ValueRefusal> {
        const bool word = std::ranges::all_of(value, [](char each) { return each >= 'a' && each <= 'z'; });
        if (value.empty() || value.size() > longest_name || !word) { return std::unexpected(ValueRefusal{}); }
        draft.options.backend = value;
        draft.named_backend = true;
        return {};
    }},
    ValueOption{"--device", read_text<&HostOptions::device>},
    ValueOption{"--listen", [](Draft& draft, std::string_view value) -> std::expected<void, ValueRefusal> {
        if (!is_ipv4(value)) { return std::unexpected(ValueRefusal{}); }
        draft.options.listen = value;
        return {};
    }},
    ValueOption{"--port", read_port<&HostOptions::port, true>},
    ValueOption{"--api-port", read_port<&HostOptions::api_port, true>},
    ValueOption{"--guide-seconds", [](Draft& draft, std::string_view value) -> std::expected<void, ValueRefusal> {
        const auto seconds = whole<std::uint16_t>(value);
        if (!seconds || *seconds > longest_guide_listen) { return std::unexpected(ValueRefusal{}); }
        draft.options.guide_listen = std::chrono::seconds(*seconds);
        return {};
    }},
    ValueOption{"--device-id", [](Draft& draft, std::string_view value) -> std::expected<void, ValueRefusal> {
        const auto id = whole<std::uint32_t>(value, 16);
        // All ones is the discovery wildcard.
        if (value.size() != 8 || !id || *id == 0 || *id == 0xFFFFFFFF) { return std::unexpected(ValueRefusal{}); }
        draft.options.device_id = *id;
        return {};
    }},
    ValueOption{"--name", [](Draft& draft, std::string_view value) -> std::expected<void, ValueRefusal> {
        const bool plain = std::ranges::all_of(value, [](char each) { return each >= 0x20 && each < 0x7F && each != '"' && each != '\\'; });
        if (value.empty() || value.size() > longest_name || !plain) { return std::unexpected(ValueRefusal{}); }
        draft.options.name = value;
        return {};
    }},
    ValueOption{"--child", [](Draft& draft, std::string_view value) -> std::expected<void, ValueRefusal> {
        const auto parent = whole<std::uint32_t>(value);
        if (!parent || *parent == 0) { return std::unexpected(ValueRefusal{}); }
        draft.options.parent = *parent;
        return {};
    }},
    ValueOption{"--data", read_text<&HostOptions::data>},
    ValueOption{"--lock-wait-ms", [](Draft& draft, std::string_view value) -> std::expected<void, ValueRefusal> {
        const auto milliseconds = whole<std::uint32_t>(value);
        if (!milliseconds || *milliseconds == 0 || *milliseconds > application::maximum_lock_wait_ms) { return std::unexpected(ValueRefusal{}); }
        draft.options.lock_wait = std::chrono::milliseconds(*milliseconds);
        return {};
    }},
    ValueOption{"--satip-port", read_port<&HostOptions::satip_port, false>},
    ValueOption{"--satip-description-port", read_port<&HostOptions::satip_description_port, false>},
};

constexpr std::array switches{
    Switch{"--discovery", &HostOptions::discovery, true}, Switch{"--no-discovery", &HostOptions::discovery, false},
    Switch{"--verbose", &HostOptions::verbose, true}, Switch{"--no-verbose", &HostOptions::verbose, false},
    Switch{"--satip", &HostOptions::satip, true}, Switch{"--no-satip", &HostOptions::satip, false},
};

[[nodiscard]] bool known_option(std::string_view value)
{
    return std::ranges::contains(value_options, value, &ValueOption::name)
        || std::ranges::contains(switches, value, &Switch::name) || value == "--config";
}

[[nodiscard]] std::expected<void, std::string> apply(HostOptions& options, bool& named_backend,
    std::vector<std::string>& carrier_specs, std::span<const std::string_view> arguments, bool literal_values = false)
{
    Draft draft{options, named_backend, carrier_specs};
    for (std::size_t at = 0; at < arguments.size(); ++at) {
        const std::string_view option = arguments[at];
        if (const auto flag = std::ranges::find(switches, option, &Switch::name); flag != switches.end()) {
            options.*(flag->flag) = flag->state;
            continue;
        }
        const auto taking = std::ranges::find(value_options, option, &ValueOption::name);
        if (taking == value_options.end()) {
            return std::unexpected("unknown option");
        }
        if (at + 1 == arguments.size() || (!literal_values && known_option(arguments[at + 1]))) {
            return std::unexpected("missing value of " + std::string(option));
        }
        if (const auto taken = taking->read(draft, arguments[++at]); !taken) {
            return std::unexpected(taken.error().empty() ? "not a value of " + std::string(option)
                                                         : std::string(option) + ": " + std::string(taken.error()));
        }
    }

    return {};
}

[[nodiscard]] std::expected<HostOptions, std::string> finish(HostOptions options, bool named_backend, std::vector<std::string> carrier_specs)
{
    if (!options.emulate.empty() && !carrier_specs.empty()) {
        return std::unexpected("--emulate takes the place of --carrier");
    }
    if (!options.emulate.empty() && named_backend) {
        return std::unexpected("--emulate chooses the backend itself");
    }
    if (!options.emulate.empty()) {
        options.backend = "recording";
        options.device = options.emulate;
        // The recording is one multiplex: a nominal carrier names it.
        carrier_specs.emplace_back(emulated_carrier);
    }
    if (carrier_specs.empty()) {
        options.carrier_plan = std::make_shared<application::EuropeanBandPlan>();
    } else {
        auto plan = application::ExplicitCarrierPlan::parse(carrier_specs);
        if (!plan) { return std::unexpected("--carrier: " + std::string(application::code_of(plan.error()))); }
        options.carrier_plan = std::make_shared<application::ExplicitCarrierPlan>(std::move(*plan));
    }
    if (options.parent != 0) {
        options.listen = "127.0.0.1";
        options.discovery = false;
        options.satip = false;
        options.port = 0;
        options.api_port = 0;
    } else if (options.port == 0) {
        return std::unexpected("not a value of --port: 0");
    } else if (options.api_port == 0) {
        return std::unexpected("not a value of --api-port: 0");
    } else if (options.port == options.api_port) {
        return std::unexpected("--port and --api-port name one port");
    }
    if (options.satip && (options.satip_port == options.port || options.satip_port == options.api_port ||
        options.satip_description_port == options.port || options.satip_description_port == options.api_port ||
        options.satip_port == options.satip_description_port)) {
        return std::unexpected("SAT>IP ports must be distinct from each other and the HTTP ports");
    }
    return options;
}

constexpr std::size_t maximum_configuration_bytes = 65536;

[[nodiscard]] std::string_view trim(std::string_view value)
{
    const auto first = value.find_first_not_of(" \t\r");
    if (first == std::string_view::npos) {
        return {};
    }
    return value.substr(first, value.find_last_not_of(" \t\r") - first + 1);
}

} // namespace

std::expected<HostOptions, std::string> HostOptionsReader::read(std::span<const std::string_view> arguments) const
{
    return read(arguments, {});
}

std::expected<HostOptions, std::string> HostOptionsReader::read(std::span<const std::string_view> arguments, std::string_view configuration) const
{
    if (configuration.size() > maximum_configuration_bytes) {
        return std::unexpected("--config exceeds 65536 bytes");
    }
    HostOptions options;
    bool named_backend = false;
    std::vector<std::string> carrier_specs;
    std::set<std::string_view> keys;
    for (std::size_t line = 1; !configuration.empty(); ++line) {
        const auto end = configuration.find('\n');
        const auto entry = trim(configuration.substr(0, end));
        configuration.remove_prefix(end == std::string_view::npos ? configuration.size() : end + 1);
        if (entry.empty() || entry.starts_with('#')) {
            continue;
        }
        const auto prefix = "--config line " + std::to_string(line) + ": ";
        const auto separator = entry.find('=');
        if (separator == std::string_view::npos || entry.find('\0') != std::string_view::npos) {
            return std::unexpected(prefix + "expected key=value");
        }
        const auto key = trim(entry.substr(0, separator));
        const auto value = trim(entry.substr(separator + 1));
        if (!keys.insert(key).second && key != "carrier") {
            return std::unexpected(prefix + "duplicate key: " + std::string(key));
        }
        std::string option = "--" + std::string(key);
        std::vector<std::string_view> tokens;
        if (key == "discovery" || key == "verbose" || key == "satip") {
            if (value == "false") {
                option = "--no-" + std::string(key);
            } else if (value != "true") {
                return std::unexpected(prefix + option + " requires true or false");
            }
            tokens = {option};
        } else {
            tokens = {option, value};
        }
        if (const auto parsed = apply(options, named_backend, carrier_specs, tokens, true); !parsed) {
            return std::unexpected(prefix + parsed.error());
        }
    }

    // Validate source overrides before applying them to file values.
    HostOptions command;
    bool command_backend = false;
    std::vector<std::string> command_carriers;
    if (const auto parsed = apply(command, command_backend, command_carriers, arguments); !parsed) {
        return std::unexpected(parsed.error());
    }
    if (!command_carriers.empty() || !command.emulate.empty()) {
        carrier_specs.clear();
        options.emulate.clear();
        if (!command.emulate.empty()) {
            named_backend = false;
        }
    }
    if (const auto parsed = apply(options, named_backend, carrier_specs, arguments); !parsed) {
        return std::unexpected(parsed.error());
    }
    return finish(std::move(options), named_backend, std::move(carrier_specs));
}

std::expected<HostOptions, std::string> HostOptionsReader::read_with_file(std::span<const std::string_view> arguments) const
{
    std::vector<std::string_view> command;
    std::optional<std::string> file;
    for (std::size_t at = 0; at < arguments.size(); ++at) {
        if (arguments[at] != "--config") {
            command.push_back(arguments[at]);
        } else {
            if (file) {
                return std::unexpected("duplicate --config");
            }
            if (at + 1 == arguments.size() || arguments[at + 1].empty() || known_option(arguments[at + 1])) {
                return std::unexpected("missing value of --config");
            }
            file = arguments[++at];
        }
    }
    if (!file) {
        return read(command);
    }
    std::error_code file_error;
    if (!std::filesystem::is_regular_file(*file, file_error)) {
        return std::unexpected("--config is not a readable regular file");
    }
    std::ifstream input(*file, std::ios::binary);
    if (!input) {
        return std::unexpected("--config cannot open");
    }
    std::string contents(maximum_configuration_bytes + 1, '\0');
    input.read(contents.data(), static_cast<std::streamsize>(contents.size()));
    contents.resize(static_cast<std::size_t>(input.gcount()));
    if (input.bad() || (!input.eof() && input.fail())) {
        return std::unexpected("--config cannot read");
    }
    return read(command, contents);
}

} // namespace qvn::host
