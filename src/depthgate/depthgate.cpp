#include "lumen/depthgate/depthgate.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>
#include <utility>

namespace lumen::depthgate {
namespace {

std::string_view state_name(GateState state) {
    switch (state) {
        case GateState::missing: return "missing";
        case GateState::partial: return "partial";
        case GateState::pass: return "pass";
    }
    return "missing";
}

std::optional<GateState> parse_state(std::string_view value) {
    if (value == "missing") return GateState::missing;
    if (value == "partial") return GateState::partial;
    if (value == "pass") return GateState::pass;
    return std::nullopt;
}

std::string_view status_name(FeatureStatus status) {
    switch (status) {
        case FeatureStatus::planned: return "planned";
        case FeatureStatus::partial: return "partial";
        case FeatureStatus::implemented: return "implemented";
        case FeatureStatus::verified: return "verified";
        case FeatureStatus::blocked: return "blocked";
        case FeatureStatus::missing: return "missing";
    }
    return "missing";
}

std::optional<FeatureStatus> parse_status(std::string_view value) {
    if (value == "planned") return FeatureStatus::planned;
    if (value == "partial") return FeatureStatus::partial;
    if (value == "implemented") return FeatureStatus::implemented;
    if (value == "verified") return FeatureStatus::verified;
    if (value == "blocked") return FeatureStatus::blocked;
    if (value == "missing") return FeatureStatus::missing;
    return std::nullopt;
}

std::vector<std::string_view> split_view(std::string_view input, char delimiter) {
    std::vector<std::string_view> parts;
    if (input.empty()) return parts;

    std::size_t start = 0;
    while (start <= input.size()) {
        const std::size_t end = input.find(delimiter, start);
        if (end == std::string_view::npos) {
            parts.push_back(input.substr(start));
            break;
        }
        parts.push_back(input.substr(start, end - start));
        start = end + 1;
    }
    return parts;
}

int hex_value(char value) {
    if (value >= '0' && value <= '9') return value - '0';
    if (value >= 'A' && value <= 'F') return value - 'A' + 10;
    if (value >= 'a' && value <= 'f') return value - 'a' + 10;
    return -1;
}

std::string escape(std::string_view input) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string output;
    for (unsigned char value : input) {
        const bool control = value < 0x20U || value == 0x7FU;
        const bool reserved = value == '%' || value == '|' || value == '=' ||
                              value == ',' || value == ';' || value == ':' ||
                              value == '\\';
        if (control || reserved) {
            output.push_back('%');
            output.push_back(hex[value >> 4U]);
            output.push_back(hex[value & 0x0FU]);
        } else {
            output.push_back(static_cast<char>(value));
        }
    }
    return output;
}

std::optional<std::string> unescape(std::string_view input) {
    std::string output;
    for (std::size_t index = 0; index < input.size(); ++index) {
        if (input[index] != '%') {
            output.push_back(input[index]);
            continue;
        }
        if (index + 2 >= input.size()) return std::nullopt;
        const int high = hex_value(input[index + 1]);
        const int low = hex_value(input[index + 2]);
        if (high < 0 || low < 0) return std::nullopt;
        output.push_back(static_cast<char>((high << 4) | low));
        index += 2;
    }
    return output;
}

std::string format_double(double value) {
    if (std::isnan(value)) return "nan";
    if (std::isinf(value)) return value < 0.0 ? "-inf" : "inf";
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    stream << std::setprecision(17) << value;
    return stream.str();
}

std::optional<double> parse_double(std::string_view input) {
    if (input == "nan") return std::numeric_limits<double>::quiet_NaN();
    if (input == "inf") return std::numeric_limits<double>::infinity();
    if (input == "-inf") return -std::numeric_limits<double>::infinity();

    std::istringstream stream{std::string(input)};
    stream.imbue(std::locale::classic());
    double value = 0.0;
    stream >> value;
    if (stream.fail()) return std::nullopt;
    stream >> std::ws;
    if (!stream.eof()) return std::nullopt;
    return value;
}

bool contains_ascii_case_insensitive(std::string_view text, std::string_view query) {
    if (query.empty()) return true;
    for (std::size_t start = 0; start + query.size() <= text.size(); ++start) {
        bool match = true;
        for (std::size_t offset = 0; offset < query.size(); ++offset) {
            const auto lower = [](unsigned char value) {
                if (value >= 'A' && value <= 'Z') {
                    return static_cast<unsigned char>(value - 'A' + 'a');
                }
                return value;
            };
            if (lower(static_cast<unsigned char>(text[start + offset])) !=
                lower(static_cast<unsigned char>(query[offset]))) {
                match = false;
                break;
            }
        }
        if (match) return true;
    }
    return false;
}

int compare_status(FeatureStatus left, FeatureStatus right) {
    const int left_value = static_cast<int>(left);
    const int right_value = static_cast<int>(right);
    if (left_value < right_value) return -1;
    if (left_value > right_value) return 1;
    return 0;
}

}  // namespace

