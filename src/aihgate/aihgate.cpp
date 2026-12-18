#include "lumen/aihgate/aihgate.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <utility>

namespace lumen::aihgate {
namespace {

constexpr std::string_view kHeader = "LUMEN-AIHGATE/1\n";
constexpr std::array<std::string_view, 6> kHookNames{
    "read", "suggest", "preview", "apply", "teach", "explain"};

std::array<HookRecord*, 6> records(AiHooks& hooks) {
    return {&hooks.read, &hooks.suggest, &hooks.preview, &hooks.apply,
            &hooks.teach, &hooks.explain};
}

std::array<const HookRecord*, 6> records(const AiHooks& hooks) {
    return {&hooks.read, &hooks.suggest, &hooks.preview, &hooks.apply,
            &hooks.teach, &hooks.explain};
}

std::string_view state_name(HookState state) {
    switch (state) {
        case HookState::missing: return "missing";
        case HookState::planned: return "planned";
        case HookState::implemented: return "implemented";
        case HookState::blocked: return "blocked";
    }
    return "missing";
}

std::optional<HookState> parse_state(std::string_view state) {
    if (state == "missing") return HookState::missing;
    if (state == "planned") return HookState::planned;
    if (state == "implemented") return HookState::implemented;
    if (state == "blocked") return HookState::blocked;
    return std::nullopt;
}

int hex_value(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    return -1;
}

std::string encode_component(std::string_view value) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string encoded;
    for (const unsigned char ch : value) {
        const bool printable = ch >= 0x20U && ch <= 0x7eU;
        const bool reserved = ch == '%' || ch == '|' || ch == ',' ||
                              ch == ';' || ch == '\n' || ch == '\r';
        if (printable && !reserved) {
            encoded.push_back(static_cast<char>(ch));
        } else {
            encoded.push_back('%');
            encoded.push_back(hex[ch >> 4U]);
            encoded.push_back(hex[ch & 0x0fU]);
        }
    }
    return encoded;
}

std::optional<std::string> decode_component(std::string_view value) {
    std::string decoded;
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] != '%') {
            decoded.push_back(value[i]);
            continue;
        }
        if (i + 2 >= value.size()) return std::nullopt;
        const int high = hex_value(value[i + 1]);
        const int low = hex_value(value[i + 2]);
        if (high < 0 || low < 0) return std::nullopt;
        decoded.push_back(static_cast<char>((high << 4) | low));
        i += 2;
    }
    return decoded;
}

std::vector<std::string_view> split(std::string_view value, char separator) {
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    while (true) {
        const std::size_t end = value.find(separator, start);
        if (end == std::string_view::npos) {
            parts.push_back(value.substr(start));
            break;
        }
        parts.push_back(value.substr(start, end - start));
        start = end + 1;
    }
    return parts;
}

std::optional<bool> parse_flag(std::string_view value) {
    if (value == "0") return false;
    if (value == "1") return true;
    return std::nullopt;
}

bool decode_hook(std::string_view value, HookRecord& hook) {
    const auto parts = split(value, ';');
    if (parts.size() != 4) return false;

    const auto state = parse_state(parts[0]);
    const auto validated = parse_flag(parts[1]);
    const auto undoable = parse_flag(parts[2]);
    const auto evidence = decode_component(parts[3]);
    if (!state || !validated || !undoable || !evidence) return false;

    hook = HookRecord{*state, *evidence, *validated, *undoable};
    return true;
}

void canonicalize(Feature& feature) {
    std::sort(feature.tags.begin(), feature.tags.end());
    feature.tags.erase(
        std::unique(feature.tags.begin(), feature.tags.end()),
        feature.tags.end());
    feature.tags.erase(
        std::remove(feature.tags.begin(), feature.tags.end(), std::string{}),
        feature.tags.end());
}

bool informative(const HookRecord& hook) {
    return hook.state != HookState::missing || !hook.evidence.empty() ||
           hook.validated || hook.undoable;
}

std::string lower_ascii(std::string_view value) {
    std::string lowered;
    lowered.reserve(value.size());
    for (const unsigned char ch : value) {
        if (ch >= 'A' && ch <= 'Z') {
            lowered.push_back(static_cast<char>(ch + ('a' - 'A')));
        } else {
            lowered.push_back(static_cast<char>(ch));
        }
    }
    return lowered;
}

bool contains_text(std::string_view value, std::string_view query) {
    return lower_ascii(value).find(query) != std::string::npos;
}

}  // namespace

