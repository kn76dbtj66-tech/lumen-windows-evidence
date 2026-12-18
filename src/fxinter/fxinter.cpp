#include "lumen/fxinter/fxinter.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <set>
#include <system_error>
#include <utility>

namespace lumen::fxinter {
namespace {

[[nodiscard]] bool valid_intensity(double value) {
    return std::isfinite(value) && value >= 0.0 && value <= 1.0;
}

[[nodiscard]] double canonical_intensity(double value) {
    return value == 0.0 ? 0.0 : value;
}

[[nodiscard]] std::string ascii_lower(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (const char ch : text) {
        if (ch >= 'A' && ch <= 'Z') {
            result.push_back(static_cast<char>(ch - 'A' + 'a'));
        } else {
            result.push_back(ch);
        }
    }
    return result;
}

[[nodiscard]] bool contains_lowered(
    std::string_view lowered_text,
    std::string_view lowered_needle) {
    return lowered_text.find(lowered_needle) != std::string_view::npos;
}

[[nodiscard]] bool is_safe_byte(unsigned char byte) {
    return (byte >= 'A' && byte <= 'Z')
        || (byte >= 'a' && byte <= 'z')
        || (byte >= '0' && byte <= '9')
        || byte == '_' || byte == '-' || byte == '.';
}

[[nodiscard]] std::string percent_encode(std::string_view value) {
    constexpr char digits[] = "0123456789ABCDEF";
    std::string result;
    for (const unsigned char byte : value) {
        if (is_safe_byte(byte)) {
            result.push_back(static_cast<char>(byte));
        } else {
            result.push_back('%');
            result.push_back(digits[(byte >> 4U) & 0x0FU]);
            result.push_back(digits[byte & 0x0FU]);
        }
    }
    return result;
}

[[nodiscard]] int hex_value(char ch) {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    return -1;
}

[[nodiscard]] std::optional<std::string> percent_decode(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (std::size_t index = 0; index < value.size();) {
        const unsigned char byte = static_cast<unsigned char>(value[index]);
        if (byte == '%') {
            if (index + 2U >= value.size()) {
                return std::nullopt;
            }
            const int high = hex_value(value[index + 1U]);
            const int low = hex_value(value[index + 2U]);
            if (high < 0 || low < 0) {
                return std::nullopt;
            }
            result.push_back(static_cast<char>((high << 4) | low));
            index += 3U;
        } else {
            if (!is_safe_byte(byte)) {
                return std::nullopt;
            }
            result.push_back(static_cast<char>(byte));
            ++index;
        }
    }
    return result;
}

[[nodiscard]] std::vector<std::string_view> split_tabs(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    while (true) {
        const std::size_t tab = line.find('\t', start);
        if (tab == std::string_view::npos) {
            fields.push_back(line.substr(start));
            break;
        }
        fields.push_back(line.substr(start, tab - start));
        start = tab + 1U;
    }
    return fields;
}

[[nodiscard]] std::optional<std::string> format_intensity(double value) {
    char buffer[64]{};
    const auto result = std::to_chars(
        buffer, buffer + sizeof(buffer), canonical_intensity(value),
        std::chars_format::general);
    if (result.ec != std::errc{}) {
        return std::nullopt;
    }
    return std::string(buffer, result.ptr);
}

} // namespace

bool EffectRegistry::add(Effect effect) {
    if (effect.id.empty() || effect.name.empty() || !valid_intensity(effect.intensity)) {
        return false;
    }
    effect.intensity = canonical_intensity(effect.intensity);
    const std::string id = effect.id;
    return effects_.emplace(id, std::move(effect)).second;
}

bool EffectRegistry::remove(std::string_view id) {
    return effects_.erase(std::string(id)) != 0U;
}

const Effect* EffectRegistry::find(std::string_view id) const {
    const auto found = effects_.find(std::string(id));
    return found == effects_.end() ? nullptr : &found->second;
}

std::vector<Effect> EffectRegistry::snapshot() const {
    std::vector<Effect> result;
    result.reserve(effects_.size());
    for (const auto& [id, effect] : effects_) {
        (void)id;
        result.push_back(effect);
    }
    return result;
}

std::vector<Effect> EffectRegistry::search(const SearchFilter& filter) const {
    const std::string text = ascii_lower(filter.text);
    const std::string category = ascii_lower(filter.category);
    const std::string tag = ascii_lower(filter.tag);
    std::vector<Effect> result;

    for (const auto& [id, effect] : effects_) {
        if (filter.enabled && effect.enabled != *filter.enabled) {
            continue;
        }
        if (!category.empty() && ascii_lower(effect.category) != category) {
            continue;
        }
        if (!tag.empty()) {
            const bool has_tag = std::any_of(
                effect.tags.begin(), effect.tags.end(),
                [&tag](const std::string& candidate) {
                    return ascii_lower(candidate) == tag;
                });
            if (!has_tag) {
                continue;
            }
        }
        if (!text.empty()) {
            bool matches = contains_lowered(ascii_lower(id), text)
                || contains_lowered(ascii_lower(effect.name), text)
                || contains_lowered(ascii_lower(effect.category), text);
            if (!matches && filter.include_tags_in_text) {
                matches = std::any_of(
                    effect.tags.begin(), effect.tags.end(),
                    [&text](const std::string& candidate) {
                        return contains_lowered(ascii_lower(candidate), text);
                    });
            }
            if (!matches) {
                continue;
            }
        }
        result.push_back(effect);
    }
    return result;
}

std::size_t EffectRegistry::size() const noexcept {
    return effects_.size();
}

BatchResult EffectRegistry::apply_batch(
    const std::vector<std::string_view>& ids,
    const EffectPatch& patch) {
    BatchResult result;
    if (!patch.enabled && !patch.intensity) {
        result.error = "batch requires at least one field";
        return result;
    }
    if (patch.intensity && !valid_intensity(*patch.intensity)) {
        result.error = "intensity must be finite and within [0, 1]";
        return result;
    }

    std::vector<std::string> unique_ids;
    unique_ids.reserve(ids.size());
    for (const std::string_view id : ids) {
        unique_ids.emplace_back(id);
    }
    std::sort(unique_ids.begin(), unique_ids.end());
    unique_ids.erase(std::unique(unique_ids.begin(), unique_ids.end()), unique_ids.end());

    for (const std::string& id : unique_ids) {
        auto found = effects_.find(id);
        if (found == effects_.end()) {
            result.missing.push_back(id);
            continue;
        }

        Effect& effect = found->second;
        bool changed = false;
        if (patch.enabled && effect.enabled != *patch.enabled) {
            effect.enabled = *patch.enabled;
            changed = true;
        }
        if (patch.intensity) {
            const double intensity = canonical_intensity(*patch.intensity);
            if (effect.intensity != intensity) {
                effect.intensity = intensity;
                changed = true;
            }
        }
        if (changed) {
            result.changed.push_back(id);
        }
    }
    return result;
}

BatchResult EffectRegistry::set_enabled(
    const std::vector<std::string_view>& ids,
    bool enabled) {
    EffectPatch patch;
    patch.enabled = enabled;
    return apply_batch(ids, patch);
}

BatchResult EffectRegistry::set_intensity(
    const std::vector<std::string_view>& ids,
    double intensity) {
    EffectPatch patch;
    patch.intensity = intensity;
    return apply_batch(ids, patch);
}

BatchResult EffectRegistry::apply_profile(const Profile& profile) {
    BatchResult result;
    std::vector<const EffectState*> states;
    states.reserve(profile.effects.size());
    std::set<std::string> seen;

    for (const EffectState& state : profile.effects) {
        if (state.id.empty() || !valid_intensity(state.intensity)) {
            result.error = "invalid profile entry";
            return result;
        }
        if (!seen.insert(state.id).second) {
            result.error = "duplicate profile effect id";
            return result;
        }
        states.push_back(&state);
    }

    std::sort(states.begin(), states.end(),
        [](const EffectState* left, const EffectState* right) {
            return left->id < right->id;
        });

    for (const EffectState* state : states) {
        auto found = effects_.find(state->id);
        if (found == effects_.end()) {
            result.missing.push_back(state->id);
            continue;
        }

        const double intensity = canonical_intensity(state->intensity);
        Effect& effect = found->second;
        if (effect.enabled != state->enabled || effect.intensity != intensity) {
            effect.enabled = state->enabled;
            effect.intensity = intensity;
            result.changed.push_back(state->id);
        }
    }
    return result;
}

Profile EffectRegistry::capture_profile(std::string name) const {
    Profile profile;
    profile.name = std::move(name);
    profile.effects.reserve(effects_.size());
    for (const auto& [id, effect] : effects_) {
        profile.effects.push_back({id, effect.enabled, effect.intensity});
    }
    return profile;
}

std::vector<AccessibilityNode> EffectRegistry::accessibility_nodes() const {
    std::vector<AccessibilityNode> nodes;
    nodes.reserve(effects_.size());
    for (const auto& [id, effect] : effects_) {
        AccessibilityNode node;
        node.id = id;
        node.label = effect.name;
        if (!effect.category.empty()) {
            node.label += " (" + effect.category + ")";
        }
        node.role = "effect";
        node.checked = effect.enabled;
        node.value = effect.intensity;
        node.value_text = format_intensity(effect.intensity).value_or("");
        node.actions = {
            AccessibleAction::Toggle,
            AccessibleAction::Enable,
            AccessibleAction::Disable,
            AccessibleAction::SetIntensity
        };
        nodes.push_back(std::move(node));
    }
    return nodes;
}

ActionResult EffectRegistry::perform_accessible_action(
    std::string_view id,
    AccessibleAction action,
    double value) {
    const auto found = effects_.find(std::string(id));
    if (found == effects_.end()) {
        return ActionResult::NotFound;
    }

    Effect& effect = found->second;
    switch (action) {
    case AccessibleAction::Toggle:
        effect.enabled = !effect.enabled;
        return ActionResult::Applied;
    case AccessibleAction::Enable:
        if (effect.enabled) {
            return ActionResult::NoChange;
        }
        effect.enabled = true;
        return ActionResult::Applied;
    case AccessibleAction::Disable:
        if (!effect.enabled) {
            return ActionResult::NoChange;
        }
        effect.enabled = false;
        return ActionResult::Applied;
    case AccessibleAction::SetIntensity:
        if (!valid_intensity(value)) {
            return ActionResult::InvalidValue;
        }
        value = canonical_intensity(value);
        if (effect.intensity == value) {
            return ActionResult::NoChange;
        }
        effect.intensity = value;
        return ActionResult::Applied;
    }
    return ActionResult::InvalidAction;
}

std::optional<std::string> encode_profile(const Profile& profile) {
    std::vector<const EffectState*> states;
    states.reserve(profile.effects.size());
    for (const EffectState& state : profile.effects) {
        if (state.id.empty() || !valid_intensity(state.intensity)) {
            return std::nullopt;
        }
        states.push_back(&state);
    }
    std::sort(states.begin(), states.end(),
        [](const EffectState* left, const EffectState* right) {
            return left->id < right->id;
        });
    for (std::size_t index = 1; index < states.size(); ++index) {
        if (states[index - 1U]->id == states[index]->id) {
            return std::nullopt;
        }
    }

    std::string encoded = "LFXP\t1\nN\t";
    encoded += percent_encode(profile.name);
    encoded.push_back('\n');
    for (const EffectState* state : states) {
        const auto intensity = format_intensity(state->intensity);
        if (!intensity) {
            return std::nullopt;
        }
        encoded += "E\t";
        encoded += percent_encode(state->id);
        encoded.push_back('\t');
        encoded.push_back(state->enabled ? '1' : '0');
        encoded.push_back('\t');
        encoded += *intensity;
        encoded.push_back('\n');
    }
    return encoded;
}

std::optional<Profile> decode_profile(std::string_view encoded) {
    if (encoded.empty()) {
        return std::nullopt;
    }

    std::vector<std::string_view> lines;
    std::size_t position = 0;
    while (position < encoded.size()) {
        const std::size_t newline = encoded.find('\n', position);
        if (newline == std::string_view::npos) {
            lines.push_back(encoded.substr(position));
            break;
        }
        lines.push_back(encoded.substr(position, newline - position));
        position = newline + 1U;
    }

    if (lines.size() < 2U || lines[0] != "LFXP\t1") {
        return std::nullopt;
    }

    const std::vector<std::string_view> name_fields = split_tabs(lines[1]);
    if (name_fields.size() != 2U || name_fields[0] != "N") {
        return std::nullopt;
    }
    const auto name = percent_decode(name_fields[1]);
    if (!name) {
        return std::nullopt;
    }

    Profile profile;
    profile.name = *name;
    std::set<std::string> seen;
    for (std::size_t index = 2U; index < lines.size(); ++index) {
        const std::vector<std::string_view> fields = split_tabs(lines[index]);
        if (fields.size() != 4U || fields[0] != "E") {
            return std::nullopt;
        }
        const auto id = percent_decode(fields[1]);
        if (!id || id->empty() || !seen.insert(*id).second) {
            return std::nullopt;
        }
        if (fields[2] != "0" && fields[2] != "1") {
            return std::nullopt;
        }

        double intensity = 0.0;
        const std::string_view number = fields[3];
        const auto parsed = std::from_chars(
            number.data(), number.data() + number.size(),
            intensity, std::chars_format::general);
        if (parsed.ec != std::errc{}
            || parsed.ptr != number.data() + number.size()
            || !valid_intensity(intensity)) {
            return std::nullopt;
        }

        profile.effects.push_back({
            *id,
            fields[2] == "1",
            canonical_intensity(intensity)
        });
    }
    return profile;
}

} // namespace lumen::fxinter
