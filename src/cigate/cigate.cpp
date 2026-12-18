#include "lumen/cigate/cigate.hpp"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <set>
#include <string>
#include <system_error>
#include <utility>

namespace lumen::cigate {
namespace {

constexpr std::string_view kReleaseRow =
    "os=windows;compiler=msvc;config=Release";
constexpr std::string_view kRegistryHeader = "CIGATE-REGISTRY-1\n";

std::vector<std::string> canonical_tags(const std::vector<std::string>& tags) {
    auto result = tags;
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

std::vector<std::string> merged_tags(
    const std::vector<std::string>& left,
    const std::vector<std::string>& right) {
    auto result = left;
    result.insert(result.end(), right.begin(), right.end());
    return canonical_tags(result);
}

bool valid_matrix_row(std::string_view row) {
    if (row.empty()) return false;
    std::set<std::string> keys;
    std::size_t start = 0;
    while (start < row.size()) {
        const auto end = row.find(';', start);
        const auto part = row.substr(
            start, end == std::string_view::npos ? row.size() - start : end - start);
        const auto equal = part.find('=');
        if (equal == std::string_view::npos || equal == 0 ||
            equal + 1 == part.size() ||
            part.find('=', equal + 1) != std::string_view::npos) {
            return false;
        }
        if (!keys.emplace(part.substr(0, equal)).second) return false;
        if (end == std::string_view::npos) return true;
        start = end + 1;
        if (start == row.size()) return false;
    }
    return false;
}

bool contains_folded(std::string_view value, std::string_view query) {
    if (query.empty()) return true;
    if (query.size() > value.size()) return false;
    for (std::size_t start = 0; start + query.size() <= value.size(); ++start) {
        bool equal = true;
        for (std::size_t i = 0; i < query.size(); ++i) {
            const auto left = std::tolower(static_cast<unsigned char>(value[start + i]));
            const auto right = std::tolower(static_cast<unsigned char>(query[i]));
            if (left != right) {
                equal = false;
                break;
            }
        }
        if (equal) return true;
    }
    return false;
}

bool equal_folded(std::string_view left, std::string_view right) {
    return left.size() == right.size() && contains_folded(left, right);
}

bool has_tag(const std::vector<std::string>& tags, std::string_view wanted) {
    return std::any_of(tags.begin(), tags.end(), [&](const auto& tag) {
        return equal_folded(tag, wanted);
    });
}

bool has_state(const Workflow& workflow, State wanted) {
    for (const auto& job : workflow.jobs) {
        if (job.state == wanted) return true;
        for (const auto& step : job.steps) {
            if (step.state == wanted) return true;
        }
    }
    return false;
}

bool text_matches(const Workflow& workflow, const SearchOptions& options) {
    const auto matches = [&](std::string_view value) {
        return contains_folded(value, options.text);
    };
    if (matches(workflow.id) || matches(workflow.name) ||
        matches(workflow.preset_id)) {
        return true;
    }
    for (const auto& row : workflow.matrix) {
        if (matches(row)) return true;
    }
    for (const auto& artifact : workflow.required_artifacts) {
        if (matches(artifact)) return true;
    }
    for (const auto& artifact : workflow.produced_artifacts) {
        if (matches(artifact)) return true;
    }
    if (options.include_tags) {
        for (const auto& tag : workflow.tags) {
            if (matches(tag)) return true;
        }
    }
    for (const auto& job : workflow.jobs) {
        if (matches(job.id) || matches(job.name) || matches(job.detail)) return true;
        if (options.include_tags) {
            for (const auto& tag : job.tags) {
                if (matches(tag)) return true;
            }
        }
        for (const auto& step : job.steps) {
            if (matches(step.id) || matches(step.name) || matches(step.detail)) {
                return true;
            }
            if (options.include_tags) {
                for (const auto& tag : step.tags) {
                    if (matches(tag)) return true;
                }
            }
        }
    }
    return false;
}

std::string folded(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (const char ch : value) {
        result.push_back(static_cast<char>(
            std::tolower(static_cast<unsigned char>(ch))));
    }
    return result;
}

std::string escape(std::string_view value) {
    std::string result;
    for (const char ch : value) {
        switch (ch) {
            case '%': result += "%25"; break;
            case '|': result += "%7C"; break;
            case ',': result += "%2C"; break;
            case ';': result += "%3B"; break;
            case '\n': result += "%0A"; break;
            case '\r': result += "%0D"; break;
            case '\t': result += "%09"; break;
            default: result.push_back(ch); break;
        }
    }
    return result;
}

int hex_value(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    return -1;
}

std::optional<std::string> unescape(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] != '%') {
            result.push_back(value[i]);
            continue;
        }
        if (i + 2 >= value.size()) return std::nullopt;
        const int high = hex_value(value[i + 1]);
        const int low = hex_value(value[i + 2]);
        if (high < 0 || low < 0) return std::nullopt;
        result.push_back(static_cast<char>((high << 4) | low));
        i += 2;
    }
    return result;
}

