#include "lumen/runharvest/runharvest.hpp"

#include <algorithm>
#include <charconv>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace lumen::runharvest {
namespace {

template <class T>
void sort_unique(std::vector<T>& values) {
    std::sort(values.begin(), values.end());
    values.erase(std::unique(values.begin(), values.end()), values.end());
}

bool valid_run(const Run& run) {
    if (run.id.empty()) return false;
    for (const auto& suite : run.suites) {
        if (suite.suite_id.empty() || suite.checks_passed > suite.checks_total) return false;
    }
    return true;
}

void canonicalize_suite(SuiteResult& suite) {
    sort_unique(suite.tags);
}

void canonicalize_run(Run& run) {
    sort_unique(run.tags);
    sort_unique(run.planned_suites);
    std::map<std::string, SuiteResult, std::less<>> suites;
    for (auto& suite : run.suites) {
        canonicalize_suite(suite);
        suites[suite.suite_id] = std::move(suite);
    }
    run.suites.clear();
    for (auto& entry : suites) run.suites.push_back(std::move(entry.second));
}

void canonicalize_template(RunTemplate& run_template) {
    sort_unique(run_template.tags);
    sort_unique(run_template.suite_ids);
}

void merge_run(Run& target, const Run& incoming) {
    Run merged = incoming;
    merged.tags.insert(merged.tags.end(), target.tags.begin(), target.tags.end());
    merged.planned_suites.insert(
        merged.planned_suites.end(), target.planned_suites.begin(), target.planned_suites.end());
    for (const auto& old_suite : target.suites) {
        const auto found = std::find_if(
            merged.suites.begin(), merged.suites.end(),
            [&old_suite](const SuiteResult& suite) { return suite.suite_id == old_suite.suite_id; });
        if (found == merged.suites.end()) merged.suites.push_back(old_suite);
    }
    canonicalize_run(merged);
    target = std::move(merged);
}

void merge_template(RunTemplate& target, const RunTemplate& incoming) {
    RunTemplate merged = incoming;
    merged.tags.insert(merged.tags.end(), target.tags.begin(), target.tags.end());
    merged.suite_ids.insert(merged.suite_ids.end(), target.suite_ids.begin(), target.suite_ids.end());
    canonicalize_template(merged);
    target = std::move(merged);
}

const char* name(Platform value) {
    switch (value) {
    case Platform::windows: return "windows";
    case Platform::linux_ci: return "linux";
    case Platform::macos: return "macos";
    }
    return "";
}

const char* name(Compiler value) {
    switch (value) {
    case Compiler::msvc: return "msvc";
    case Compiler::gcc: return "gcc";
    case Compiler::clang: return "clang";
    }
    return "";
}

const char* name(RunStatus value) {
    switch (value) {
    case RunStatus::queued: return "queued";
    case RunStatus::running: return "running";
    case RunStatus::passed: return "passed";
    case RunStatus::failed: return "failed";
    case RunStatus::cancelled: return "cancelled";
    }
    return "";
}

const char* name(FailureKind value) {
    switch (value) {
    case FailureKind::none: return "none";
    case FailureKind::compile: return "compile";
    case FailureKind::test: return "test";
    case FailureKind::timeout: return "timeout";
    case FailureKind::link: return "link";
    }
    return "";
}

const char* name(SearchScope value) {
    switch (value) {
    case SearchScope::run_fields: return "run_fields";
    case SearchScope::all: return "all";
    }
    return "";
}

const char* name(SortField value) {
    switch (value) {
    case SortField::id: return "id";
    case SortField::started_at: return "started_at";
    case SortField::finished_at: return "finished_at";
    case SortField::status: return "status";
    case SortField::platform: return "platform";
    case SortField::compiler: return "compiler";
    case SortField::suite_duration_ms: return "suite_duration_ms";
    }
    return "";
}

bool parse(std::string_view text, Platform& value) {
    if (text == "windows") value = Platform::windows;
    else if (text == "linux") value = Platform::linux_ci;
    else if (text == "macos") value = Platform::macos;
    else return false;
    return true;
}

bool parse(std::string_view text, Compiler& value) {
    if (text == "msvc") value = Compiler::msvc;
    else if (text == "gcc") value = Compiler::gcc;
    else if (text == "clang") value = Compiler::clang;
    else return false;
    return true;
}

bool parse(std::string_view text, RunStatus& value) {
    if (text == "queued") value = RunStatus::queued;
    else if (text == "running") value = RunStatus::running;
    else if (text == "passed") value = RunStatus::passed;
    else if (text == "failed") value = RunStatus::failed;
    else if (text == "cancelled") value = RunStatus::cancelled;
    else return false;
    return true;
}

bool parse(std::string_view text, FailureKind& value) {
    if (text == "none") value = FailureKind::none;
    else if (text == "compile") value = FailureKind::compile;
    else if (text == "test") value = FailureKind::test;
    else if (text == "timeout") value = FailureKind::timeout;
    else if (text == "link") value = FailureKind::link;
    else return false;
    return true;
}

bool parse(std::string_view text, SearchScope& value) {
    if (text == "run_fields") value = SearchScope::run_fields;
    else if (text == "all") value = SearchScope::all;
    else return false;
    return true;
}

bool parse(std::string_view text, SortField& value) {
    if (text == "id") value = SortField::id;
    else if (text == "started_at") value = SortField::started_at;
    else if (text == "finished_at") value = SortField::finished_at;
    else if (text == "status") value = SortField::status;
    else if (text == "platform") value = SortField::platform;
    else if (text == "compiler") value = SortField::compiler;
    else if (text == "suite_duration_ms") value = SortField::suite_duration_ms;
    else return false;
    return true;
}

std::string escape(std::string_view text) {
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string result;
    for (const unsigned char byte : text) {
        if ((byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') ||
            (byte >= '0' && byte <= '9') || byte == '-' || byte == '_' ||
            byte == '.' || byte == '~') {
            result.push_back(static_cast<char>(byte));
        } else {
            result.push_back('%');
            result.push_back(hex[byte >> 4U]);
            result.push_back(hex[byte & 0x0FU]);
        }
    }
    return result;
}

int hex_value(char value) {
    if (value >= '0' && value <= '9') return value - '0';
    if (value >= 'A' && value <= 'F') return value - 'A' + 10;
    if (value >= 'a' && value <= 'f') return value - 'a' + 10;
    return -1;
}

bool unescape(std::string_view text, std::string& result) {
    result.clear();
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '%') {
            result.push_back(text[i]);
            continue;
        }
        if (i + 2U >= text.size()) return false;
        const int high = hex_value(text[i + 1U]);
        const int low = hex_value(text[i + 2U]);
        if (high < 0 || low < 0) return false;
        result.push_back(static_cast<char>((high << 4) | low));
        i += 2U;
    }
    return true;
}

