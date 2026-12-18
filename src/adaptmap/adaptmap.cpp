#include "lumen/adaptmap/adaptmap.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <tuple>
#include <utility>

namespace lumen::adaptmap {
namespace {

std::string kind_name(Kind kind) {
    switch (kind) {
        case Kind::enttec_open: return "enttec_open";
        case Kind::enttec_pro: return "enttec_pro";
        case Kind::ftdi: return "ftdi";
        case Kind::udmx: return "udmx";
        case Kind::serial: return "serial";
        case Kind::artnet: return "artnet";
        case Kind::sacn: return "sacn";
        case Kind::virtual_demo: return "virtual_demo";
    }
    return {};
}

std::optional<Kind> parse_kind(std::string_view value) {
    for (Kind kind : {Kind::enttec_open, Kind::enttec_pro, Kind::ftdi,
                      Kind::udmx, Kind::serial, Kind::artnet, Kind::sacn,
                      Kind::virtual_demo}) {
        if (kind_name(kind) == value) return kind;
    }
    return std::nullopt;
}

std::string mode_name(MergeMode mode) {
    if (mode == MergeMode::htp) return "htp";
    if (mode == MergeMode::ltp) return "ltp";
    return {};
}

std::optional<MergeMode> parse_mode(std::string_view value) {
    if (value == "htp") return MergeMode::htp;
    if (value == "ltp") return MergeMode::ltp;
    return std::nullopt;
}

template <typename T>
bool parse_number(std::string_view value, T& result) {
    if (value.empty()) return false;
    T parsed{};
    const auto [end, error] =
        std::from_chars(value.data(), value.data() + value.size(), parsed);
    if (error != std::errc{} || end != value.data() + value.size()) return false;
    result = parsed;
    return true;
}

std::string escape(std::string_view value) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string result;
    for (unsigned char c : value) {
        const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                           (c >= '0' && c <= '9') || c == '-' || c == '_' ||
                           c == '.' || c == '~';
        if (plain) {
            result.push_back(static_cast<char>(c));
        } else {
            result.push_back('%');
            result.push_back(hex[c >> 4]);
            result.push_back(hex[c & 15]);
        }
    }
    return result;
}

int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool unescape(std::string_view value, std::string& result) {
    result.clear();
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] != '%') {
            result.push_back(value[i]);
            continue;
        }
        if (i + 2 >= value.size()) return false;
        const int hi = hex_value(value[i + 1]);
        const int lo = hex_value(value[i + 2]);
        if (hi < 0 || lo < 0) return false;
        result.push_back(static_cast<char>((hi << 4) | lo));
        i += 2;
    }
    return true;
}

std::vector<std::string_view> fields(std::string_view line) {
    std::vector<std::string_view> result;
    std::size_t start = 0;
    while (true) {
        const auto end = line.find('|', start);
        result.push_back(line.substr(
            start, end == std::string_view::npos ? end : end - start));
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    return result;
}

template <typename T>
void sort_unique(std::vector<T>& values) {
    std::sort(values.begin(), values.end());
    values.erase(std::unique(values.begin(), values.end()), values.end());
}

bool same_route(const Mapping& a, const Mapping& b) {
    return a.show_universe == b.show_universe &&
           a.adapter_id == b.adapter_id && a.adapter_port == b.adapter_port;
}

bool mapping_shape_valid(const Mapping& mapping) {
    return !mapping.adapter_id.empty() && !mapping.adapter_port.empty() &&
           (mapping.merge_mode == MergeMode::htp ||
            mapping.merge_mode == MergeMode::ltp);
}

bool mapping_less(const Mapping& a, const Mapping& b) {
    return std::tie(a.show_universe, a.adapter_id, a.adapter_port, a.priority,
                    a.merge_mode) <
           std::tie(b.show_universe, b.adapter_id, b.adapter_port, b.priority,
                    b.merge_mode);
}

std::string lower_ascii(std::string_view value) {
    std::string result(value);
    for (char& c : result) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return result;
}

bool contains_text(std::string_view value, std::string_view needle) {
    return lower_ascii(value).find(needle) != std::string::npos;
}

bool parse_mapping(const std::vector<std::string_view>& row,
                   std::size_t offset, Mapping& mapping) {
    if (row.size() < offset + 5) return false;
    std::string adapter_id;
    std::string port;
    std::uint16_t universe = 0;
    int priority = 0;
    if (!parse_number(row[offset], universe) ||
        !unescape(row[offset + 1], adapter_id) ||
        !unescape(row[offset + 2], port) ||
        !parse_number(row[offset + 3], priority)) {
        return false;
    }
    const auto mode = parse_mode(row[offset + 4]);
    if (!mode) return false;
    mapping = {universe, std::move(adapter_id), std::move(port), priority, *mode};
    return mapping_shape_valid(mapping);
}

}  // namespace