std::vector<std::string_view> split(
    std::string_view value, char delimiter) {
    std::vector<std::string_view> result;
    std::size_t start = 0;
    while (true) {
        const auto end = value.find(delimiter, start);
        if (end == std::string_view::npos) {
            result.push_back(value.substr(start));
            return result;
        }
        result.push_back(value.substr(start, end - start));
        start = end + 1;
    }
}

std::optional<std::size_t> parse_size(std::string_view value) {
    if (value.empty()) return std::nullopt;
    std::size_t result = 0;
    const auto parsed = std::from_chars(
        value.data(), value.data() + value.size(), result);
    if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size()) {
        return std::nullopt;
    }
    return result;
}

std::string encode_list(const std::vector<std::string>& values) {
    std::string result = std::to_string(values.size()) + ":";
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i != 0) result.push_back(',');
        result += escape(values[i]);
    }
    return result;
}

std::optional<std::vector<std::string>> decode_list(std::string_view value) {
    const auto colon = value.find(':');
    if (colon == std::string_view::npos) return std::nullopt;
    const auto count = parse_size(value.substr(0, colon));
    if (!count || *count > value.size()) return std::nullopt;
    const auto body = value.substr(colon + 1);
    if (*count == 0) {
        if (!body.empty()) return std::nullopt;
        return std::vector<std::string>{};
    }
    const auto parts = split(body, ',');
    if (parts.size() != *count) return std::nullopt;
    std::vector<std::string> result;
    result.reserve(*count);
    for (const auto part : parts) {
        auto decoded = unescape(part);
        if (!decoded) return std::nullopt;
        result.push_back(std::move(*decoded));
    }
    return result;
}

std::string join_fields(const std::vector<std::string>& fields) {
    std::string result;
    for (std::size_t i = 0; i < fields.size(); ++i) {
        if (i != 0) result.push_back('|');
        result += fields[i];
    }
    return result;
}

std::string encode_step(const Step& step) {
    return join_fields({
        escape(step.id), escape(step.name), escape(to_string(step.state)),
        escape(step.detail), escape(encode_list(canonical_tags(step.tags)))});
}

std::optional<Step> decode_step(std::string_view value) {
    const auto fields = split(value, '|');
    if (fields.size() != 5) return std::nullopt;
    auto id = unescape(fields[0]);
    auto name = unescape(fields[1]);
    auto state_text = unescape(fields[2]);
    auto detail = unescape(fields[3]);
    auto tags_field = unescape(fields[4]);
    if (!id || !name || !state_text || !detail || !tags_field) return std::nullopt;
    const auto state = parse_state(*state_text);
    const auto tags = decode_list(*tags_field);
    if (!state || !tags) return std::nullopt;
    Step result;
    result.id = std::move(*id);
    result.name = std::move(*name);
    result.state = *state;
    result.detail = std::move(*detail);
    result.tags = *tags;
    return result;
}

std::string encode_job(const Job& job) {
    std::vector<std::string> encoded_steps;
    encoded_steps.reserve(job.steps.size());
    for (const auto& step : job.steps) encoded_steps.push_back(encode_step(step));
    return join_fields({
        escape(job.id), escape(job.name), escape(to_string(job.state)),
        escape(job.detail), escape(encode_list(canonical_tags(job.tags))),
        escape(encode_list(encoded_steps))});
}