void append_record(std::string& output, std::initializer_list<std::string> fields) {
    bool first = true;
    for (const auto& field : fields) {
        if (!first) output.push_back('|');
        first = false;
        output += escape(field);
    }
    output.push_back('\n');
}

std::vector<std::string_view> split(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    while (start <= line.size()) {
        const std::size_t end = line.find('|', start);
        if (end == std::string_view::npos) {
            fields.push_back(line.substr(start));
            break;
        }
        fields.push_back(line.substr(start, end - start));
        start = end + 1U;
    }
    return fields;
}

bool decode_fields(std::string_view line, std::vector<std::string>& fields) {
    fields.clear();
    for (const auto raw : split(line)) {
        fields.emplace_back();
        if (!unescape(raw, fields.back())) return false;
    }
    return true;
}

bool parse_bool(std::string_view text, bool& value) {
    if (text == "0") value = false;
    else if (text == "1") value = true;
    else return false;
    return true;
}

template <class T>
bool parse_unsigned(std::string_view text, T& value) {
    if (text.empty()) return false;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}

void set_error(std::string* error, std::string message) {
    if (error != nullptr) *error = std::move(message);
}

char ascii_lower(char value) {
    if (value >= 'A' && value <= 'Z') return static_cast<char>(value - 'A' + 'a');
    return value;
}