HookRecord& AiHooks::at(Hook hook) {
    switch (hook) {
        case Hook::read: return read;
        case Hook::suggest: return suggest;
        case Hook::preview: return preview;
        case Hook::apply: return apply;
        case Hook::teach: return teach;
        case Hook::explain: return explain;
    }
    return read;
}

const HookRecord& AiHooks::at(Hook hook) const {
    switch (hook) {
        case Hook::read: return read;
        case Hook::suggest: return suggest;
        case Hook::preview: return preview;
        case Hook::apply: return apply;
        case Hook::teach: return teach;
        case Hook::explain: return explain;
    }
    return read;
}

FeatureGate evaluate(const Feature& feature) {
    FeatureGate result;
    bool ready = true;
    bool progress = false;
    bool blocked = false;
    const auto hook_records = records(feature.ai_hooks);

    for (std::size_t i = 0; i < hook_records.size(); ++i) {
        const HookRecord& hook = *hook_records[i];
        const std::string name(kHookNames[i]);

        if (hook.state != HookState::implemented) {
            result.deficiencies.push_back(
                name + ":" + std::string(state_name(hook.state)));
            ready = false;
        } else if (hook.evidence.empty()) {
            result.deficiencies.push_back(name + ":evidence");
            ready = false;
        }

        if (hook.state == HookState::blocked) blocked = true;
        if (hook.state == HookState::implemented || !hook.evidence.empty() ||
            hook.validated || hook.undoable) {
            progress = true;
        }
    }

    const HookRecord& apply = feature.ai_hooks.apply;
    if (!apply.validated) {
        result.deficiencies.emplace_back("apply:validation-required");
        ready = false;
    }
    if (!apply.undoable) {
        result.deficiencies.emplace_back("apply:undo-required");
        ready = false;
    }

    if (blocked) {
        result.state = GateState::blocked;
    } else if (ready) {
        result.state = GateState::implemented;
    } else if (progress) {
        result.state = GateState::partial;
    } else {
        result.state = GateState::planned;
    }

    // This model has no physical-output capability.
    result.physical_output_allowed = false;
    return result;
}

Feature make_template(std::string id, std::string name) {
    Feature feature;
    feature.id = std::move(id);
    feature.name = std::move(name);
    for (HookRecord* hook : records(feature.ai_hooks)) {
        hook->state = HookState::planned;
    }
    return feature;
}

std::vector<std::string> preset_names() {
    return {"blank", "local-demo", "read-only-demo"};
}

std::optional<Feature> make_preset(std::string_view preset, std::string id) {
    Feature feature = make_template(std::move(id), "New feature");
    if (preset == "blank") {
        return feature;
    }
    if (preset == "local-demo") {
        feature.name = "Local demo plan";
        feature.description = "Deterministic local demo hook plan.";
        feature.tags = {"demo", "local"};
        return feature;
    }
    if (preset == "read-only-demo") {
        feature.name = "Read-only demo plan";
        feature.description = "Read-only local demo hook plan.";
        feature.tags = {"demo", "read-only"};
        return feature;
    }
    return std::nullopt;
}

bool Registry::add(Feature feature) {
    canonicalize(feature);
    if (feature.id.empty()) return false;
    const std::string key = feature.id;
    return entries_.emplace(key, std::move(feature)).second;
}

std::size_t Registry::merge(const Registry& other) {
    std::size_t changes = 0;
    for (const auto& entry : other.entries_) {
        Feature incoming = entry.second;
        canonicalize(incoming);

        auto found = entries_.find(incoming.id);
        if (found == entries_.end()) {
            entries_.emplace(incoming.id, std::move(incoming));
            ++changes;
            continue;
        }

        Feature& target = found->second;
        const Feature before = target;
        if (!incoming.name.empty()) target.name = incoming.name;
        if (!incoming.description.empty()) {
            target.description = incoming.description;
        }

        target.tags.insert(target.tags.end(),
                           incoming.tags.begin(), incoming.tags.end());
        canonicalize(target);

        const auto target_hooks = records(target.ai_hooks);
        const auto incoming_hooks = records(incoming.ai_hooks);
        for (std::size_t i = 0; i < target_hooks.size(); ++i) {
            if (informative(*incoming_hooks[i])) {
                *target_hooks[i] = *incoming_hooks[i];
            }
        }

        if (target != before) ++changes;
    }
    return changes;
}

const Feature* Registry::find(std::string_view id) const {
    const auto found = entries_.find(id);
    return found == entries_.end() ? nullptr : &found->second;
}

