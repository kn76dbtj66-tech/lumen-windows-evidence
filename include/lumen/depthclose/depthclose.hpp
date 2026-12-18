#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::depthclose {

enum class MicroKind { Interaction, Data, Robustness };
enum class Readiness { Incomplete, VerifiedReady };
enum class GapState { Missing, Failed };
enum class SortKey { Id, Title, Closure };
enum class ReadinessFilter { Any, Incomplete, VerifiedReady };

struct MicroItem {
    MicroKind kind = MicroKind::Interaction;
    std::string id;
    std::string title;
    bool complete = false;
};

struct AiHooks {
    bool read = false;
    bool suggest = false;
    bool preview = false;
    bool apply = false;
    bool teach = false;
    bool explain = false;
};

struct PerfBudget {
    bool budget_defined = false;
    bool benchmarked = false;
    bool within_budget = false;
    double budget_ms = 0.0;
    double measured_ms = 0.0;
};

struct Evidence {
    bool build = false;
    bool tests = false;
    bool screenshot = false;
};

struct Row {
    std::string id;
    std::string title;
    std::vector<std::string> tags;
    std::vector<MicroItem> micro;
    AiHooks ai;
    PerfBudget perf;
    Evidence evidence;
};

struct Section {
    std::string id;
    std::string title;
    std::vector<std::string> tags;
    std::map<std::string, Row, std::less<>> rows;
};

struct RowTemplate {
    std::string id;
    std::string title;
    std::vector<std::string> tags;
    std::vector<MicroItem> micro;
    AiHooks ai;
    PerfBudget perf;
    Evidence evidence;
};

struct Preset {
    std::string id;
    std::string title;
    std::vector<std::string> template_ids;
};

struct Gap {
    std::string section_id;
    std::string row_id;
    std::string item;
    GapState state = GapState::Failed;
};

struct SearchOptions {
    std::string text;
    ReadinessFilter readiness = ReadinessFilter::Any;
    std::optional<MicroKind> micro_kind;
    SortKey sort = SortKey::Id;
    bool descending = false;
};

struct RowView {
    std::string section_id;
    std::string id;
    std::string title;
    double closure = 0.0;
    Readiness readiness = Readiness::Incomplete;
};

std::string_view kind_name(MicroKind kind);
bool verified_ready(const Row& row);
double closure(const Row& row);

class Tracker {
public:
    std::map<std::string, Section, std::less<>> sections;
    std::map<std::string, RowTemplate, std::less<>> templates;
    std::map<std::string, Preset, std::less<>> presets;

    bool add_section(Section section);
    bool add_row(std::string_view section_id, Row row);
    bool register_template(RowTemplate row_template);
    bool register_preset(Preset preset);
    bool apply_template(std::string_view section_id,
                        std::string_view template_id,
                        std::string_view row_id = {});
    bool apply_preset(std::string_view section_id, std::string_view preset_id);

    const Section* find_section(std::string_view id) const;
    double section_closure(std::string_view section_id) const;
    double overall_closure() const;
    std::vector<Gap> missing_items() const;
    std::vector<RowView> search(const SearchOptions& options = {}) const;

    // Duplicate sections merge tags and rows. Existing titles and template
    // definitions win; duplicate checklist and flag completions merge with OR.
    void merge_from(const Tracker& other);

    std::string encode() const;
    static bool decode(std::string_view data, Tracker& output,
                       std::string* error = nullptr);
};

}  // namespace lumen::depthclose