bool Registry::add_adapter(Adapter adapter) {
    if (adapter.id.empty() || kind_name(adapter.kind).empty()) return false;
    sort_unique(adapter.ports);
    sort_unique(adapter.universes_supported);
    return adapters_.emplace(adapter.id, std::move(adapter)).second;
}

bool Registry::remove_adapter(std::string_view id) {
    const auto found = adapters_.find(id);
    if (found == adapters_.end()) return false;
    if (found->second.connected) fail_safe_blackout_ = true;
    adapters_.erase(std::string(id));
    mappings_.erase(
        std::remove_if(mappings_.begin(), mappings_.end(),
                       [id](const Mapping& mapping) {
                           return mapping.adapter_id == id;
                       }),
        mappings_.end());
    return true;
}

bool Registry::set_connected(std::string_view id, bool connected) {
    const auto found = adapters_.find(id);
    if (found == adapters_.end()) return false;
    if (found->second.connected && !connected) {
        ++found->second.diagnostics.disconnects;
        fail_safe_blackout_ = true;
    }
    found->second.connected = connected;
    return true;
}

bool Registry::set_output_enabled(std::string_view id, bool enabled) {
    const auto found = adapters_.find(id);
    if (found == adapters_.end()) return false;
    found->second.output_enabled = enabled;
    return true;
}

bool Registry::record_frame(std::string_view id, bool accepted) {
    const auto found = adapters_.find(id);
    if (found == adapters_.end()) return false;
    if (accepted) {
        ++found->second.diagnostics.frames_processed;
    } else {
        ++found->second.diagnostics.frames_dropped;
    }
    return true;
}

bool Registry::mapping_valid(const Mapping& mapping) const {
    if (!mapping_shape_valid(mapping)) return false;
    const auto adapter = adapters_.find(mapping.adapter_id);
    if (adapter == adapters_.end()) return false;
    const auto& value = adapter->second;
    return std::find(value.ports.begin(), value.ports.end(),
                     mapping.adapter_port) != value.ports.end() &&
           std::find(value.universes_supported.begin(),
                     value.universes_supported.end(),
                     mapping.show_universe) != value.universes_supported.end();
}

bool Registry::add_mapping(Mapping mapping) {
    if (!mapping_valid(mapping) ||
        std::any_of(mappings_.begin(), mappings_.end(),
                    [&mapping](const Mapping& existing) {
                        return same_route(existing, mapping);
                    })) {
        return false;
    }
    mappings_.push_back(std::move(mapping));
    std::sort(mappings_.begin(), mappings_.end(), mapping_less);
    return true;
}

bool Registry::add_preset(Preset preset) {
    if (preset.id.empty()) return false;
    std::sort(preset.mappings.begin(), preset.mappings.end(), mapping_less);
    for (std::size_t i = 0; i < preset.mappings.size(); ++i) {
        if (!mapping_shape_valid(preset.mappings[i])) return false;
        for (std::size_t j = 0; j < i; ++j) {
            if (same_route(preset.mappings[i], preset.mappings[j])) return false;
        }
    }
    return presets_.emplace(preset.id, std::move(preset)).second;
}

