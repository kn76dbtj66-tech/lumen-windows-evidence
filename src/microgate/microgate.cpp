#include "lumen/microgate/microgate.hpp"

#include <iterator>
#include <algorithm>
#include <cctype>
#include <utility>

namespace lumen::microgate {
namespace {

constexpr std::array<std::string_view, 28> keys = {
    "edge_cases", "error_handling", "undo_redo", "keyboard", "mouse", "touch",
    "multi_select", "batch_operations", "import", "export", "presets_templates",
    "search", "filter", "sorting", "accessibility", "persistence", "diagnostics",
    "recovery", "validation", "empty_states", "large_data", "conflict_resolution",
    "audit_history", "ai_read", "ai_suggest", "ai_preview", "ai_apply",
    "ai_teach_explain"
};

bool has_evidence(std::string_view evidence) {
    return std::any_of(evidence.begin(), evidence.end(), [](unsigned char c) {
        return std::isspace(c) == 0;
    });
}

std::string state_name(ItemState state) {
    switch (state) {
    case ItemState::todo: return "todo";
    case ItemState::done: return "done";
    case ItemState::blocked: return "blocked";
    }
    return "todo";
}

std::optional<ItemState> parse_state(std::string_view value) {
    if (value == "todo") return ItemState::todo;
    if (value == "done") return ItemState::done;
    if (value == "blocked") return ItemState::blocked;
    return std::nullopt;
}

std::string lower(std::string_view value) {
    std::string result(value);
    std::transform(result.begin(), result.end(), result.begin(),
                   [](unsigned char c) {
                       return static_cast<char>(std::tolower(c));
                   });
    return result;
}

bool contains(std::string_view haystack, std::string_view needle) {
    return lower(haystack).find(lower(needle)) != std::string::npos;
}

void append_json_string(std::string& output, std::string_view value) {
    constexpr char hex[] = "0123456789abcdef";
    output.push_back('"');
    for (unsigned char c : value) {
        switch (c) {
        case '"': output += "\\\""; break;
        case '\\': output += "\\\\"; break;
        case '\b': output += "\\b"; break;
        case '\f': output += "\\f"; break;
        case '\n': output += "\\n"; break;
        case '\r': output += "\\r"; break;
        case '\t': output += "\\t"; break;
        default:
            if (c < 0x20) {
                output += "\\u00";
                output.push_back(hex[c >> 4]);
                output.push_back(hex[c & 0x0f]);
            } else {
                output.push_back(static_cast<char>(c));
            }
        }
    }
    output.push_back('"');
}

std::size_t key_rank(std::string_view key) {
    const auto it = std::find(keys.begin(), keys.end(), key);
    return it == keys.end()
        ? keys.size()
        : static_cast<std::size_t>(std::distance(keys.begin(), it));
}

class JsonReader {
public:
    explicit JsonReader(std::string_view input) : input_(input) {}

    bool character(char expected) {
        whitespace();
        if (position_ >= input_.size() || input_[position_] != expected) return false;
        ++position_;
        return true;
    }

    bool named(std::string_view expected) {
        std::string actual;
        return string(actual) && actual == expected && character(':');
    }

    bool string(std::string& output) {
        whitespace();
        if (position_ >= input_.size() || input_[position_] != '"') return false;
        ++position_;
        output.clear();
        while (position_ < input_.size()) {
            const unsigned char c = static_cast<unsigned char>(input_[position_++]);
            if (c == '"') return true;
            if (c < 0x20) return false;
            if (c != '\\') {
                output.push_back(static_cast<char>(c));
                continue;
            }
            if (position_ >= input_.size()) return false;
            const char escaped = input_[position_++];
            switch (escaped) {
            case '"': output.push_back('"'); break;
            case '\\': output.push_back('\\'); break;
            case '/': output.push_back('/'); break;
            case 'b': output.push_back('\b'); break;
            case 'f': output.push_back('\f'); break;
            case 'n': output.push_back('\n'); break;
            case 'r': output.push_back('\r'); break;
            case 't': output.push_back('\t'); break;
            case 'u': {
                if (position_ + 4 > input_.size()) return false;
                unsigned int code = 0;
                for (int i = 0; i < 4; ++i) {
                    const char digit = input_[position_++];
                    code <<= 4;
                    if (digit >= '0' && digit <= '9') code += digit - '0';
                    else if (digit >= 'a' && digit <= 'f') code += digit - 'a' + 10;
                    else if (digit >= 'A' && digit <= 'F') code += digit - 'A' + 10;
                    else return false;
                }
                if (code > 0x7f) return false;
                output.push_back(static_cast<char>(code));
                break;
            }
            default: return false;
            }
        }
        return false;
    }