Evaluation evaluate(const Feature& feature) {
    Evaluation result;
    result.status = feature.status;

    if (feature.microfunctionalities.empty()) {
        result.failures.emplace_back("microfunctionalities:empty");
    }
    for (const auto& item : feature.microfunctionalities) {
        if (item.state != GateState::pass) {
            result.failures.emplace_back("micro:" + item.id + ":state");
        }
        if (item.evidence.empty()) {
            result.failures.emplace_back("micro:" + item.id + ":evidence");
        }
    }

    const std::array<std::pair<std::string_view, GateState>, 6> hooks{{
        {"read", feature.ai_hooks.read},
        {"suggest", feature.ai_hooks.suggest},
        {"preview", feature.ai_hooks.preview},
        {"apply", feature.ai_hooks.apply},
        {"teach", feature.ai_hooks.teach},
        {"explain", feature.ai_hooks.explain},
    }};
    for (const auto& [name, state] : hooks) {
        if (state != GateState::pass) {
            result.failures.emplace_back("ai:" + std::string(name));
        }
    }

    if (!std::isfinite(feature.perf.budget) || feature.perf.budget <= 0.0) {
        result.failures.emplace_back("perf:budget");
    }
    if (feature.perf.benchmark.empty()) {
        result.failures.emplace_back("perf:benchmark");
    }
    if (feature.perf.benchmark_state != GateState::pass) {
        result.failures.emplace_back("perf:benchmark_state");
    }
    if (!std::isfinite(feature.perf.measured) || feature.perf.measured < 0.0) {
        result.failures.emplace_back("perf:measurement");
    } else if (std::isfinite(feature.perf.budget) &&
               feature.perf.budget > 0.0 &&
               feature.perf.measured > feature.perf.budget) {
        result.failures.emplace_back("perf:over_budget");
    }

    const bool has_evidence = std::any_of(
        feature.evidence_links.begin(), feature.evidence_links.end(),
        [](const std::string& link) { return !link.empty(); });
    if (!has_evidence) result.failures.emplace_back("evidence:links");

    result.depth_complete = result.failures.empty();

    // Evaluation never removes an existing VERIFIED status.
    if (feature.status != FeatureStatus::verified &&
        feature.status != FeatureStatus::blocked &&
        feature.status != FeatureStatus::missing &&
        result.depth_complete) {
        result.status = FeatureStatus::implemented;
    }
    return result;
}

std::string encode(const Feature& feature) {
    std::vector<std::string> tags;
    for (const auto& tag : feature.tags) {
        if (!tag.empty()) tags.push_back(tag);
    }
    std::sort(tags.begin(), tags.end());
    tags.erase(std::unique(tags.begin(), tags.end()), tags.end());

    std::string output = "DG1";
    output += "|id=" + escape(feature.id);
    output += "|name=" + escape(feature.name);
    output += "|status=" + std::string(status_name(feature.status));
    output += "|tags=";
    for (std::size_t index = 0; index < tags.size(); ++index) {
        if (index != 0) output.push_back(',');
        output += escape(tags[index]);
    }

    output += "|micro=";
    for (std::size_t index = 0; index < feature.microfunctionalities.size(); ++index) {
        if (index != 0) output.push_back(';');
        const auto& item = feature.microfunctionalities[index];
        output += escape(item.id) + "," + escape(item.label) + "," +
                  std::string(state_name(item.state)) + "," + escape(item.evidence);
    }

    output += "|ai=read:" + std::string(state_name(feature.ai_hooks.read));
    output += ",suggest:" + std::string(state_name(feature.ai_hooks.suggest));
    output += ",preview:" + std::string(state_name(feature.ai_hooks.preview));
    output += ",apply:" + std::string(state_name(feature.ai_hooks.apply));
    output += ",teach:" + std::string(state_name(feature.ai_hooks.teach));
    output += ",explain:" + std::string(state_name(feature.ai_hooks.explain));

    output += "|perf=" + format_double(feature.perf.budget) + "," +
              escape(feature.perf.benchmark) + "," +
              std::string(state_name(feature.perf.benchmark_state)) + "," +
              format_double(feature.perf.measured);

    output += "|evidence=";
    bool first = true;
    for (const auto& link : feature.evidence_links) {
        if (link.empty()) continue;
        if (!first) output.push_back(',');
        output += escape(link);
        first = false;
    }
    return output;
}