bool Registry::apply_preset(std::string_view id) {
    const auto preset = presets_.find(id);
    if (preset == presets_.end()) return false;
    auto combined = mappings_;
    for (const auto& mapping : preset->second.mappings) {
        if (!mapping_valid(mapping) ||
            std::any_of(combined.begin(), combined.end(),
                        [&mapping](const Mapping& existing) {
                            return same_route(existing, mapping);
                        })) {
            return false;
        }
        combined.push_back(mapping);
    }
    std::sort(combined.begin(), combined.end(), mapping_less);
    mappings_ = std::move(combined);
    return true;
}

bool Registry::add_template(AdapterTemplate value) {
    if (value.id.empty() ||
        (value.kind && kind_name(*value.kind).empty())) {
        return false;
    }
    return templates_.emplace(value.id, std::move(value)).second;
}

TemplateValidation Registry::check_template(
    std::string_view template_id, std::string_view adapter_id) const {
    TemplateValidation result;
    const auto expected = templates_.find(template_id);
    if (expected == templates_.end()) {
        result.failed.push_back("template");
        return result;
    }
    const auto actual = adapters_.find(adapter_id);
    if (actual == adapters_.end()) {
        result.missing.push_back("adapter");
        return result;
    }
    if (expected->second.kind && *expected->second.kind != actual->second.kind) {
        result.failed.push_back("kind");
    }
    for (const auto& [key, value] : expected->second.required_tags) {
        const auto tag = actual->second.tags.find(key);
        if (tag == actual->second.tags.end()) {
            result.missing.push_back(key);
        } else if (tag->second != value) {
            result.failed.push_back(key);
        }
    }
    result.passed = result.missing.empty() && result.failed.empty();
    return result;
}

std::vector<Adapter> Registry::search(SearchOptions options) const {
    std::vector<Adapter> result;
    const std::string needle = lower_ascii(options.text);
    for (const auto& [id, adapter] : adapters_) {
        if (options.kind && adapter.kind != *options.kind) continue;
        if (options.connected && adapter.connected != *options.connected) continue;
        if (options.output_enabled &&
            adapter.output_enabled != *options.output_enabled) {
            continue;
        }
        bool matched = needle.empty() || contains_text(id, needle) ||
                       contains_text(kind_name(adapter.kind), needle);
        for (const auto& port : adapter.ports) {
            matched = matched || contains_text(port, needle);
        }
        for (const auto universe : adapter.universes_supported) {
            matched = matched || contains_text(std::to_string(universe), needle);
        }
        if (options.include_tags) {
            for (const auto& [key, value] : adapter.tags) {
                matched = matched || contains_text(key, needle) ||
                          contains_text(value, needle);
            }
        }
        if (matched) result.push_back(adapter);
    }

    const auto less_key = [&options](const Adapter& a, const Adapter& b) {
        switch (options.sort_key) {
            case SortKey::id: return a.id < b.id;
            case SortKey::kind: return kind_name(a.kind) < kind_name(b.kind);
            case SortKey::connected: return a.connected < b.connected;
            case SortKey::output_enabled:
                return a.output_enabled < b.output_enabled;
        }
        return a.id < b.id;
    };
    std::sort(result.begin(), result.end(), [&options, &less_key](
                                                  const Adapter& a,
                                                  const Adapter& b) {
        if (!less_key(a, b) && !less_key(b, a)) return a.id < b.id;
        return options.descending ? less_key(b, a) : less_key(a, b);
    });
    return result;
}

SafetyDecision Registry::evaluate(std::string_view adapter_id,
                                  SafetyContext context) const {
    const auto found = adapters_.find(adapter_id);
    if (found == adapters_.end()) return {false, false, "missing_adapter"};
    if (found->second.kind == Kind::virtual_demo) {
        return {true, fail_safe_blackout_, "virtual_demo"};
    }
    if (!found->second.connected) return {false, true, "disconnected"};
    if (fail_safe_blackout_) return {false, true, "fail_safe_blackout"};
    if (!found->second.output_enabled) return {false, false, "output_disabled"};
    if (!std::isfinite(context.grand_master) || context.grand_master <= 0.0) {
        return {false, false, "grand_master_down"};
    }
    if (context.blackout) return {false, false, "blackout"};
    if (!context.watchdog_ok) return {false, false, "watchdog"};
    return {true, false, "allowed"};
}