bool contains_ci(std::string_view text, std::string_view query) {
    if (query.empty()) return true;
    if (query.size() > text.size()) return false;
    for (std::size_t start = 0; start + query.size() <= text.size(); ++start) {
        bool equal = true;
        for (std::size_t i = 0; i < query.size(); ++i) {
            if (ascii_lower(text[start + i]) != ascii_lower(query[i])) {
                equal = false;
                break;
            }
        }
        if (equal) return true;
    }
    return false;
}

bool text_matches(const Run& run, const Query& query) {
    if (query.text.empty()) return true;
    if (contains_ci(run.id, query.text) || contains_ci(run.commit, query.text) ||
        contains_ci(run.started_at, query.text) || contains_ci(run.finished_at, query.text) ||
        contains_ci(name(run.platform), query.text) ||
        contains_ci(name(run.compiler), query.text) ||
        contains_ci(name(run.status), query.text)) return true;
    for (const auto& tag : run.tags) if (contains_ci(tag, query.text)) return true;
    if (query.scope == SearchScope::run_fields) return false;
    for (const auto& suite_id : run.planned_suites) {
        if (contains_ci(suite_id, query.text)) return true;
    }
    for (const auto& suite : run.suites) {
        if (contains_ci(suite.suite_id, query.text) ||
            contains_ci(name(suite.failure_kind), query.text)) return true;
        for (const auto& tag : suite.tags) if (contains_ci(tag, query.text)) return true;
    }
    return false;
}

bool suite_filter_matches(const Run& run, const Query& query) {
    if (!query.suite_id && !query.suite_passed) return true;
    for (const auto& suite : run.suites) {
        if (query.suite_id && suite.suite_id != *query.suite_id) continue;
        if (query.suite_passed && suite.passed != *query.suite_passed) continue;
        return true;
    }
    if (query.suite_id && !query.suite_passed) {
        return std::find(run.planned_suites.begin(), run.planned_suites.end(),
                         *query.suite_id) != run.planned_suites.end();
    }
    return false;
}

std::uint64_t total_duration(const Run& run) {
    std::uint64_t total = 0;
    for (const auto& suite : run.suites) {
        if (std::numeric_limits<std::uint64_t>::max() - total < suite.duration_ms) {
            return std::numeric_limits<std::uint64_t>::max();
        }
        total += suite.duration_ms;
    }
    return total;
}

template <class T>
int compare(const T& left, const T& right) {
    return left < right ? -1 : (right < left ? 1 : 0);
}

int compare_primary(const Run& left, const Run& right, SortField field) {
    switch (field) {
    case SortField::id: return compare(left.id, right.id);
    case SortField::started_at: return compare(left.started_at, right.started_at);
    case SortField::finished_at: return compare(left.finished_at, right.finished_at);
    case SortField::status:
        return compare(static_cast<int>(left.status), static_cast<int>(right.status));
    case SortField::platform:
        return compare(static_cast<int>(left.platform), static_cast<int>(right.platform));
    case SortField::compiler:
        return compare(static_cast<int>(left.compiler), static_cast<int>(right.compiler));
    case SortField::suite_duration_ms:
        return compare(total_duration(left), total_duration(right));
    }
    return 0;
}

} // namespace

bool Store::upsert_run(Run run) {
    canonicalize_run(run);
    if (!valid_run(run)) return false;
    runs_by_id[run.id] = std::move(run);
    return true;
}

bool Store::erase_run(std::string_view id) {
    return runs_by_id.erase(std::string(id)) != 0U;
}

const Run* Store::find_run(std::string_view id) const {
    const auto found = runs_by_id.find(id);
    return found == runs_by_id.end() ? nullptr : &found->second;
}

bool Store::upsert_preset(Preset preset) {
    if (preset.id.empty()) return false;
    presets_by_id[preset.id] = std::move(preset);
    return true;
}