std::optional<Feature> decode(std::string_view encoded) {
    const auto fields = split_view(encoded, '|');
    constexpr std::array<std::string_view, 8> keys{{
        "id", "name", "status", "tags", "micro", "ai", "perf", "evidence",
    }};
    if (fields.size() != keys.size() + 1 || fields[0] != "DG1") {
        return std::nullopt;
    }

    std::array<std::string_view, 8> values{};
    for (std::size_t index = 0; index < keys.size(); ++index) {
        const auto field = fields[index + 1];
        const std::size_t equal = field.find('=');
        if (equal == std::string_view::npos ||
            field.substr(0, equal) != keys[index]) {
            return std::nullopt;
        }
        values[index] = field.substr(equal + 1);
    }

    const auto id = unescape(values[0]);
    const auto name = unescape(values[1]);
    const auto status = parse_status(values[2]);
    if (!id || id->empty() || !name || !status) return std::nullopt;

    Feature feature;
    feature.id = *id;
    feature.name = *name;
    feature.status = *status;

    if (!values[3].empty()) {
        for (const auto raw_tag : split_view(values[3], ',')) {
            const auto tag = unescape(raw_tag);
            if (!tag || tag->empty()) return std::nullopt;
            feature.tags.push_back(*tag);
        }
    }

    if (!values[4].empty()) {
        for (const auto raw_item : split_view(values[4], ';')) {
            const auto parts = split_view(raw_item, ',');
            if (parts.size() != 4) return std::nullopt;
            const auto item_id = unescape(parts[0]);
            const auto label = unescape(parts[1]);
            const auto state = parse_state(parts[2]);
            const auto evidence = unescape(parts[3]);
            if (!item_id || !label || !state || !evidence) return std::nullopt;
            feature.microfunctionalities.push_back(
                {*item_id, *label, *state, *evidence});
        }
    }

    constexpr std::array<std::string_view, 6> hook_names{{
        "read", "suggest", "preview", "apply", "teach", "explain",
    }};
    const auto hook_parts = split_view(values[5], ',');
    if (hook_parts.size() != hook_names.size()) return std::nullopt;
    std::array<GateState, 6> hook_states{};
    for (std::size_t index = 0; index < hook_names.size(); ++index) {
        const std::size_t colon = hook_parts[index].find(':');
        if (colon == std::string_view::npos ||
            hook_parts[index].substr(0, colon) != hook_names[index]) {
            return std::nullopt;
        }
        const auto state = parse_state(hook_parts[index].substr(colon + 1));
        if (!state) return std::nullopt;
        hook_states[index] = *state;
    }
    feature.ai_hooks = {
        hook_states[0], hook_states[1], hook_states[2],
        hook_states[3], hook_states[4], hook_states[5],
    };

    const auto perf_parts = split_view(values[6], ',');
    if (perf_parts.size() != 4) return std::nullopt;
    const auto budget = parse_double(perf_parts[0]);
    const auto benchmark = unescape(perf_parts[1]);
    const auto benchmark_state = parse_state(perf_parts[2]);
    const auto measured = parse_double(perf_parts[3]);
    if (!budget || !benchmark || !benchmark_state || !measured) {
        return std::nullopt;
    }
    feature.perf = {*budget, *benchmark, *benchmark_state, *measured};

    if (!values[7].empty()) {
        for (const auto raw_link : split_view(values[7], ',')) {
            const auto link = unescape(raw_link);
            if (!link || link->empty()) return std::nullopt;
            feature.evidence_links.push_back(*link);
        }
    }
    return feature;
}

bool Registry::upsert(Feature feature) {
    if (feature.id.empty()) return false;
    const std::string key = feature.id;
    items_[key] = std::move(feature);
    return true;
}

bool Registry::erase(std::string_view id) {
    return items_.erase(std::string(id)) != 0;
}

Feature* Registry::find(std::string_view id) {
    const auto found = items_.find(id);
    return found == items_.end() ? nullptr : &found->second;
}

const Feature* Registry::find(std::string_view id) const {
    const auto found = items_.find(id);
    return found == items_.end() ? nullptr : &found->second;
}