std::string Registry::encode() const {
    std::vector<std::string> records;
    for (const auto& [id, adapter] : adapters_) {
        records.push_back(
            "A|" + escape(id) + "|" + kind_name(adapter.kind) + "|" +
            (adapter.output_enabled ? "1" : "0") + "|" +
            (adapter.connected ? "1" : "0") + "|" +
            std::to_string(adapter.diagnostics.frames_processed) + "|" +
            std::to_string(adapter.diagnostics.frames_dropped) + "|" +
            std::to_string(adapter.diagnostics.disconnects) + "|" +
            std::to_string(adapter.diagnostics.errors));
        for (const auto& port : adapter.ports) {
            records.push_back("O|" + escape(id) + "|" + escape(port));
        }
        for (const auto universe : adapter.universes_supported) {
            records.push_back("U|" + escape(id) + "|" +
                              std::to_string(universe));
        }
        for (const auto& [key, value] : adapter.tags) {
            records.push_back("T|" + escape(id) + "|" + escape(key) + "|" +
                              escape(value));
        }
    }
    for (const auto& mapping : mappings_) {
        records.push_back(
            "M|" + std::to_string(mapping.show_universe) + "|" +
            escape(mapping.adapter_id) + "|" + escape(mapping.adapter_port) +
            "|" + std::to_string(mapping.priority) + "|" +
            mode_name(mapping.merge_mode));
    }
    for (const auto& [id, preset] : presets_) {
        records.push_back("R|" + escape(id) + "|" + escape(preset.label));
        for (const auto& mapping : preset.mappings) {
            records.push_back(
                "Q|" + escape(id) + "|" +
                std::to_string(mapping.show_universe) + "|" +
                escape(mapping.adapter_id) + "|" + escape(mapping.adapter_port) +
                "|" + std::to_string(mapping.priority) + "|" +
                mode_name(mapping.merge_mode));
        }
    }
    for (const auto& [id, value] : templates_) {
        records.push_back("X|" + escape(id) + "|" +
                          (value.kind ? kind_name(*value.kind) : "*"));
        for (const auto& [key, expected] : value.required_tags) {
            records.push_back("Y|" + escape(id) + "|" + escape(key) + "|" +
                              escape(expected));
        }
    }
    records.push_back(std::string("S|") + (fail_safe_blackout_ ? "1" : "0"));
    std::sort(records.begin(), records.end());

    std::string output = "LUMEN-ADAPTMAP-1\n";
    for (const auto& record : records) output += record + "\n";
    return output;
}

bool Registry::import_text(std::string_view text, std::string* error) {
    auto parsed = decode(text, error);
    if (!parsed) return false;
    *this = std::move(*parsed);
    return true;
}