    bool finished() {
        whitespace();
        return position_ == input_.size();
    }

private:
    void whitespace() {
        while (position_ < input_.size() &&
               std::isspace(static_cast<unsigned char>(input_[position_])) != 0) {
            ++position_;
        }
    }

    std::string_view input_;
    std::size_t position_ = 0;
};

bool parse_string_array(JsonReader& reader, std::vector<std::string>& values) {
    if (!reader.character('[')) return false;
    if (reader.character(']')) return true;
    for (;;) {
        std::string value;
        if (!reader.string(value)) return false;
        values.push_back(std::move(value));
        if (reader.character(']')) return true;
        if (!reader.character(',')) return false;
    }
}

bool parse_checklist(JsonReader& reader, std::vector<CheckItem>& items) {
    if (!reader.character('[')) return false;
    if (reader.character(']')) return true;
    for (;;) {
        CheckItem item;
        std::string state;
        if (!reader.character('{') || !reader.named("key") ||
            !reader.string(item.key) || !reader.character(',') ||
            !reader.named("state") || !reader.string(state) ||
            !reader.character(',') || !reader.named("evidence") ||
            !reader.string(item.evidence) || !reader.character('}')) {
            return false;
        }
        const auto parsed = parse_state(state);
        if (!parsed) return false;
        item.state = *parsed;
        items.push_back(std::move(item));
        if (reader.character(']')) return true;
        if (!reader.character(',')) return false;
    }
}

} // namespace

const std::array<std::string_view, 28>& checklist_keys() noexcept {
    return keys;
}

Feature make_feature(std::string id, std::string title) {
    Feature feature;
    feature.id = std::move(id);
    feature.title = std::move(title);
    feature.checklist.reserve(keys.size());
    for (const auto key : keys) {
        feature.checklist.push_back({std::string(key), ItemState::todo, {}});
    }
    return feature;
}

GateResult evaluate(const Feature& feature) {
    GateResult result;
    result.total = keys.size();
    bool valid = feature.checklist.size() == keys.size();

    for (const auto key : keys) {
        const CheckItem* found = nullptr;
        std::size_t count = 0;
        for (const auto& item : feature.checklist) {
            if (item.key == key) {
                found = &item;
                ++count;
            }
        }
        if (count != 1 || found == nullptr ||
            found->state != ItemState::done || !has_evidence(found->evidence)) {
            result.missing.emplace_back(key);
            valid = false;
        } else {
            ++result.completed;
        }
    }

    for (const auto& item : feature.checklist) {
        if (std::find(keys.begin(), keys.end(), item.key) == keys.end()) {
            result.missing.push_back("unknown:" + item.key);
            valid = false;
        }
    }
    if (feature.checklist.size() != keys.size()) {
        result.missing.emplace_back("checklist_shape");
    }
    result.status = valid ? GateStatus::complete : GateStatus::incomplete;
    return result;
}

std::string encode(const Feature& feature) {
    std::string output = "{\"id\":";
    append_json_string(output, feature.id);
    output += ",\"title\":";
    append_json_string(output, feature.title);
    output += ",\"summary\":";
    append_json_string(output, feature.summary);
    output += ",\"tags\":[";

    auto tags = feature.tags;
    std::sort(tags.begin(), tags.end());
    for (std::size_t i = 0; i < tags.size(); ++i) {
        if (i != 0) output.push_back(',');
        append_json_string(output, tags[i]);
    }

    output += "],\"checklist\":[";
    auto items = feature.checklist;
    std::sort(items.begin(), items.end(), [](const CheckItem& left,
                                             const CheckItem& right) {
        const auto left_rank = key_rank(left.key);
        const auto right_rank = key_rank(right.key);
        return left_rank == right_rank ? left.key < right.key
                                      : left_rank < right_rank;
    });
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i != 0) output.push_back(',');
        output += "{\"key\":";
        append_json_string(output, items[i].key);
        output += ",\"state\":";
        append_json_string(output, state_name(items[i].state));
        output += ",\"evidence\":";
        append_json_string(output, items[i].evidence);
        output.push_back('}');
    }
    output += "]}";
    return output;
}