std::vector<Feature> Registry::values() const {
    std::vector<Feature> result;
    result.reserve(items_.size());
    for (const auto& [id, feature] : items_) {
        (void)id;
        result.push_back(feature);
    }
    return result;
}

std::size_t Registry::size() const noexcept {
    return items_.size();
}

void Registry::merge(const Registry& incoming) {
    for (const auto& [id, feature] : incoming.items_) {
        (void)id;
        upsert(feature);
    }
}

std::string encode_registry(const Registry& registry) {
    std::string output;
    for (const auto& feature : registry.values()) {
        if (!output.empty()) output.push_back('\n');
        output += encode(feature);
    }
    return output;
}

std::optional<Registry> decode_registry(std::string_view encoded) {
    Registry result;
    if (encoded.empty()) return result;

    for (const auto line : split_view(encoded, '\n')) {
        const auto feature = decode(line);
        if (!feature || result.find(feature->id) != nullptr) return std::nullopt;
        result.upsert(*feature);
    }
    return result;
}

bool import_into(Registry& destination, std::string_view encoded) {
    const auto incoming = decode_registry(encoded);
    if (!incoming) return false;
    destination.merge(*incoming);
    return true;
}

std::vector<Feature> search(const Registry& registry, std::string_view text) {
    std::vector<Feature> result;
    for (const auto& feature : registry.values()) {
        bool matched = contains_ascii_case_insensitive(feature.id, text) ||
                       contains_ascii_case_insensitive(feature.name, text);
        if (!matched) {
            matched = std::any_of(
                feature.tags.begin(), feature.tags.end(),
                [text](const std::string& tag) {
                    return contains_ascii_case_insensitive(tag, text);
                });
        }
        if (matched) result.push_back(feature);
    }
    return result;
}

std::vector<Feature> filter(
    const Registry& registry,
    std::optional<FeatureStatus> status,
    std::string_view exact_tag) {
    std::vector<Feature> result;
    for (const auto& feature : registry.values()) {
        if (status && feature.status != *status) continue;
        if (!exact_tag.empty() &&
            std::find(feature.tags.begin(), feature.tags.end(), exact_tag) ==
                feature.tags.end()) {
            continue;
        }
        result.push_back(feature);
    }
    return result;
}

void sort_features(
    std::vector<Feature>& features,
    SortField field,
    bool ascending) {
    std::sort(features.begin(), features.end(), [field, ascending](
        const Feature& left, const Feature& right) {
        int primary = 0;
        switch (field) {
            case SortField::id:
                primary = left.id < right.id ? -1 : (right.id < left.id ? 1 : 0);
                break;
            case SortField::name:
                primary = left.name < right.name ? -1 : (right.name < left.name ? 1 : 0);
                break;
            case SortField::status:
                primary = compare_status(left.status, right.status);
                break;
        }
        if (primary != 0) return ascending ? primary < 0 : primary > 0;
        return left.id < right.id;
    });
}

std::optional<Feature> make_template(std::string_view template_name, std::string id) {
    if (id.empty()) return std::nullopt;
    if (template_name != "blank" && template_name != "professional") {
        return std::nullopt;
    }

    Feature feature;
    feature.id = std::move(id);
    feature.name = feature.id;
    if (template_name == "blank") return feature;

    constexpr std::array<std::string_view, 28> checklist{{
        "validation", "error_handling", "edge_cases", "undo_redo",
        "keyboard", "mouse", "touch", "multi_select", "batch",
        "import", "export", "presets", "search", "filter", "sort",
        "accessibility", "persistence", "diagnostics", "recovery",
        "localization", "offline", "safety_guard", "performance",
        "configuration", "conflict_resolution", "audit_log", "help",
        "telemetry_controls",
    }};
    feature.tags = {"template", "professional"};
    for (const auto item : checklist) {
        feature.microfunctionalities.push_back(
            {std::string(item), std::string(item), GateState::missing, {}});
    }
    return feature;
}

std::optional<Feature> make_preset(std::string_view preset_name, std::string id) {
    if (preset_name != "demo" && preset_name != "offline") return std::nullopt;
    auto feature = make_template("professional", std::move(id));
    if (!feature) return std::nullopt;
    if (preset_name == "demo") {
        feature->tags.insert(feature->tags.end(), {"demo", "local"});
    } else {
        feature->tags.insert(feature->tags.end(), {"offline", "local"});
    }
    std::sort(feature->tags.begin(), feature->tags.end());
    feature->tags.erase(
        std::unique(feature->tags.begin(), feature->tags.end()),
        feature->tags.end());
    return feature;
}

}  // namespace lumen::depthgate