std::optional<Job> decode_job(std::string_view value) {
    const auto fields = split(value, '|');
    if (fields.size() != 6) return std::nullopt;
    auto id = unescape(fields[0]);
    auto name = unescape(fields[1]);
    auto state_text = unescape(fields[2]);
    auto detail = unescape(fields[3]);
    auto tags_field = unescape(fields[4]);
    auto steps_field = unescape(fields[5]);
    if (!id || !name || !state_text || !detail || !tags_field || !steps_field) {
        return std::nullopt;
    }
    const auto state = parse_state(*state_text);
    const auto tags = decode_list(*tags_field);
    const auto steps = decode_list(*steps_field);
    if (!state || !tags || !steps) return std::nullopt;
    Job result;
    result.id = std::move(*id);
    result.name = std::move(*name);
    result.state = *state;
    result.detail = std::move(*detail);
    result.tags = *tags;
    for (const auto& encoded_step : *steps) {
        auto step = decode_step(encoded_step);
        if (!step) return std::nullopt;
        result.steps.push_back(std::move(*step));
    }
    return result;
}

void merge_step(Step& target, const Step& incoming) {
    target.name = incoming.name;
    target.state = incoming.state;
    target.detail = incoming.detail;
    target.tags = merged_tags(target.tags, incoming.tags);
}

void merge_job(Job& target, const Job& incoming) {
    target.name = incoming.name;
    target.state = incoming.state;
    target.detail = incoming.detail;
    target.tags = merged_tags(target.tags, incoming.tags);
    for (const auto& step : incoming.steps) {
        const auto found = std::find_if(
            target.steps.begin(), target.steps.end(),
            [&](const auto& item) { return item.id == step.id; });
        if (found == target.steps.end()) {
            target.steps.push_back(step);
        } else {
            merge_step(*found, step);
        }
    }
}

}  // namespace

std::string_view to_string(State state) {
    switch (state) {
        case State::pending: return "pending";
        case State::passed: return "passed";
        case State::failed: return "failed";
        case State::skipped: return "skipped";
    }
    return "pending";
}

std::optional<State> parse_state(std::string_view value) {
    if (value == "pending") return State::pending;
    if (value == "passed") return State::passed;
    if (value == "failed") return State::failed;
    if (value == "skipped") return State::skipped;
    return std::nullopt;
}

Registry::Registry() {
    Preset preset;
    preset.id = "windows-first";
    preset.allowed_matrix = {
        "os=windows;compiler=msvc;config=Debug",
        std::string(kReleaseRow)};
    preset.required_matrix = {std::string(kReleaseRow)};
    preset.workflow_template.name = "Windows first run";
    preset.workflow_template.matrix = {std::string(kReleaseRow)};
    preset.workflow_template.expected_test_count = 1;
    preset.workflow_template.required_artifacts = {"test-results"};

    Job build;
    build.id = "build";
    build.name = "Build";
    Step compile;
    compile.id = "compile";
    compile.name = "Compile";
    build.steps.push_back(std::move(compile));
    preset.workflow_template.jobs.push_back(std::move(build));
    (void)add_preset(std::move(preset));
}

bool Registry::add_workflow(Workflow workflow) {
    if (workflow.id.empty() || workflows_.contains(workflow.id)) return false;
    workflows_.emplace(workflow.id, std::move(workflow));
    return true;
}

bool Registry::merge_workflow(Workflow workflow) {
    if (workflow.id.empty()) return false;
    const auto found = workflows_.find(workflow.id);
    if (found == workflows_.end()) {
        workflows_.emplace(workflow.id, std::move(workflow));
        return true;
    }

    auto& target = found->second;
    target.name = workflow.name;
    target.preset_id = workflow.preset_id;
    target.first_run = workflow.first_run;
    target.expected_test_count = workflow.expected_test_count;
    target.reported_test_count = workflow.reported_test_count;
    target.matrix = workflow.matrix;
    target.required_artifacts = workflow.required_artifacts;
    target.produced_artifacts = workflow.produced_artifacts;
    target.tags = merged_tags(target.tags, workflow.tags);

    for (const auto& job : workflow.jobs) {
        const auto existing = std::find_if(
            target.jobs.begin(), target.jobs.end(),
            [&](const auto& item) { return item.id == job.id; });
        if (existing == target.jobs.end()) {
            target.jobs.push_back(job);
        } else {
            merge_job(*existing, job);
        }
    }
    return true;
}

