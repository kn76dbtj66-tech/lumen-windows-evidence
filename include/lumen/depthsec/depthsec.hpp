#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::depthsec {

inline constexpr std::size_t default_microfunctionalities = 28;
inline constexpr std::string_view default_scope = "windows1";

enum class FeatureStatus {
    planned,
    partial,
    implemented,
    verified,
    blocked,
    missing
};

enum class AiHooksState {
    absent,
    partial,
    implemented
};

enum class PerfState {
    unmeasured,
    measured,
    over_budget
};

using FeatureCounts = std::map<FeatureStatus, std::size_t>;

struct Section {
    std::string id;
    std::string name;
    std::string scope;
    std::string description;
    FeatureCounts feature_counts;
    std::size_t micro_done = 0;
    std::size_t micro_total = 0;
    AiHooksState ai_hooks = AiHooksState::absent;
    PerfState perf = PerfState::unmeasured;
    std::size_t depth_complete_count = 0;
    std::string windows_evidence;
    std::vector<std::string> tags;
};

struct ClosureEvaluation {
    bool feature_statuses_ready = false;
    bool microfunctionalities_ready = false;
    bool ai_hooks_ready = false;
    bool performance_ready = false;
    bool depth_count_ready = false;
    bool windows_evidence_present = false;
    bool ready = false;
    std::vector<std::string> unmet;
};

struct SectionTemplate {
    std::string id;
    std::string label;
    std::size_t micro_total = 0;
};

enum class ImportMode {
    replace,
    merge
};

enum class SortBy {
    id,
    name,
    scope,
    feature_count,
    closure_readiness
};

struct SearchFilter {
    std::string text;
    std::optional<std::string> exact_scope;
    std::optional<FeatureStatus> feature_status;
    std::optional<AiHooksState> ai_hooks;
    std::optional<PerfState> perf;
    std::optional<bool> closure_ready;
};

struct SearchOptions {
    SearchFilter filter;
    SortBy sort_by = SortBy::id;
    bool descending = false;
};

std::string_view status_name(FeatureStatus status);
std::string_view ai_hooks_name(AiHooksState state);
std::string_view perf_name(PerfState state);

bool valid_section(const Section& section, std::string* error = nullptr);
ClosureEvaluation evaluate_closure(const Section& section);

// Merge is idempotent for counters: it retains the greater value in each
// field. Conflicting non-empty text fields retain the destination value.
Section merge_sections(const Section& destination, const Section& source);

std::vector<SectionTemplate> section_templates();
std::optional<Section> make_from_template(
    std::string_view template_id,
    std::string id,
    std::string* error = nullptr);

std::optional<std::string> encode_section(
    const Section& section,
    std::string* error = nullptr);
std::optional<Section> decode_section(
    std::string_view encoded,
    std::string* error = nullptr);

class Registry {
public:
    bool upsert(Section section, std::string* error = nullptr);
    bool merge(const Section& section, std::string* error = nullptr);
    bool erase(std::string_view id);
    void clear();

    const Section* find(std::string_view id) const;
    Section* find(std::string_view id);
    std::vector<Section> sections() const;
    std::size_t size() const;

private:
    std::map<std::string, Section, std::less<>> sections_;
};

std::string export_registry(const Registry& registry);
bool import_registry(
    Registry& registry,
    std::string_view encoded,
    ImportMode mode = ImportMode::replace,
    std::string* error = nullptr);

std::vector<Section> search(
    const Registry& registry,
    const SearchOptions& options = {});

} // namespace lumen::depthsec