bool Store::erase_preset(std::string_view id) {
    return presets_by_id.erase(std::string(id)) != 0U;
}

const Preset* Store::find_preset(std::string_view id) const {
    const auto found = presets_by_id.find(id);
    return found == presets_by_id.end() ? nullptr : &found->second;
}

bool Store::upsert_template(RunTemplate run_template) {
    if (run_template.id.empty()) return false;
    for (const auto& suite_id : run_template.suite_ids) if (suite_id.empty()) return false;
    canonicalize_template(run_template);
    templates_by_id[run_template.id] = std::move(run_template);
    return true;
}

bool Store::erase_template(std::string_view id) {
    return templates_by_id.erase(std::string(id)) != 0U;
}

const RunTemplate* Store::find_template(std::string_view id) const {
    const auto found = templates_by_id.find(id);
    return found == templates_by_id.end() ? nullptr : &found->second;
}

void Store::merge_from(const Store& other) {
    if (this == &other) return;
    for (const auto& entry : other.runs_by_id) {
        const auto found = runs_by_id.find(entry.first);
        if (found == runs_by_id.end()) runs_by_id.emplace(entry.first, entry.second);
        else merge_run(found->second, entry.second);
    }
    expected_red_suites.insert(other.expected_red_suites.begin(), other.expected_red_suites.end());
    for (const auto& entry : other.presets_by_id) presets_by_id[entry.first] = entry.second;
    for (const auto& entry : other.templates_by_id) {
        const auto found = templates_by_id.find(entry.first);
        if (found == templates_by_id.end()) templates_by_id.emplace(entry.first, entry.second);
        else merge_template(found->second, entry.second);
    }
}

std::vector<Run> search(const Store& store, const Query& query) {
    std::vector<Run> results;
    for (const auto& entry : store.runs_by_id) {
        const Run& run = entry.second;
        if (query.platform && run.platform != *query.platform) continue;
        if (query.compiler && run.compiler != *query.compiler) continue;
        if (query.status && run.status != *query.status) continue;
        if (!suite_filter_matches(run, query) || !text_matches(run, query)) continue;
        results.push_back(run);
    }
    std::sort(results.begin(), results.end(), [&query](const Run& left, const Run& right) {
        int order = compare_primary(left, right, query.sort);
        if (query.descending) order = -order;
        if (order != 0) return order < 0;
        return left.id < right.id;
    });
    return results;
}

std::vector<Run> search_preset(const Store& store, std::string_view preset_id) {
    const Preset* preset = store.find_preset(preset_id);
    return preset == nullptr ? std::vector<Run>{} : search(store, preset->query);
}

Evaluation evaluate(const Store& store) {
    Evaluation result;
    std::map<std::string, unsigned, std::less<>> outcomes;
    for (const auto& entry : store.runs_by_id) {
        const Run& run = entry.second;
        const bool completed = run.status == RunStatus::passed || run.status == RunStatus::failed;
        if (run.platform == Platform::windows && run.status == RunStatus::passed &&
            std::all_of(run.suites.begin(), run.suites.end(),
                        [](const SuiteResult& suite) { return suite.passed; })) {
            if (!result.first_green_windows_run_id) {
                result.first_green_windows_run_id = run.id;
            } else {
                const Run* current = store.find_run(*result.first_green_windows_run_id);
                if (current != nullptr &&
                    (run.started_at < current->started_at ||
                     (run.started_at == current->started_at && run.id < current->id))) {
                    result.first_green_windows_run_id = run.id;
                }
            }
        }
        if (!completed) continue;
        for (const auto& suite : run.suites) {
            unsigned& mask = outcomes[suite.suite_id];
            mask |= suite.passed ? 1U : 2U;
            if (!suite.passed) {
                result.red_suites.push_back({
                    run.id, suite.suite_id,
                    store.expected_red_suites.contains(suite.suite_id)
                        ? RedClassification::expected_red
                        : RedClassification::regression
                });
            }
        }
    }
    for (const auto& entry : outcomes) {
        if (entry.second == 3U) result.flaky_suite_ids.push_back(entry.first);
    }
    return result;
}