bool Registry::erase_workflow(std::string_view id) {
    return workflows_.erase(std::string(id)) != 0;
}

const Workflow* Registry::find(std::string_view id) const {
    const auto found = workflows_.find(id);
    return found == workflows_.end() ? nullptr : &found->second;
}

bool Registry::add_preset(Preset preset) {
    if (preset.id.empty()) return false;
    std::set<std::string> allowed;
    for (const auto& row : preset.allowed_matrix) {
        if (!valid_matrix_row(row) || !allowed.insert(row).second) return false;
    }
    for (const auto& row : preset.required_matrix) {
        if (!valid_matrix_row(row) || !allowed.contains(row)) return false;
    }
    preset.workflow_template.preset_id = preset.id;
    if (preset.workflow_template.matrix.empty() && !preset.required_matrix.empty()) {
        preset.workflow_template.matrix = preset.required_matrix;
    }
    if (!validate_matrix(preset.workflow_template, preset).empty()) return false;
    const auto key = preset.id;
    presets_.insert_or_assign(key, std::move(preset));
    return true;
}

const Preset* Registry::find_preset(std::string_view id) const {
    const auto found = presets_.find(id);
    return found == presets_.end() ? nullptr : &found->second;
}

std::optional<Workflow> Registry::make_from_template(
    std::string_view preset_id, std::string_view workflow_id) const {
    if (workflow_id.empty()) return std::nullopt;
    const auto* preset = find_preset(preset_id);
    if (preset == nullptr) return std::nullopt;
    auto result = preset->workflow_template;
    result.id = std::string(workflow_id);
    result.preset_id = preset->id;
    result.first_run = true;
    return result;
}

const WorkflowMap& Registry::workflows() const {
    return workflows_;
}

const PresetMap& Registry::presets() const {
    return presets_;
}

std::vector<Workflow> Registry::search(const SearchOptions& options) const {
    auto lower = [](std::string_view value) {
        std::string out(value);
        for (char& ch : out)
            ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        return out;
    };
    const std::string needle = lower(options.text);
    std::vector<Workflow> results;
    for (const auto& [id, workflow] : workflows_) {
        (void)id;
        if (!options.tag.empty()
            && std::find(workflow.tags.begin(), workflow.tags.end(), options.tag)
                   == workflow.tags.end())
            continue;
        if (options.state.has_value()) {
            bool found = false;
            for (const auto& job : workflow.jobs) {
                if (job.state == *options.state) found = true;
                for (const auto& step : job.steps)
                    if (step.state == *options.state) found = true;
            }
            if (!found) continue;
        }
        if (!needle.empty()) {
            bool found = lower(workflow.id).find(needle) != std::string::npos
                || lower(workflow.name).find(needle) != std::string::npos
                || lower(workflow.preset_id).find(needle) != std::string::npos;
            if (!found && options.include_tags)
                for (const auto& tag : workflow.tags)
                    if (lower(tag).find(needle) != std::string::npos) found = true;
            if (!found) continue;
        }
        results.push_back(workflow);
    }
    std::sort(results.begin(), results.end(),
              [&](const Workflow& a, const Workflow& b) {
                  std::string_view ka = options.sort == SortBy::name ? a.name
                      : options.sort == SortBy::preset ? a.preset_id : a.id;
                  std::string_view kb = options.sort == SortBy::name ? b.name
                      : options.sort == SortBy::preset ? b.preset_id : b.id;
                  if (ka != kb) return ka < kb;
                  return a.id < b.id;
              });
    return results;
}

std::string Registry::export_text() const {
    std::string result(kRegistryHeader);
    for (const auto& [id, workflow] : workflows_) {
        (void)id;
        result += encode(workflow);
        result.push_back('\n');
    }
    return result;
}

