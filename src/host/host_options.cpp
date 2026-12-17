#include "host/host_options.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <concepts>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <set>

#include "application/carrier_grammar.hpp"
#include "application/band_plan_registry.hpp"
#include "application/tuner.hpp"

namespace qvn::host {

namespace {

/// @brief The most characters of a name of a backend or of the device.
constexpr std::size_t longest_name = 64;
/// @brief The nominal carrier that names a recording.
constexpr std::string_view emulated_carrier = "474000000";
/// @brief The plan a host scans when it names none.
constexpr std::string_view default_plan = "europe";
/// @brief The most seconds each carrier is listened to for its guide.
constexpr std::uint16_t longest_guide_listen = 600;
/// @brief The parts of an IPv4 address.
constexpr int ipv4_parts = 4;
/// @brief The most digits of a part of an IPv4 address.
constexpr std::size_t longest_ipv4_part = 3;
/// @brief The hexadecimal digits of a device identifier.
constexpr std::size_t device_id_digits = 8;
/// @brief The identifier the discovery asks every device with.
constexpr std::uint32_t discovery_wildcard = 0xFFFFFFFF;
/// @brief The first printable ASCII character.
constexpr char first_printable = 0x20;
/// @brief The first ASCII character after the printable ones.
constexpr char delete_character = 0x7F;

/// @brief Parses an entire unsigned integer.
/// @tparam Number The unsigned result type.
/// @param text The input digits.
/// @param base The numeric base.
/// @return The number, or none for an invalid input.
template <std::integral Number>
[[nodiscard]] std::optional<Number> whole(std::string_view text, int base = 10)
{
    Number value{};
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value, base);
    if (text.empty() || parsed.ec != std::errc() || parsed.ptr != text.data() + text.size()) {
        return std::nullopt;
    }
    return value;
}

/// @brief Tells whether a text is an IPv4 address in dotted decimal.
/// @param text The text.
/// @return `true` for four numbers from 0 to 255 with no leading zero, which a resolver may read as octal; otherwise, `false`.
[[nodiscard]] bool is_ipv4(std::string_view text)
{
    int parts = 0;
    while (!text.empty()) {
        const std::size_t dot = text.find('.');
        const std::string_view part = text.substr(0, dot);
        const auto value = whole<std::uint16_t>(part);
        if (part.size() > longest_ipv4_part || !value || *value > std::numeric_limits<std::uint8_t>::max()) {
            return false;
        }
        if (part.size() > 1 && part.front() == '0') {
            return false;
        }
        ++parts;
        if (dot == std::string_view::npos) {
            return parts == ipv4_parts;
        }
        text.remove_prefix(dot + 1);
    }
    return false;
}

/// @brief Says whether anything named the backend or the host takes the one it was built with.
enum class BackendChoice {
    /// @brief Nothing named a backend.
    unnamed,
    /// @brief `--backend` named one.
    named,
};

/// @brief Holds what the arguments read so far have set.
struct Draft {
    /// @brief The options read so far.
    HostOptions& options;
    /// @brief Whether a backend was named.
    BackendChoice& backend_choice;
    /// @brief The carriers named so far.
    std::vector<std::string>& carrier_specs;
};

/// @brief The code of a refused value; empty for a value its option does not take.
using ValueRefusal = std::string_view;

/// @brief Takes the value of one option into a draft.
using ValueReader = std::expected<void, ValueRefusal> (*)(Draft& draft, std::string_view value);

/// @brief Pairs an option that takes a value with what reads it.
struct ValueOption {
    /// @brief The option, with its dashes.
    std::string_view name;
    /// @brief Reads its value.
    ValueReader read;
};

/// @brief Pairs a switch with the flag it sets and the state it sets it to.
struct Switch {
    /// @brief The switch, with its dashes.
    std::string_view name;
    /// @brief The flag it sets.
    bool HostOptions::* flag;
    /// @brief The state it sets the flag to.
    bool state;
};

/// @brief Takes a text that only has to be present.
/// @tparam Field The option the text is kept in.
/// @param draft The draft.
/// @param value The value.
/// @return Nothing, or the refusal of an empty text.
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
/// @param draft The draft.
/// @param value The value.
/// @return Nothing, or the refusal of a value that is no port.
template <std::uint16_t HostOptions::* Field, bool AdmitsZero>
[[nodiscard]] std::expected<void, ValueRefusal> read_port(Draft& draft, std::string_view value)
{
    const auto port = whole<std::uint16_t>(value);
    if (!port || (!AdmitsZero && *port == 0)) { return std::unexpected(ValueRefusal{}); }
    draft.options.*Field = *port;
    return {};
}

/// @brief The options that take a value.
constexpr std::array value_options{
    ValueOption{"--carrier", [](Draft& draft, std::string_view value) -> std::expected<void, ValueRefusal> {
        if (const auto parsed = application::CarrierGrammar::parse(value); !parsed) {
            return std::unexpected(application::code_of(parsed.error()));
        }
        draft.carrier_specs.emplace_back(value);
        return {};
    }},
    ValueOption{"--emulate", read_text<&HostOptions::emulate>},
    ValueOption{"--plan", read_text<&HostOptions::plan>},
    ValueOption{"--plan-file", read_text<&HostOptions::plan_file>},
    ValueOption{"--device-quirks", read_text<&HostOptions::quirks_file>},
    ValueOption{"--backend", [](Draft& draft, std::string_view value) -> std::expected<void, ValueRefusal> {
        const bool word = std::ranges::all_of(value, [](char each) { return each >= 'a' && each <= 'z'; });
        if (value.empty() || value.size() > longest_name || !word) { return std::unexpected(ValueRefusal{}); }
        draft.options.backend = value;
        draft.backend_choice = BackendChoice::named;
        return {};
    }},
    ValueOption{"--device", [](Draft& draft, std::string_view value) -> std::expected<void, ValueRefusal> {
        if (value.empty()) { return std::unexpected(ValueRefusal{}); }
        draft.options.device = value;
        draft.options.device_named = true;
        return {};
    }},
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
        if (value.size() != device_id_digits || !id || *id == 0 || *id == discovery_wildcard) { return std::unexpected(ValueRefusal{}); }
        draft.options.device_id = *id;
        return {};
    }},
    ValueOption{"--name", [](Draft& draft, std::string_view value) -> std::expected<void, ValueRefusal> {
        const bool plain = std::ranges::all_of(value, [](char each) { return each >= first_printable && each < delete_character && each != '"' && each != '\\'; });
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

/// @brief The switches.
constexpr std::array switches{
    Switch{"--discovery", &HostOptions::discovery, true}, Switch{"--no-discovery", &HostOptions::discovery, false},
    Switch{"--verbose", &HostOptions::verbose, true}, Switch{"--no-verbose", &HostOptions::verbose, false},
    Switch{"--satip", &HostOptions::satip, true}, Switch{"--no-satip", &HostOptions::satip, false},
    Switch{"--rescan", &HostOptions::rescan, true}, Switch{"--no-rescan", &HostOptions::rescan, false},
};

/// @brief Tells whether a word is an option of the host.
/// @param value The word.
/// @return `true` for an option or a switch or `--config`; otherwise, `false`.
[[nodiscard]] bool known_option(std::string_view value)
{
    return std::ranges::contains(value_options, value, &ValueOption::name)
        || std::ranges::contains(switches, value, &Switch::name) || value == "--config";
}

/// @brief Applies arguments to options.
/// @param options The options.
/// @param backend_choice Whether a backend was named.
/// @param carrier_specs The carriers named.
/// @param arguments The arguments.
/// @param literal_values Whether a value that looks like an option is a value.
/// @return Nothing, or the refusal naming the option.
[[nodiscard]] std::expected<void, std::string> apply(HostOptions& options, BackendChoice& backend_choice,
    std::vector<std::string>& carrier_specs, std::span<const std::string_view> arguments, bool literal_values = false)
{
    Draft draft{options, backend_choice, carrier_specs};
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

/// @brief Holds what the arguments and the configuration said before it is checked as a whole.
struct Collected {
    /// @brief The options.
    HostOptions options;
    /// @brief Whether a backend was named.
    BackendChoice backend_choice = BackendChoice::unnamed;
    /// @brief The carriers named.
    std::vector<std::string> carrier_specs;
};

/// @brief Reads the plan table of the host: the compiled one, or the text of `--plan-file`.
/// @param table The text of the file, or nothing for the compiled table.
/// @return The registry, or the refusal naming the code and the line.
[[nodiscard]] std::expected<application::BandPlanRegistry, std::string> plans_of(std::optional<std::string_view> table)
{
    if (!table) { return application::BandPlanRegistry::embedded(); }
    auto parsed = application::BandPlanRegistry::parse(*table);
    if (parsed) { return std::move(*parsed); }
    const auto line = parsed.error().line == 0 ? std::string() : " at line " + std::to_string(parsed.error().line);
    return std::unexpected("--plan-file: " + std::string(application::code_of(parsed.error().error)) + line);
}

/// @brief Reads the quirk table of the host: none, or the text of `--device-quirks`.
/// @param table The text of the file, or nothing for no table.
/// @return The table, nothing for no file, or the refusal naming the code and the line.
[[nodiscard]] std::expected<std::shared_ptr<const application::DeviceQuirkTable>, std::string> quirks_of(std::optional<std::string_view> table)
{
    if (!table) { return std::shared_ptr<const application::DeviceQuirkTable>{}; }
    auto parsed = application::DeviceQuirkReader().read(*table);
    if (parsed) { return std::make_shared<const application::DeviceQuirkTable>(std::move(*parsed)); }
    const auto line = parsed.error().line == 0 ? std::string() : " at line " + std::to_string(parsed.error().line);
    return std::unexpected("--device-quirks: " + std::string(application::code_of(parsed.error().fault)) + line);
}

/// @brief Settles the quirks laid over the probe: the table `--device-quirks` names, or none.
/// @param options The options.
/// @param quirk_table The text of the file, or nothing.
/// @return Nothing, or the refusal of the file or of the table.
[[nodiscard]] std::expected<void, std::string> settle_quirks(HostOptions& options, std::optional<std::string_view> quirk_table)
{
    if (options.quirks_file.empty() != !quirk_table.has_value()) { return std::unexpected("--device-quirks cannot read"); }
    auto quirks = quirks_of(quirk_table);
    if (!quirks) { return std::unexpected(quirks.error()); }
    options.quirks = std::move(*quirks);
    return {};
}

/// @brief Settles `--emulate`, which takes the place of the carriers and of the backend.
/// @param options The options.
/// @param carrier_specs The carriers named.
/// @param backend_choice Whether a backend was named.
/// @return Nothing, or the refusal when it is asked beside a carrier or a named backend.
[[nodiscard]] std::expected<void, std::string> settle_emulation(HostOptions& options, std::vector<std::string>& carrier_specs, BackendChoice backend_choice)
{
    if (options.emulate.empty()) { return {}; }
    if (!carrier_specs.empty()) { return std::unexpected("--emulate takes the place of --carrier"); }
    if (backend_choice == BackendChoice::named) { return std::unexpected("--emulate chooses the backend itself"); }
    options.backend = "recording";
    options.device = options.emulate;
    options.device_named = true;
    // The recording is one multiplex: a nominal carrier names it.
    carrier_specs.emplace_back(emulated_carrier);
    return {};
}

/// @brief Reads the plan table and chooses the carriers the host scans: the plan named, or the carriers listed.
/// @param options The options.
/// @param carrier_specs The carriers named.
/// @param plan_table The text of the file, or nothing.
/// @return Nothing, or the refusal of the table, the plan or the carriers.
[[nodiscard]] std::expected<void, std::string> choose_carriers(HostOptions& options, const std::vector<std::string>& carrier_specs,
    std::optional<std::string_view> plan_table)
{
    if (options.plan_file.empty() != !plan_table.has_value()) { return std::unexpected("--plan-file cannot read"); }
    auto plans = plans_of(plan_table);
    if (!plans) { return std::unexpected(plans.error()); }
    options.plans = std::make_shared<const application::BandPlanRegistry>(std::move(*plans));
    if (carrier_specs.empty()) {
        auto plan = options.plans->make(options.plan.empty() ? default_plan : std::string_view(options.plan));
        if (!plan) { return std::unexpected("--plan: " + std::string(application::code_of(plan.error()))); }
        options.carrier_plan = std::move(*plan);
        return {};
    }
    auto plan = application::ExplicitCarrierPlan::parse(carrier_specs);
    if (!plan) { return std::unexpected("--carrier: " + std::string(application::code_of(plan.error()))); }
    options.carrier_plan = std::make_shared<application::ExplicitCarrierPlan>(std::move(*plan));
    return {};
}

/// @brief Settles the ports: a child host takes free ones on loopback, any other must name distinct ones.
/// @param options The options.
/// @return Nothing, or the refusal naming the port.
[[nodiscard]] std::expected<void, std::string> settle_ports(HostOptions& options)
{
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
    return {};
}

/// @brief Checks what was collected as a whole.
/// @param collected What the arguments and the configuration said.
/// @param plan_table The text of the file of `--plan-file`, or nothing.
/// @param quirk_table The text of the file of `--device-quirks`, or nothing.
/// @return The options, or the refusal.
[[nodiscard]] std::expected<HostOptions, std::string> finish(Collected collected, std::optional<std::string_view> plan_table,
    std::optional<std::string_view> quirk_table)
{
    auto& options = collected.options;
    if (const auto settled = settle_emulation(options, collected.carrier_specs, collected.backend_choice); !settled) { return std::unexpected(settled.error()); }
    if (!options.plan.empty() && !collected.carrier_specs.empty()) { return std::unexpected("--plan takes the place of --carrier and --emulate"); }
    if (const auto chosen = choose_carriers(options, collected.carrier_specs, plan_table); !chosen) { return std::unexpected(chosen.error()); }
    if (const auto settled = settle_quirks(options, quirk_table); !settled) { return std::unexpected(settled.error()); }
    if (const auto settled = settle_ports(options); !settled) { return std::unexpected(settled.error()); }
    return std::move(options);
}

/// @brief The most bytes of a configuration.
constexpr std::size_t maximum_configuration_bytes = 65536;

/// @brief Reads a file of the host up to a limit.
/// @param file The path.
/// @param limit The most bytes read; one more is read to tell a longer file.
/// @param option The option that named the file, for the refusal.
/// @return The contents, at most `limit + 1` bytes, or the refusal.
[[nodiscard]] std::expected<std::string, std::string> contents_of(const std::string& file, std::size_t limit, std::string_view option)
{
    std::error_code file_error;
    if (!std::filesystem::is_regular_file(file, file_error)) {
        return std::unexpected(std::string(option) + " is not a readable regular file");
    }
    std::ifstream input(file, std::ios::binary);
    if (!input) {
        return std::unexpected(std::string(option) + " cannot open");
    }
    std::string contents(limit + 1, '\0');
    input.read(contents.data(), static_cast<std::streamsize>(contents.size()));
    contents.resize(static_cast<std::size_t>(input.gcount()));
    if (input.bad() || (!input.eof() && input.fail())) {
        return std::unexpected(std::string(option) + " cannot read");
    }
    return contents;
}

/// @brief Cuts the blanks off both ends of a text.
/// @param value The text.
/// @return The text without them.
[[nodiscard]] std::string_view trim(std::string_view value)
{
    const auto first = value.find_first_not_of(" \t\r");
    if (first == std::string_view::npos) {
        return {};
    }
    return value.substr(first, value.find_last_not_of(" \t\r") - first + 1);
}

/// @brief Applies one line of the configuration as the option it stands for.
/// @param options The options.
/// @param backend_choice Whether a backend was named.
/// @param carrier_specs The carriers named.
/// @param key The key of the line.
/// @param value The value of the line.
/// @return Nothing, or the refusal, which the caller prefixes with the line.
[[nodiscard]] std::expected<void, std::string> apply_entry(HostOptions& options, BackendChoice& backend_choice, std::vector<std::string>& carrier_specs,
    std::string_view key, std::string_view value)
{
    std::string option = "--" + std::string(key);
    std::vector<std::string_view> tokens;
    if (key == "discovery" || key == "verbose" || key == "satip" || key == "rescan") {
        if (value == "false") {
            option = "--no-" + std::string(key);
        } else if (value != "true") {
            return std::unexpected(option + " requires true or false");
        }
        tokens = {option};
    } else {
        tokens = {option, value};
    }
    return apply(options, backend_choice, carrier_specs, tokens, true);
}

/// @brief Reads the configuration text, one `key=value` line at a time.
/// @param configuration The text.
/// @param options The options.
/// @param backend_choice Whether a backend was named.
/// @param carrier_specs The carriers named.
/// @return Nothing, or the refusal naming the line.
[[nodiscard]] std::expected<void, std::string> read_configuration(std::string_view configuration, HostOptions& options, BackendChoice& backend_choice,
    std::vector<std::string>& carrier_specs)
{
    std::set<std::string_view> keys;
    for (std::size_t line = 1; !configuration.empty(); ++line) {
        const auto end = configuration.find('\n');
        const auto entry = trim(configuration.substr(0, end));
        configuration.remove_prefix(end == std::string_view::npos ? configuration.size() : end + 1);
        if (entry.empty() || entry.starts_with('#')) { continue; }
        const auto prefix = "--config line " + std::to_string(line) + ": ";
        const auto separator = entry.find('=');
        if (separator == std::string_view::npos || entry.contains('\0')) { return std::unexpected(prefix + "expected key=value"); }
        const auto key = trim(entry.substr(0, separator));
        if (!keys.insert(key).second && key != "carrier") { return std::unexpected(prefix + "duplicate key: " + std::string(key)); }
        if (const auto parsed = apply_entry(options, backend_choice, carrier_specs, key, trim(entry.substr(separator + 1))); !parsed) {
            return std::unexpected(prefix + parsed.error());
        }
    }
    return {};
}

/// @brief Applies the arguments over what the configuration said.
/// @details They are validated alone first; carriers or an emulation among them take the place of the ones the file named.
/// @param arguments The arguments.
/// @param options The options.
/// @param backend_choice Whether a backend was named.
/// @param carrier_specs The carriers named.
/// @return Nothing, or the refusal.
[[nodiscard]] std::expected<void, std::string> override_with_arguments(std::span<const std::string_view> arguments, HostOptions& options,
    BackendChoice& backend_choice, std::vector<std::string>& carrier_specs)
{
    HostOptions command;
    BackendChoice command_backend = BackendChoice::unnamed;
    std::vector<std::string> command_carriers;
    if (const auto parsed = apply(command, command_backend, command_carriers, arguments); !parsed) { return std::unexpected(parsed.error()); }
    if (!command_carriers.empty() || !command.emulate.empty()) {
        carrier_specs.clear();
        options.emulate.clear();
        if (!command.emulate.empty()) { backend_choice = BackendChoice::unnamed; }
    }
    return apply(options, backend_choice, carrier_specs, arguments);
}

/// @brief Applies the configuration text, then the arguments over it.
/// @param arguments Arguments without --config.
/// @param configuration Key=value text.
/// @return What was said, or a named refusal.
[[nodiscard]] std::expected<Collected, std::string> collect(std::span<const std::string_view> arguments, std::string_view configuration)
{
    if (configuration.size() > maximum_configuration_bytes) { return std::unexpected("--config exceeds 65536 bytes"); }
    Collected collected;
    if (const auto read = read_configuration(configuration, collected.options, collected.backend_choice, collected.carrier_specs); !read) {
        return std::unexpected(read.error());
    }
    if (const auto applied = override_with_arguments(arguments, collected.options, collected.backend_choice, collected.carrier_specs); !applied) {
        return std::unexpected(applied.error());
    }
    return collected;
}

} // namespace

std::expected<HostOptions, std::string> HostOptionsReader::read(std::span<const std::string_view> arguments) const
{
    return read(arguments, {});
}

std::vector<std::string_view> HostOptionsReader::option_names() const
{
    std::vector<std::string_view> names;
    names.reserve(value_options.size() + switches.size() + 1);
    for (const auto& option : value_options) { names.push_back(option.name); }
    for (const auto& flag : switches) { names.push_back(flag.name); }
    names.emplace_back("--config");
    return names;
}

std::expected<HostOptions, std::string> HostOptionsReader::read(std::span<const std::string_view> arguments, std::string_view configuration,
    std::optional<std::string_view> plan_table, std::optional<std::string_view> quirk_table) const
{
    auto collected = collect(arguments, configuration);
    if (!collected) { return std::unexpected(collected.error()); }
    return finish(std::move(*collected), plan_table, quirk_table);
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
    std::string configuration;
    if (file) {
        auto contents = contents_of(*file, maximum_configuration_bytes, "--config");
        if (!contents) { return std::unexpected(contents.error()); }
        configuration = std::move(*contents);
    }
    auto collected = collect(command, configuration);
    if (!collected) { return std::unexpected(collected.error()); }
    std::optional<std::string> plan_table;
    if (!collected->options.plan_file.empty()) {
        auto table = contents_of(collected->options.plan_file, application::BandPlanRegistry::max_text_bytes, "--plan-file");
        if (!table) { return std::unexpected(table.error()); }
        plan_table = std::move(*table);
    }
    std::optional<std::string> quirk_table;
    if (!collected->options.quirks_file.empty()) {
        auto table = contents_of(collected->options.quirks_file, application::DeviceQuirkReader::max_text_bytes, "--device-quirks");
        if (!table) { return std::unexpected(table.error()); }
        quirk_table = std::move(*table);
    }
    return finish(std::move(*collected), plan_table ? std::optional<std::string_view>(*plan_table) : std::nullopt,
        quirk_table ? std::optional<std::string_view>(*quirk_table) : std::nullopt);
}

} // namespace qvn::host