std::optional<Feature> decode(std::string_view input) {
    JsonReader reader(input);
    Feature feature;
    if (!reader.character('{') || !reader.named("id") ||
        !reader.string(feature.id) || !reader.character(',') ||
        !reader.named("title") || !reader.string(feature.title) ||
        !reader.character(',') || !reader.named("summary") ||
        !reader.string(feature.summary) || !reader.character(',') ||
        !reader.named("tags") || !parse_string_array(reader, feature.tags) ||
        !reader.character(',') || !reader.named("checklist") ||
        !parse_checklist(reader, feature.checklist) ||
        !reader.character('}') || !reader.finished()) {
        return std::nullopt;
    }
    return feature;
}

bool Registry::upsert(Feature feature) {
    if (feature.id.empty()) return false;
    const std::string id = feature.id;
    features_.insert_or_assign(id, std::move(feature));
    return true;
}

bool Registry::erase(std::string_view id) {
    return features_.erase(std::string(id)) != 0;
}

const Feature* Registry::find(std::string_view id) const {
    const auto it = features_.find(id);
    return it == features_.end() ? nullptr : &it->second;
}

std::vector<Feature> Registry::all() const {
    std::vector<Feature> result;
    result.reserve(features_.size());
    for (const auto& [id, feature] : features_) {
        (void)id;
        result.push_back(feature);
    }
    return result;
}

std::vector<Feature> Registry::export_features() const {
    return all();
}

bool Registry::import_features(const std::vector<Feature>& features,
                               ImportMode mode) {
    if (std::any_of(features.begin(), features.end(),
                    [](const Feature& feature) { return feature.id.empty(); })) {
        return false;
    }
    if (mode == ImportMode::replace) features_.clear();
    for (const auto& feature : features) upsert(feature);
    return true;
}

void Registry::merge(const Registry& other) {
    import_features(other.export_features(), ImportMode::merge);
}

bool Registry::add_preset(Preset preset) {
    if (preset.id.empty()) return false;
    const std::string id = preset.id;
    presets_.insert_or_assign(id, std::move(preset));
    return true;
}

const Preset* Registry::find_preset(std::string_view id) const {
    const auto it = presets_.find(id);
    return it == presets_.end() ? nullptr : &it->second;
}

std::optional<Feature> Registry::instantiate(std::string_view preset_id,
                                             std::string new_id) const {
    const auto* preset = find_preset(preset_id);
    if (preset == nullptr || new_id.empty()) return std::nullopt;
    Feature feature = preset->prototype;
    feature.id = std::move(new_id);
    return feature;
}

std::vector<Feature> Registry::search(const SearchOptions& options) const {
    std::vector<Feature> result;
    const auto needle = lower(options.text);
    const auto wanted_tag = lower(options.tag);

    for (const auto& [id, feature] : features_) {
        const auto gate = evaluate(feature);
        const bool text_match = needle.empty() ||
            contains(feature.id, needle) || contains(feature.title, needle) ||
            contains(feature.summary, needle) ||
            std::any_of(feature.tags.begin(), feature.tags.end(),
                        [&](const std::string& tag) {
                            return contains(tag, needle);
                        });
        const bool tag_match = wanted_tag.empty() ||
            std::any_of(feature.tags.begin(), feature.tags.end(),
                        [&](const std::string& tag) {
                            return lower(tag) == wanted_tag;
                        });
        const bool state_match = !options.item_state ||
            std::any_of(feature.checklist.begin(), feature.checklist.end(),
                        [&](const CheckItem& item) {
                            return item.state == *options.item_state;
                        });
        const bool gate_match = !options.gate_complete ||
            gate.is_complete() == *options.gate_complete;
        if (text_match && tag_match && state_match && gate_match) {
            result.push_back(feature);
        }
    }

    const auto primary_less = [&](const Feature& left, const Feature& right) {
        switch (options.sort) {
        case SortField::title: return left.title < right.title;
        case SortField::completion:
            return evaluate(left).completed < evaluate(right).completed;
        case SortField::id: return left.id < right.id;
        }
        return left.id < right.id;
    };
    std::sort(result.begin(), result.end(), [&](const Feature& left,
                                                const Feature& right) {
        if (left.id == right.id) return false;
        const bool left_before = primary_less(left, right);
        const bool right_before = primary_less(right, left);
        if (left_before != right_before) {
            return options.descending ? right_before : left_before;
        }
        return left.id < right.id;
    });
    return result;
}

} // namespace lumen::microgate