ImportResult Registry::import_text(std::string_view text, bool merge) {
    ImportResult result;
    if (!text.starts_with(kRegistryHeader)) {
        result.errors.push_back("invalid registry header");
        return result;
    }

    std::vector<Workflow> parsed;
    std::set<std::string> seen;
    std::size_t position = kRegistryHeader.size();
    while (position < text.size()) {
        const auto end = text.find('\n', position);
        const auto line = text.substr(
            position, end == std::string_view::npos ? text.size() - position
                                                    : end - position);
        if (line.empty()) {
            result.errors.push_back("empty workflow record");
            return result;
        }
        auto workflow = decode(line);
        if (!workflow || workflow->id.empty()) {
            result.errors.push_back("invalid workflow record");
            return result;
        }
        if (!merge && (workflows_.contains(workflow->id) ||
                       !seen.insert(workflow->id).second)) {
            result.errors.push_back("duplicate workflow id: " + workflow->id);
            return result;
        }
        seen.insert(workflow->id);
        parsed.push_back(std::move(*workflow));
        if (end == std::string_view::npos) break;
        position = end + 1;
    }

    for (auto& workflow : parsed) {
        if (merge) {
            (void)merge_workflow(std::move(workflow));
        } else {
            (void)add_workflow(std::move(workflow));
        }
        ++result.imported;
    }
    result.ok = true;
    return result;
}

std::vector<Workflow> search(
    const Registry& registry, const SearchOptions& options) {
    std::vector<Workflow> result;
    for (const auto& [id, workflow] : registry.workflows()) {
        (void)id;
        if (!options.text.empty() && !text_matches(workflow, options)) continue;
        if (options.state && !has_state(workflow, *options.state)) continue;
        if (!options.tag.empty()) {
            bool matched = has_tag(workflow.tags, options.tag);
            for (const auto& job : workflow.jobs) {
                matched = matched || has_tag(job.tags, options.tag);
                for (const auto& step : job.steps) {
                    matched = matched || has_tag(step.tags, options.tag);
                }
            }
            if (!matched) continue;
        }
        result.push_back(workflow);
    }

    const auto key = [&](const Workflow& workflow) -> std::string {
        switch (options.sort) {
            case SortBy::name: return folded(workflow.name);
            case SortBy::preset: return folded(workflow.preset_id);
            case SortBy::id: return workflow.id;
        }
        return workflow.id;
    };
    std::sort(result.begin(), result.end(), [&](const auto& left, const auto& right) {
        const auto left_key = key(left);
        const auto right_key = key(right);
        if (left_key != right_key) return left_key < right_key;
        return left.id < right.id;
    });
    return result;
}

std::vector<std::string> validate_matrix(
    const Workflow& workflow, const Preset& preset) {
    std::vector<std::string> errors;
    std::set<std::string> seen;
    if (workflow.matrix.empty()) errors.push_back("matrix is empty");
    for (const auto& row : workflow.matrix) {
        if (!valid_matrix_row(row)) errors.push_back("malformed matrix row: " + row);
        if (!seen.insert(row).second) errors.push_back("duplicate matrix row: " + row);
        if (std::find(preset.allowed_matrix.begin(), preset.allowed_matrix.end(), row) ==
            preset.allowed_matrix.end()) {
            errors.push_back("matrix row is not allowed by preset: " + row);
        }
    }
    for (const auto& required : preset.required_matrix) {
        if (std::find(workflow.matrix.begin(), workflow.matrix.end(), required) ==
            workflow.matrix.end()) {
            errors.push_back("required matrix row is missing: " + required);
        }
    }
    return errors;
}

