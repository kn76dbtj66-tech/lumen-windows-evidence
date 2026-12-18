#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::runharvest {

enum class Platform { windows, linux_ci, macos };
enum class Compiler { msvc, gcc, clang };
enum class RunStatus { queued, running, passed, failed, cancelled };
enum class FailureKind { none, compile, test, timeout, link };
enum class RedClassification { expected_red, regression };
enum class SearchScope { run_fields, all };
enum class SortField {
    id, started_at, finished_at, status, platform, compiler, suite_duration_ms
};

struct SuiteResult {
    std::string suite_id;
    bool passed = false;
    std::uint64_t checks_total = 0;
    std::uint64_t checks_passed = 0;
    std::uint64_t duration_ms = 0;
    FailureKind failure_kind = FailureKind::none;
    std::vector<std::string> tags;
};

struct Run {
    std::string id;
    Platform platform = Platform::windows;
    Compiler compiler = Compiler::msvc;
    std::string commit;
    std::string started_at;
    std::string finished_at;
    RunStatus status = RunStatus::queued;
    std::vector<std::string> tags;
    std::vector<std::string> planned_suites;
    std::vector<SuiteResult> suites;
};

struct Query {
    std::string text;
    SearchScope scope = SearchScope::all;
    std::optional<Platform> platform;
    std::optional<Compiler> compiler;
    std::optional<RunStatus> status;
    std::optional<std::string> suite_id;
    std::optional<bool> suite_passed;
    SortField sort = SortField::started_at;
    bool descending = false;
};

struct Preset {
    std::string id;
    std::string name;
    Query query;
};

struct RunTemplate {
    std::string id;
    std::string name;
    Platform platform = Platform::windows;
    Compiler compiler = Compiler::msvc;
    std::string default_commit;
    std::vector<std::string> tags;
    std::vector<std::string> suite_ids;
};

struct RedSuite {
    std::string run_id;
    std::string suite_id;
    RedClassification classification = RedClassification::regression;
};

struct Evaluation {
    std::optional<std::string> first_green_windows_run_id;
    std::vector<RedSuite> red_suites;
    std::vector<std::string> flaky_suite_ids;
};

class Store {
public:
    std::map<std::string, Run, std::less<>> runs_by_id;
    std::set<std::string, std::less<>> expected_red_suites;
    std::map<std::string, Preset, std::less<>> presets_by_id;
    std::map<std::string, RunTemplate, std::less<>> templates_by_id;

    bool upsert_run(Run run);
    bool erase_run(std::string_view id);
    const Run* find_run(std::string_view id) const;

    bool upsert_preset(Preset preset);
    bool erase_preset(std::string_view id);
    const Preset* find_preset(std::string_view id) const;

    bool upsert_template(RunTemplate run_template);
    bool erase_template(std::string_view id);
    const RunTemplate* find_template(std::string_view id) const;

    void merge_from(const Store& other);
};

std::vector<Run> search(const Store& store, const Query& query);
std::vector<Run> search_preset(const Store& store, std::string_view preset_id);
Evaluation evaluate(const Store& store);

std::optional<Run> instantiate_template(
    const Store& store,
    std::string_view template_id,
    std::string run_id,
    std::string started_at,
    std::string commit_override = {});

std::string encode(const Store& store);
bool decode(std::string_view bytes, Store& output, std::string* error = nullptr);

} // namespace lumen::runharvest