std::optional<Registry> decode(std::string_view text, std::string* error) {
    const auto fail = [error](const char* message) -> std::optional<Registry> {
        if (error) *error = message;
        return std::nullopt;
    };
    const auto first_end = text.find('\n');
    std::string_view header =
        text.substr(0, first_end == std::string_view::npos ? text.size()
                                                           : first_end);
    if (!header.empty() && header.back() == '\r') header.remove_suffix(1);
    if (header != "LUMEN-ADAPTMAP-1") return fail("bad_header");

    std::map<std::string, Adapter, std::less<>> adapters;
    std::map<std::string, Preset, std::less<>> presets;
    std::map<std::string, AdapterTemplate, std::less<>> templates;
    std::vector<std::pair<std::string, std::string>> ports;
    std::vector<std::pair<std::string, std::uint16_t>> universes;
    struct TagRecord {
        std::string id, key, value;
    };
    std::vector<TagRecord> tags;
    std::vector<Mapping> mappings;
    std::vector<std::pair<std::string, Mapping>> preset_mappings;
    std::vector<std::tuple<std::string, std::string, std::string>> template_tags;
    bool safety = false;
    bool saw_safety = false;

    const auto parse_map_row = [](const std::vector<std::string_view>& row,
                                  std::size_t start, Mapping& mapping) {
        return parse_mapping(row, start, mapping);
    };
    std::size_t position =
        first_end == std::string_view::npos ? text.size() : first_end + 1;
    while (position < text.size()) {
        const auto end = text.find('\n', position);
        std::string_view line = text.substr(
            position, end == std::string_view::npos ? end : end - position);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        position = end == std::string_view::npos ? text.size() : end + 1;
        if (line.empty()) continue;
        const auto row = fields(line);
        if (row.empty()) return fail("bad_record");

        if (row[0] == "A" && row.size() == 9) {
            std::string id;
            const auto kind = parse_kind(row[2]);
            unsigned int enabled = 0, connected = 0;
            Adapter adapter;
            if (!unescape(row[1], id) || !kind ||
                !parse_number(row[3], enabled) || enabled > 1 ||
                !parse_number(row[4], connected) || connected > 1 ||
                !parse_number(row[5], adapter.diagnostics.frames_processed) ||
                !parse_number(row[6], adapter.diagnostics.frames_dropped) ||
                !parse_number(row[7], adapter.diagnostics.disconnects) ||
                !parse_number(row[8], adapter.diagnostics.errors)) {
                return fail("bad_adapter");
            }
            adapter.id = id;
            adapter.kind = *kind;
            adapter.output_enabled = enabled != 0;
            adapter.connected = connected != 0;
            if (!adapters.emplace(id, std::move(adapter)).second) {
                return fail("duplicate_adapter");
            }
        } else if (row[0] == "O" && row.size() == 3) {
            std::string id, port;
            if (!unescape(row[1], id) || !unescape(row[2], port)) {
                return fail("bad_port");
            }
            ports.emplace_back(std::move(id), std::move(port));
        } else if (row[0] == "U" && row.size() == 3) {
            std::string id;
            std::uint16_t universe = 0;
            if (!unescape(row[1], id) || !parse_number(row[2], universe)) {
                return fail("bad_universe");
            }
            universes.emplace_back(std::move(id), universe);
        } else if (row[0] == "T" && row.size() == 4) {
            TagRecord tag;
            if (!unescape(row[1], tag.id) || !unescape(row[2], tag.key) ||
                !unescape(row[3], tag.value)) {
                return fail("bad_tag");
            }
            tags.push_back(std::move(tag));
        } else if (row[0] == "M" && row.size() == 6) {
            Mapping mapping;
            if (!parse_map_row(row, 1, mapping)) return fail("bad_mapping");
            mappings.push_back(std::move(mapping));
        } else if (row[0] == "R" && row.size() == 3) {
            std::string id, label;
            if (!unescape(row[1], id) || !unescape(row[2], label) ||
                id.empty() ||
                !presets.emplace(id, Preset{id, label, {}}).second) {
                return fail("bad_preset");
            }
        } else if (row[0] == "Q" && row.size() == 7) {
            std::string id;
            Mapping mapping;
            if (!unescape(row[1], id) || !parse_map_row(row, 2, mapping)) {
                return fail("bad_preset_mapping");
            }
            preset_mappings.emplace_back(std::move(id), std::move(mapping));
        } else if (row[0] == "X" && row.size() == 3) {
            std::string id;
            if (!unescape(row[1], id) || id.empty()) return fail("bad_template");
            AdapterTemplate value;
            value.id = id;
            if (row[2] != "*") {
                value.kind = parse_kind(row[2]);
                if (!value.kind) return fail("bad_template_kind");
            }
            if (!templates.emplace(id, std::move(value)).second) {
                return fail("duplicate_template");
            }
        } else if (row[0] == "Y" && row.size() == 4) {
            std::string id, key, value;
            if (!unescape(row[1], id) || !unescape(row[2], key) ||
                !unescape(row[3], value)) {
                return fail("bad_template_tag");
            }
            template_tags.emplace_back(std::move(id), std::move(key),
                                       std::move(value));
        } else if (row[0] == "S" && row.size() == 2) {
            unsigned int active = 0;
            if (saw_safety || !parse_number(row[1], active) || active > 1) {
                return fail("bad_safety_state");
            }
            safety = active != 0;
            saw_safety = true;
        } else {
            return fail("unknown_record");
        }
    }

    for (auto& [id, port] : ports) {
        const auto found = adapters.find(id);
        if (found == adapters.end() ||
            std::find(found->second.ports.begin(), found->second.ports.end(),
                      port) != found->second.ports.end()) {
            return fail("invalid_port_reference");
        }
        found->second.ports.push_back(std::move(port));
    }
    for (const auto& [id, universe] : universes) {
        const auto found = adapters.find(id);
        if (found == adapters.end() ||
            std::find(found->second.universes_supported.begin(),
                      found->second.universes_supported.end(),
                      universe) != found->second.universes_supported.end()) {
            return fail("invalid_universe_reference");
        }
        found->second.universes_supported.push_back(universe);
    }
    for (auto& tag : tags) {
        const auto found = adapters.find(tag.id);
        if (found == adapters.end() ||
            !found->second.tags.emplace(std::move(tag.key),
                                        std::move(tag.value)).second) {
            return fail("invalid_tag_reference");
        }
    }

    Registry result;
    for (auto& [id, adapter] : adapters) {
        (void)id;
        if (!result.add_adapter(std::move(adapter))) return fail("bad_adapter");
    }
    for (auto& mapping : mappings) {
        if (!result.add_mapping(std::move(mapping))) return fail("bad_mapping");
    }
    for (auto& [id, mapping] : preset_mappings) {
        const auto found = presets.find(id);
        if (found == presets.end()) return fail("missing_preset");
        found->second.mappings.push_back(std::move(mapping));
    }
    for (auto& [id, preset] : presets) {
        (void)id;
        if (!result.add_preset(std::move(preset))) return fail("bad_preset");
    }
    for (auto& [id, key, value] : template_tags) {
        const auto found = templates.find(id);
        if (found == templates.end() ||
            !found->second.required_tags.emplace(std::move(key),
                                                 std::move(value)).second) {
            return fail("invalid_template_tag");
        }
    }
    for (auto& [id, value] : templates) {
        (void)id;
        if (!result.add_template(std::move(value))) return fail("bad_template");
    }
    result.set_fail_safe_blackout(safety);
    if (error) error->clear();
    return result;
}