std::vector<Feature> Registry::all() const {
    std::vector<Feature> result;
    result.reserve(entries_.size());
    for (const auto& entry : entries_) result.push_back(entry.second);
    return result;
}

std::vector<Feature> Registry::search(const SearchOptions& options) const {
    const std::string query = lower_ascii(options.query);
    std::vector<Feature> result;

    for (const auto& entry : entries_) {
        const Feature& feature = entry.second;
        if (options.state && evaluate(feature).state != *options.state) {
            continue;
        }
        if (!options.tag.empty() &&
            std::find(feature.tags.begin(), feature.tags.end(), options.tag) ==
                feature.tags.end()) {
            continue;
        }

        if (!query.empty()) {
            bool matched = contains_text(feature.id, query) ||
                           contains_text(feature.name, query) ||
                           contains_text(feature.description, query);
            for (const std::string& tag : feature.tags) {
                matched = matched || contains_text(tag, query);
            }
            if (!matched) continue;
        }
        result.push_back(feature);
    }

    const auto compare = [&options](const Feature& left, const Feature& right) {
        int order = 0;
        if (options.sort == SortBy::id) {
            order = left.id < right.id ? -1 : (left.id > right.id ? 1 : 0);
        } else if (options.sort == SortBy::name) {
            order = left.name < right.name ? -1 :
                    (left.name > right.name ? 1 : 0);
        } else {
            const int left_state =
                static_cast<int>(evaluate(left).state);
            const int right_state =
                static_cast<int>(evaluate(right).state);
            order = left_state < right_state ? -1 :
                    (left_state > right_state ? 1 : 0);
        }

        if (order == 0) return left.id < right.id;
        return options.descending ? order > 0 : order < 0;
    };

    std::sort(result.begin(), result.end(), compare);
    return result;
}

std::size_t Registry::size() const noexcept {
    return entries_.size();
}

std::string Registry::export_text() const {
    std::string output(kHeader);
    for (const auto& entry : entries_) {
        const Feature& feature = entry.second;
        output += encode_component(feature.id);
        output.push_back('|');
        output += encode_component(feature.name);
        output.push_back('|');
        output += encode_component(feature.description);
        output.push_back('|');

        for (std::size_t i = 0; i < feature.tags.size(); ++i) {
            if (i != 0) output.push_back(',');
            output += encode_component(feature.tags[i]);
        }

        for (const HookRecord* hook : records(feature.ai_hooks)) {
            output.push_back('|');
            output += state_name(hook->state);
            output.push_back(';');
            output.push_back(hook->validated ? '1' : '0');
            output.push_back(';');
            output.push_back(hook->undoable ? '1' : '0');
            output.push_back(';');
            output += encode_component(hook->evidence);
        }
        output.push_back('\n');
    }
    return output;
}

bool Registry::import_text(std::string_view text, bool merge_records) {
    auto parsed = decode(text);
    if (!parsed) return false;
    if (merge_records) {
        merge(*parsed);
    } else {
        *this = std::move(*parsed);
    }
    return true;
}

std::optional<Registry> decode(std::string_view text) {
    if (!text.starts_with(kHeader)) return std::nullopt;

    Registry registry;
    std::string_view remaining = text.substr(kHeader.size());
    while (!remaining.empty()) {
        const std::size_t newline = remaining.find('\n');
        const std::string_view line = remaining.substr(0, newline);
        if (line.empty()) return std::nullopt;

        const auto fields = split(line, '|');
        if (fields.size() != 10) return std::nullopt;

        const auto id = decode_component(fields[0]);
        const auto name = decode_component(fields[1]);
        const auto description = decode_component(fields[2]);
        if (!id || !name || !description) return std::nullopt;

        Feature feature;
        feature.id = *id;
        feature.name = *name;
        feature.description = *description;

        if (!fields[3].empty()) {
            for (const std::string_view raw_tag : split(fields[3], ',')) {
                if (raw_tag.empty()) return std::nullopt;
                const auto tag = decode_component(raw_tag);
                if (!tag || tag->empty()) return std::nullopt;
                feature.tags.push_back(*tag);
            }
        }

        auto hook_records = records(feature.ai_hooks);
        for (std::size_t i = 0; i < hook_records.size(); ++i) {
            if (!decode_hook(fields[i + 4], *hook_records[i])) {
                return std::nullopt;
            }
        }
        if (!registry.add(std::move(feature))) return std::nullopt;

        if (newline == std::string_view::npos) break;
        remaining.remove_prefix(newline + 1);
    }
    return registry;
}

}  // namespace lumen::aihgate