std::optional<Run> instantiate_template(
    const Store& store,
    std::string_view template_id,
    std::string run_id,
    std::string started_at,
    std::string commit_override) {
    const RunTemplate* source = store.find_template(template_id);
    if (source == nullptr || run_id.empty()) return std::nullopt;
    Run run;
    run.id = std::move(run_id);
    run.platform = source->platform;
    run.compiler = source->compiler;
    run.commit = commit_override.empty() ? source->default_commit : std::move(commit_override);
    run.started_at = std::move(started_at);
    run.status = RunStatus::queued;
    run.tags = source->tags;
    run.planned_suites = source->suite_ids;
    return run;
}

std::string encode(const Store& store) {
    std::string output = "LUMEN_RUNHARVEST_V1\n";
    for (const auto& entry : store.runs_by_id) {
        Run run = entry.second;
        canonicalize_run(run);
        append_record(output, {"RUN", run.id, name(run.platform), name(run.compiler), run.commit,
                               run.started_at, run.finished_at, name(run.status)});
        for (const auto& tag : run.tags) append_record(output, {"RTAG", run.id, tag});
        for (const auto& suite_id : run.planned_suites) {
            append_record(output, {"PLAN", run.id, suite_id});
        }
        for (const auto& suite : run.suites) {
            append_record(output, {"SUITE", run.id, suite.suite_id,
                                   suite.passed ? "1" : "0",
                                   std::to_string(suite.checks_total),
                                   std::to_string(suite.checks_passed),
                                   std::to_string(suite.duration_ms),
                                   name(suite.failure_kind)});
            for (const auto& tag : suite.tags) append_record(output, {"STAG", run.id, suite.suite_id, tag});
        }
    }
    for (const auto& suite_id : store.expected_red_suites) {
        append_record(output, {"EXPECT", suite_id});
    }
    for (const auto& entry : store.presets_by_id) {
        const Preset& preset = entry.second;
        const Query& query = preset.query;
        append_record(output, {
            "PRESET", preset.id, preset.name, query.text, name(query.scope),
            query.platform ? "1" : "0", query.platform ? name(*query.platform) : "",
            query.compiler ? "1" : "0", query.compiler ? name(*query.compiler) : "",
            query.status ? "1" : "0", query.status ? name(*query.status) : "",
            query.suite_id ? "1" : "0", query.suite_id.value_or(""),
            query.suite_passed ? "1" : "0",
            query.suite_passed ? (*query.suite_passed ? "1" : "0") : "",
            name(query.sort), query.descending ? "1" : "0"
        });
    }
    for (const auto& entry : store.templates_by_id) {
        const RunTemplate& run_template = entry.second;
        append_record(output, {"TEMPLATE", run_template.id, run_template.name,
                               name(run_template.platform), name(run_template.compiler),
                               run_template.default_commit});
        auto tags = run_template.tags;
        auto suites = run_template.suite_ids;
        sort_unique(tags);
        sort_unique(suites);
        for (const auto& tag : tags) append_record(output, {"TTAG", run_template.id, tag});
        for (const auto& suite_id : suites) {
            append_record(output, {"TSUITE", run_template.id, suite_id});
        }
    }
    return output;
}

