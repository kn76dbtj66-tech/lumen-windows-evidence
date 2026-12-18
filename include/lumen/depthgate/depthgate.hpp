#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::depthgate {

enum class GateState { missing, partial, pass };
enum class FeatureStatus { planned, partial, implemented, verified, blocked, missing };

struct ChecklistItem {
    std::string id;
    std::string label;
    GateState state = GateState::missing;
    std::string evidence;

    friend bool operator==(const ChecklistItem&, const ChecklistItem&) = default;
};

struct AIHooks {
    GateState read = GateState::missing;
    GateState suggest = GateState::missing;
    GateState preview = GateState::missing;
    GateState apply = GateState::missing;
    GateState teach = GateState::missing;
    GateState explain = GateState::missing;

    friend bool operator==(const AIHooks&, const AIHooks&) = default;
};

struct Performance {
    double budget = 0.0;
    std::string benchmark;
    GateState benchmark_state = GateState::missing;
    double measured = 0.0;

    friend bool operator==(const Performance&, const Performance&) = default;
};

struct Feature {
    std::string id;
    std::string name;
    std::vector<std::string> tags;
    FeatureStatus status = FeatureStatus::planned;
    std::vector<ChecklistItem> microfunctionalities;
    AIHooks ai_hooks;
    Performance perf;
    std::vector<std::string> evidence_links;

    friend bool operator==(const Feature&, const Feature&) = default;
};

struct Evaluation {
    bool depth_complete = false;
    FeatureStatus status = FeatureStatus::planned;
    std::vector<std::string> failures;
};

Evaluation evaluate(const Feature& feature);

// DG1 is a deterministic, percent-escaped, single-line format.
// Tags are encoded in sorted, unique order. Decoding consumes each field once.
std::string encode(const Feature& feature);
std::optional<Feature> decode(std::string_view encoded);
std::string encode_registry(const class Registry& registry);
std::optional<class Registry> decode_registry(std::string_view encoded);

class Registry {
public:
    bool upsert(Feature feature);
    bool erase(std::string_view id);
    Feature* find(std::string_view id);
    const Feature* find(std::string_view id) const;
    std::vector<Feature> values() const;
    std::size_t size() const noexcept;

    // Incoming records replace matching IDs as whole records.
    void merge(const Registry& incoming);

private:
    std::map<std::string, Feature, std::less<>> items_;
};

bool import_into(Registry& destination, std::string_view encoded);

enum class SortField { id, name, status };

std::vector<Feature> search(const Registry& registry, std::string_view text);
std::vector<Feature> filter(
    const Registry& registry,
    std::optional<FeatureStatus> status = std::nullopt,
    std::string_view exact_tag = {});
// Equal primary keys always use ascending ID as the tie-break.
void sort_features(
    std::vector<Feature>& features,
    SortField field,
    bool ascending = true);

// Built-in scaffolds never mark gates complete.
// Templates: "blank", "professional". Presets: "demo", "offline".
std::optional<Feature> make_template(std::string_view template_name, std::string id);
std::optional<Feature> make_preset(std::string_view preset_name, std::string id);

}  // namespace lumen::depthgate
