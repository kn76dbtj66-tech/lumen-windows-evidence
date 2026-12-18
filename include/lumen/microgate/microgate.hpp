#pragma once

#include <array>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::microgate {

enum class ItemState { todo, done, blocked };
enum class GateStatus { incomplete, complete };
enum class ImportMode { merge, replace };
enum class SortField { id, title, completion };

struct CheckItem {
    std::string key;
    ItemState state = ItemState::todo;
    std::string evidence;

    friend bool operator==(const CheckItem&, const CheckItem&) = default;
};

struct Feature {
    std::string id;
    std::string title;
    std::string summary;
    std::vector<std::string> tags;
    std::vector<CheckItem> checklist;

    friend bool operator==(const Feature&, const Feature&) = default;
};

struct GateResult {
    GateStatus status = GateStatus::incomplete;
    std::size_t completed = 0;
    std::size_t total = 0;
    std::vector<std::string> missing;

    bool is_complete() const noexcept { return status == GateStatus::complete; }
};

struct Preset {
    std::string id;
    std::string name;
    Feature prototype;
};

struct SearchOptions {
    std::string text;
    std::optional<ItemState> item_state;
    std::optional<bool> gate_complete;
    std::string tag;
    SortField sort = SortField::id;
    bool descending = false;
};

const std::array<std::string_view, 28>& checklist_keys() noexcept;
Feature make_feature(std::string id, std::string title);
GateResult evaluate(const Feature& feature);
std::string encode(const Feature& feature);
std::optional<Feature> decode(std::string_view input);

class Registry {
public:
    bool upsert(Feature feature);
    bool erase(std::string_view id);
    const Feature* find(std::string_view id) const;
    std::vector<Feature> all() const;
    std::vector<Feature> export_features() const;
    bool import_features(const std::vector<Feature>& features,
                         ImportMode mode = ImportMode::merge);
    void merge(const Registry& other);

    bool add_preset(Preset preset);
    const Preset* find_preset(std::string_view id) const;
    std::optional<Feature> instantiate(std::string_view preset_id,
                                       std::string new_id) const;

    std::vector<Feature> search(const SearchOptions& options = {}) const;

private:
    std::map<std::string, Feature, std::less<>> features_;
    std::map<std::string, Preset, std::less<>> presets_;
};

} // namespace lumen::microgate