bool decode(std::string_view bytes, Store& output, std::string* error) {
    constexpr std::string_view header = "LUMEN_RUNHARVEST_V1";
    if (bytes.size() <= header.size() || bytes.substr(0, header.size()) != header ||
        bytes[header.size()] != '\n') {
        set_error(error, "invalid header");
        return false;
    }

    Store parsed;
    std::size_t position = header.size() + 1U;
    std::size_t line_number = 1U;
    while (position < bytes.size()) {
        ++line_number;
        const std::size_t end = bytes.find('\n', position);
        const std::string_view line = end == std::string_view::npos
            ? bytes.substr(position) : bytes.substr(position, end - position);
        position = end == std::string_view::npos ? bytes.size() : end + 1U;
        if (line.empty()) {
            set_error(error, "empty record at line " + std::to_string(line_number));
            return false;
        }

        std::vector<std::string> fields;
        if (!decode_fields(line, fields)) {
            set_error(error, "bad escape at line " + std::to_string(line_number));
            return false;
        }
        const auto count = fields.size();
        const auto& type = fields[0];

        if (type == "RUN") {
            Run run;
            if (count != 8U || !parse(fields[2], run.platform) ||
                !parse(fields[3], run.compiler) || !parse(fields[7], run.status)) {
                set_error(error, "invalid run at line " + std::to_string(line_number));
                return false;
            }
            run.id = fields[1];
            run.commit = fields[4];
            run.started_at = fields[5];
            run.finished_at = fields[6];
            if (parsed.find_run(run.id) != nullptr || !parsed.upsert_run(std::move(run))) {
                set_error(error, "duplicate or invalid run at line " + std::to_string(line_number));
                return false;
            }
        } else if (type == "RTAG" || type == "PLAN") {
            if (count != 3U) {
                set_error(error, "invalid run metadata at line " + std::to_string(line_number));
                return false;
            }
            Run* run = nullptr;
            auto found = parsed.runs_by_id.find(fields[1]);
            if (found != parsed.runs_by_id.end()) run = &found->second;
            if (run == nullptr || fields[2].empty()) {
                set_error(error, "unknown run or empty value at line " + std::to_string(line_number));
                return false;
            }
            if (type == "RTAG") run->tags.push_back(fields[2]);
            else run->planned_suites.push_back(fields[2]);
        } else if (type == "SUITE") {
            SuiteResult suite;
            if (count != 8U || !parse_bool(fields[3], suite.passed) ||
                !parse_unsigned(fields[4], suite.checks_total) ||
                !parse_unsigned(fields[5], suite.checks_passed) ||
                !parse_unsigned(fields[6], suite.duration_ms) ||
                !parse(fields[7], suite.failure_kind)) {
                set_error(error, "invalid suite at line " + std::to_string(line_number));
                return false;
            }
            suite.suite_id = fields[2];
            auto run = parsed.runs_by_id.find(fields[1]);
            if (run == parsed.runs_by_id.end() || suite.suite_id.empty() ||
                suite.checks_passed > suite.checks_total ||
                std::any_of(run->second.suites.begin(), run->second.suites.end(),
                            [&suite](const SuiteResult& prior) {
                                return prior.suite_id == suite.suite_id;
                            })) {
                set_error(error, "unknown run or invalid suite at line " + std::to_string(line_number));
                return false;
            }
            run->second.suites.push_back(std::move(suite));
        } else if (type == "STAG") {
            if (count != 4U || fields[3].empty()) {
                set_error(error, "invalid suite tag at line " + std::to_string(line_number));
                return false;
            }
            auto run = parsed.runs_by_id.find(fields[1]);
            if (run == parsed.runs_by_id.end()) {
                set_error(error, "unknown run at line " + std::to_string(line_number));
                return false;
            }
            auto suite = std::find_if(run->second.suites.begin(), run->second.suites.end(),
                [&fields](const SuiteResult& item) { return item.suite_id == fields[2]; });
            if (suite == run->second.suites.end()) {
                set_error(error, "unknown suite at line " + std::to_string(line_number));
                return false;
            }
            suite->tags.push_back(fields[3]);
        } else if (type == "EXPECT") {
            if (count != 2U || fields[1].empty() ||
                !parsed.expected_red_suites.insert(fields[1]).second) {
                set_error(error, "invalid expected-red entry at line " + std::to_string(line_number));
                return false;
            }
        } else if (type == "PRESET") {
            Preset preset;
            Query& query = preset.query;
            bool present = false;
            if (count != 17U || !parse(fields[4], query.scope) ||
                !parse_bool(fields[5], present)) {
                set_error(error, "invalid preset at line " + std::to_string(line_number));
                return false;
            }
            preset.id = fields[1];
            preset.name = fields[2];
            query.text = fields[3];
            if (present) {
                Platform value;
                if (!parse(fields[6], value)) {
                    set_error(error, "invalid preset platform at line " + std::to_string(line_number));
                    return false;
                }
                query.platform = value;
            } else if (!fields[6].empty()) {
                set_error(error, "unexpected preset platform at line " + std::to_string(line_number));
                return false;
            }
            if (!parse_bool(fields[7], present)) {
                set_error(error, "invalid preset compiler flag at line " + std::to_string(line_number));
                return false;
            }
            if (present) {
                Compiler value;
                if (!parse(fields[8], value)) {
                    set_error(error, "invalid preset compiler at line " + std::to_string(line_number));
                    return false;
                }
                query.compiler = value;
            } else if (!fields[8].empty()) {
                set_error(error, "unexpected preset compiler at line " + std::to_string(line_number));
                return false;
            }
            if (!parse_bool(fields[9], present)) {
                set_error(error, "invalid preset status flag at line " + std::to_string(line_number));
                return false;
            }
            if (present) {
                RunStatus value;
                if (!parse(fields[10], value)) {
                    set_error(error, "invalid preset status at line " + std::to_string(line_number));
                    return false;
                }
                query.status = value;
            } else if (!fields[10].empty()) {
                set_error(error, "unexpected preset status at line " + std::to_string(line_number));
                return false;
            }
            if (!parse_bool(fields[11], present)) {
                set_error(error, "invalid preset suite flag at line " + std::to_string(line_number));
                return false;
            }
            if (present) query.suite_id = fields[12];
            else if (!fields[12].empty()) {
                set_error(error, "unexpected preset suite at line " + std::to_string(line_number));
                return false;
            }
            if (!parse_bool(fields[13], present)) {
                set_error(error, "invalid preset result flag at line " + std::to_string(line_number));
                return false;
            }
            if (present) {
                bool value = false;
                if (!parse_bool(fields[14], value)) {
                    set_error(error, "invalid preset result at line " + std::to_string(line_number));
                    return false;
                }
                query.suite_passed = value;
            } else if (!fields[14].empty()) {
                set_error(error, "unexpected preset result at line " + std::to_string(line_number));
                return false;
            }
            if (!parse(fields[15], query.sort) || !parse_bool(fields[16], query.descending) ||
                parsed.find_preset(preset.id) != nullptr || !parsed.upsert_preset(std::move(preset))) {
                set_error(error, "invalid or duplicate preset at line " + std::to_string(line_number));
                return false;
            }
        } else if (type == "TEMPLATE") {
            RunTemplate run_template;
            if (count != 6U || !parse(fields[3], run_template.platform) ||
                !parse(fields[4], run_template.compiler)) {
                set_error(error, "invalid template at line " + std::to_string(line_number));
                return false;
            }
            run_template.id = fields[1];
            run_template.name = fields[2];
            run_template.default_commit = fields[5];
            if (parsed.find_template(run_template.id) != nullptr ||
                !parsed.upsert_template(std::move(run_template))) {
                set_error(error, "duplicate or invalid template at line " + std::to_string(line_number));
                return false;
            }
        } else if (type == "TTAG" || type == "TSUITE") {
            if (count != 3U || fields[2].empty()) {
                set_error(error, "invalid template metadata at line " + std::to_string(line_number));
                return false;
            }
            auto found = parsed.templates_by_id.find(fields[1]);
            if (found == parsed.templates_by_id.end()) {
                set_error(error, "unknown template at line " + std::to_string(line_number));
                return false;
            }
            if (type == "TTAG") found->second.tags.push_back(fields[2]);
            else found->second.suite_ids.push_back(fields[2]);
        } else {
            set_error(error, "unknown record at line " + std::to_string(line_number));
            return false;
        }
    }

    for (auto& entry : parsed.runs_by_id) canonicalize_run(entry.second);
    for (auto& entry : parsed.templates_by_id) canonicalize_template(entry.second);
    output = std::move(parsed);
    if (error != nullptr) error->clear();
    return true;
}

} // namespace lumen::runharvest
