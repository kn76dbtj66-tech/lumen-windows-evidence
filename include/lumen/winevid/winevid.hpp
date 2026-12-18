#pragma once

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::winevid {

enum class Status { planned, partial, implemented, verified, blocked, missing };
enum class BuildKind { mingw, msvc, ci };
enum class SortKey { id, name, status, platform, preset };

std::string_view to_string(Status value) noexcept;
std::string_view to_string(BuildKind value) noexcept;

struct Evidence {
    BuildKind build_kind{BuildKind::ci};
    std::string platform;
    bool build_succeeded{false};
    std::string build_ref;
    bool run_succeeded{false};
    std::string run_ref;
    std::string artifact_format;
    std::string artifact_hash;
    std::string preset;
    std::size_t tests_passed{0};
    std::size_t tests_total{0};

    bool operator==(const Evidence&) const = default;
};

struct Feature {
    std::string id;
    std::string name;
    std::string summary;
    Status status{Status::planned};
    std::string platform;
    std::string preset;
    std::set<std::string, std::less<>> tags;
    std::vector<Evidence> evidence;
};

struct Preset {
    std::string name;
    BuildKind build_kind{BuildKind::ci};
    std::string platform;
    std::size_t expected_tests{0};
};

struct FeatureTemplate {
    std::string name;
    std::string summary;
    std::string preset;
    std::set<std::string, std::less<>> tags;
};

struct Query {
    std::string text;
    std::optional<Status> status;
    std::string platform;
    std::string preset;
    std::string tag;
    SortKey sort{SortKey::id};
    bool descending{false};
};

struct GateResult {
    bool eligible{false};
    std::optional<std::size_t> evidence_index;
    std::vector<std::string> reasons;
};

using FeatureMap = std::map<std::string, Feature, std::less<>>;
using PresetMap = std::map<std::string, Preset, std::less<>>;
using TemplateMap = std::map<std::string, FeatureTemplate, std::less<>>;

class Registry {
public:
    bool upsert_feature(Feature feature);
    bool erase_feature(std::string_view id);
    Feature* find_feature(std::string_view id) noexcept;
    const Feature* find_feature(std::string_view id) const noexcept;
    bool add_evidence(std::string_view id, Evidence evidence);

    bool upsert_preset(Preset preset);
    bool upsert_template(FeatureTemplate feature_template);
    bool apply_preset(std::string_view feature_id, std::string_view preset_name);
    bool apply_template(std::string id, std::string template_name,
                        std::string feature_name = {});

    std::vector<Feature> search(const Query& query = {}) const;

    // Incoming scalar fields win. Tags and evidence are unioned; evidence is
    // deduplicated by exact value. Presets and templates are replaced by name.
    void merge(const Registry& incoming);

    GateResult convert_to_windows(std::string_view id);

    const FeatureMap& features() const noexcept;
    const PresetMap& presets() const noexcept;
    const TemplateMap& templates() const noexcept;

    std::string export_text() const;
    bool import_text(std::string_view text, std::string* error = nullptr);

private:
    FeatureMap features_;
    PresetMap presets_;
    TemplateMap templates_;

    friend std::string encode(const Registry& registry);
    friend bool decode(std::string_view text, Registry& registry,
                       std::string* error);
};

GateResult evaluate_windows_gate(const Feature& feature);
std::string encode(const Registry& registry);
bool decode(std::string_view text, Registry& registry,
            std::string* error = nullptr);

} // namespace lumen::winevid
