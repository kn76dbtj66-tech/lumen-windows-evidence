#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::cigate {

enum class State { pending, passed, failed, skipped };
enum class SortBy { id, name, preset };

std::string_view to_string(State state);
std::optional<State> parse_state(std::string_view value);

struct Step {
    std::string id;
    std::string name;
    State state = State::pending;
    std::string detail;
    std::vector<std::string> tags;
    bool operator==(const Step&) const = default;
};

struct Job {
    std::string id;
    std::string name;
    State state = State::pending;
    std::string detail;
    std::vector<std::string> tags;
    std::vector<Step> steps;
    bool operator==(const Job&) const = default;
};

struct Workflow {
    std::string id;
    std::string name;
    std::string preset_id;
    bool first_run = true;
    std::size_t expected_test_count = 0;
    std::size_t reported_test_count = 0;
    std::vector<std::string> matrix;
    std::vector<std::string> required_artifacts;
    std::vector<std::string> produced_artifacts;
    std::vector<std::string> tags;
    std::vector<Job> jobs;
    bool operator==(const Workflow&) const = default;
};

struct Preset {
    std::string id;
    std::vector<std::string> allowed_matrix;
    std::vector<std::string> required_matrix;
    Workflow workflow_template;
    bool operator==(const Preset&) const = default;
};

struct SearchOptions {
    std::string text;
    std::optional<State> state;
    std::string tag;
    SortBy sort = SortBy::id;
    bool include_tags = true;
};

struct Readiness {
    bool ready = false;
    bool ci_ran = false;
    std::vector<std::string> blockers;
};

struct ImportResult {
    bool ok = false;
    std::size_t imported = 0;
    std::vector<std::string> errors;
};

using WorkflowMap = std::map<std::string, Workflow, std::less<>>;
using PresetMap = std::map<std::string, Preset, std::less<>>;

class Registry {
public:
    Registry();

    bool add_workflow(Workflow workflow);
    bool merge_workflow(Workflow workflow);
    bool erase_workflow(std::string_view id);
    const Workflow* find(std::string_view id) const;

    bool add_preset(Preset preset);
    const Preset* find_preset(std::string_view id) const;
    std::optional<Workflow> make_from_template(
        std::string_view preset_id, std::string_view workflow_id) const;

    const WorkflowMap& workflows() const;
    const PresetMap& presets() const;
    std::vector<Workflow> search(const SearchOptions& options = {}) const;

    std::string export_text() const;
    ImportResult import_text(std::string_view text, bool merge = true);

private:
    WorkflowMap workflows_;
    PresetMap presets_;
};

std::vector<std::string> validate_matrix(
    const Workflow& workflow, const Preset& preset);
Readiness evaluate_first_run(const Workflow& workflow, const Registry& registry);

std::string encode(const Workflow& workflow);
std::optional<Workflow> decode(std::string_view encoded);

}  // namespace lumen::cigate