std::vector<std::uint8_t> merge_frames(const std::vector<MergeInput>& inputs) {
    bool have_input = false;
    int highest_priority = 0;
    for (const auto& input : inputs) {
        if (input.mode != MergeMode::htp && input.mode != MergeMode::ltp) continue;
        if (!have_input || input.priority > highest_priority) {
            highest_priority = input.priority;
            have_input = true;
        }
    }
    if (!have_input) return {};

    std::vector<const MergeInput*> active;
    std::size_t size = 0;
    for (const auto& input : inputs) {
        if (input.priority == highest_priority &&
            (input.mode == MergeMode::htp || input.mode == MergeMode::ltp)) {
            active.push_back(&input);
            size = std::max(size, input.values.size());
        }
    }

    std::vector<std::uint8_t> htp(size, 0);
    const MergeInput* latest = nullptr;
    for (const auto* input : active) {
        if (input->mode == MergeMode::htp) {
            for (std::size_t i = 0; i < input->values.size(); ++i) {
                htp[i] = std::max(htp[i], input->values[i]);
            }
        } else if (!latest || input->sequence > latest->sequence ||
                   (input->sequence == latest->sequence &&
                    (input->mapping_id < latest->mapping_id ||
                     (input->mapping_id == latest->mapping_id &&
                      std::lexicographical_compare(
                          input->values.begin(), input->values.end(),
                          latest->values.begin(), latest->values.end()))))) {
            latest = input;
        }
    }

    std::vector<std::uint8_t> result = htp;
    if (latest) {
        for (std::size_t i = 0; i < latest->values.size(); ++i) {
            result[i] = std::max(result[i], latest->values[i]);
        }
    }
    return result;
}

}  // namespace lumen::adaptmap