Readiness evaluate_first_run(const Workflow& workflow, const Registry& registry) {
    Readiness result;
    result.ci_ran = false;

    if (workflow.id.empty()) result.blockers.push_back("workflow id is empty");
    if (workflow.name.empty()) result.blockers.push_back("workflow name is empty");

    const auto* preset = registry.find_preset(workflow.preset_id);
    if (preset == nullptr) {
        result.blockers.push_back("preset is missing: " + workflow.preset_id);
    } else {
        for (const auto& error : validate_matrix(workflow, *preset)) {
            result.blockers.push_back("matrix: " + error);
        }
    }

    if (workflow.expected_test_count == 0) {
        result.blockers.push_back("expected test count is zero");
    }
    if (workflow.reported_test_count != workflow.expected_test_count) {
        result.blockers.push_back("reported test count does not match expected count");
    }
    if (workflow.required_artifacts.empty()) {
        result.blockers.push_back("no required artifacts are configured");
    }
    for (const auto& required : workflow.required_artifacts) {
        if (std::find(workflow.produced_artifacts.begin(),
                      workflow.produced_artifacts.end(), required) ==
            workflow.produced_artifacts.end()) {
            result.blockers.push_back("missing required artifact: " + required);
        }
    }
    if (workflow.jobs.empty()) result.blockers.push_back("workflow has no jobs");

    std::set<std::string> job_ids;
    for (const auto& job : workflow.jobs) {
        if (job.id.empty()) result.blockers.push_back("job id is empty");
        if (!job_ids.insert(job.id).second) {
            result.blockers.push_back("duplicate job id: " + job.id);
        }
        if (job.state != State::passed) {
            result.blockers.push_back(
                "job " + job.id + " is " + std::string(to_string(job.state)));
        }
        if (job.steps.empty()) {
            result.blockers.push_back("job has no steps: " + job.id);
        }

        std::set<std::string> step_ids;
        for (const auto& step : job.steps) {
            if (step.id.empty()) result.blockers.push_back("step id is empty");
            if (!step_ids.insert(step.id).second) {
                result.blockers.push_back("duplicate step id: " + step.id);
            }
            if (step.state != State::passed) {
                result.blockers.push_back(
                    "step " + step.id + " is " + std::string(to_string(step.state)));
            }
        }
    }

    result.ready = result.blockers.empty();
    return result;
}

std::string encode(const Workflow& workflow) {
    std::vector<std::string> jobs;
    jobs.reserve(workflow.jobs.size());
    for (const auto& job : workflow.jobs) jobs.push_back(encode_job(job));

    return join_fields({
        "CIGATE1",
        escape(workflow.id),
        escape(workflow.name),
        escape(workflow.preset_id),
        workflow.first_run ? "1" : "0",
        std::to_string(workflow.expected_test_count),
        std::to_string(workflow.reported_test_count),
        encode_list(workflow.matrix),
        encode_list(workflow.required_artifacts),
        encode_list(workflow.produced_artifacts),
        encode_list(canonical_tags(workflow.tags)),
        encode_list(jobs)});
}

std::optional<Workflow> decode(std::string_view encoded) {
    const auto fields = split(encoded, '|');
    if (fields.size() != 12 || fields[0] != "CIGATE1") return std::nullopt;

    auto id = unescape(fields[1]);
    auto name = unescape(fields[2]);
    auto preset_id = unescape(fields[3]);
    std::optional<std::string> matrix_field(fields[7]);
    std::optional<std::string> required_field(fields[8]);
    std::optional<std::string> produced_field(fields[9]);
    auto tags_field = decode_list(fields[10]);
    std::optional<std::string> jobs_field(fields[11]);
    const auto expected = parse_size(fields[5]);
    const auto reported = parse_size(fields[6]);
    if (!id || !name || !preset_id || !matrix_field || !required_field ||
        !produced_field || !tags_field || !jobs_field || !expected || !reported ||
        (fields[4] != "0" && fields[4] != "1")) {
        return std::nullopt;
    }

    const auto matrix = decode_list(*matrix_field);
    const auto required = decode_list(*required_field);
    const auto produced = decode_list(*produced_field);
    const auto jobs = decode_list(*jobs_field);
    if (!matrix || !required || !produced || !jobs) return std::nullopt;

    Workflow result;
    result.id = std::move(*id);
    result.name = std::move(*name);
    result.preset_id = std::move(*preset_id);
    result.first_run = fields[4] == "1";
    result.expected_test_count = *expected;
    result.reported_test_count = *reported;
    result.matrix = *matrix;
    result.required_artifacts = *required;
    result.produced_artifacts = *produced;
    result.tags = std::move(*tags_field);
    for (const auto& encoded_job : *jobs) {
        auto job = decode_job(encoded_job);
        if (!job) return std::nullopt;
        result.jobs.push_back(std::move(*job));
    }
    return result;
}

}  // namespace lumen::cigate
