#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::aihgate {

enum class HookState { missing, planned, implemented, blocked };
enum class GateState { planned, partial, implemented, blocked };
enum class Hook { read, suggest, preview, apply, teach, explain };

struct HookRecord {
    HookState state = HookState::missing;
    std::string evidence;
    bool validated = false;
    bool undoable = false;

    friend bool operator==(const HookRecord&, const HookRecord&) = default;
};

struct AiHooks {
    HookRecord read;
    HookRecord suggest;
    HookRecord preview;
    HookRecord apply;
    HookRecord teach;
    HookRecord explain;

    HookRecord& at(Hook hook);
    const HookRecord& at(Hook hook) const;

    friend bool operator==(const AiHooks&, const AiHooks&) = default;
};

struct Feature {
    std::string id;
    std::string name;
    std::string description;
    std::vector<std::string> tags;
    AiHooks ai_hooks;

    friend bool operator==(const Feature&, const Feature&) = default;
};

struct FeatureGate {
    GateState state = GateState::planned;
    std::vector<std::string> deficiencies;
    bool physical_output_allowed = false;
};

FeatureGate evaluate(const Feature& feature);
Feature make_template(std::string id, std::string name);
std::vector<std::string> preset_names();
std::optional<Feature> make_preset(std::string_view preset, std::string id);

enum class SortBy { id, name, state };

struct SearchOptions {
    std::string query;
    std::string tag;
    std::optional<GateState> state;
    SortBy sort = SortBy::id;
    bool descending = false;
};

class Registry {
public:
    bool add(Feature feature);
    std::size_t merge(const Registry& other);
    const Feature* find(std::string_view id) const;
    std::vector<Feature> all() const;
    std::vector<Feature> search(const SearchOptions& options = {}) const;
    std::size_t size() const noexcept;

    std::string export_text() const;
    bool import_text(std::string_view text, bool merge_records = false);

private:
    std::map<std::string, Feature, std::less<>> entries_;
};

std::optional<Registry> decode(std::string_view text);

}  // namespace lumen::aihgate
