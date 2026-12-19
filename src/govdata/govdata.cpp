#include "lumen/govdata/govdata.hpp"

#include <iterator>
#include <algorithm>
#include <array>
#include <charconv>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::govdata {
namespace {

constexpr std::array<std::string_view, 28> kMicroKeys{
    "edge_cases",          "error_handling",       "undo_redo",
    "keyboard",            "mouse",                "touch",
    "multi_select",        "batch_operations",     "import",
    "export",              "presets_templates",    "search",
    "filtering",           "sorting",              "accessibility",
    "persistence",         "diagnostics",          "recovery",
    "validation",          "boundary_conditions",  "localization",
    "help",                "permissions",          "audit_log",
    "versioning",          "migration",            "conflict_resolution",
    "performance_benchmark"};

constexpr std::array<HookKind, 6> kHookKinds{
    HookKind::Read, HookKind::Suggest, HookKind::Preview,
    HookKind::Apply, HookKind::Teach, HookKind::Explain};

void set_error(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

std::vector<std::string> validate_micro(
    const std::vector<Microfunctionality>& items) {
    std::vector<std::string> errors;
    std::set<std::string> required;
    std::set<std::string> seen;
    for (const auto key : kMicroKeys) {
        required.emplace(key);
    }
    for (const auto& item : items) {
        if (item.key.empty()) {
            errors.emplace_back("microfunctionality key is empty");
        } else if (!required.contains(item.key)) {
            errors.emplace_back("unknown microfunctionality: " + item.key);
        }
        if (!seen.insert(item.key).second) {
            errors.emplace_back("duplicate microfunctionality: " + item.key);
        }
    }
    for (const auto key : kMicroKeys) {
        if (!seen.contains(std::string(key))) {
            errors.emplace_back("missing microfunctionality: " + std::string(key));
        }
    }
    return errors;
}

std::vector<std::string> validate_hooks(const std::vector<AiHook>& hooks) {
    std::vector<std::string> errors;
    std::set<HookKind> seen;
    for (const auto& hook : hooks) {
        if (to_string(hook.kind).empty()) {
            errors.emplace_back("unknown AI hook");
        } else if (!seen.insert(hook.kind).second) {
            errors.emplace_back("duplicate AI hook: " +
                                std::string(to_string(hook.kind)));
        }
    }
    for (const auto kind : kHookKinds) {
        if (!seen.contains(kind)) {
            errors.emplace_back("missing AI hook: " + std::string(to_string(kind)));
        }
    }
    return errors;
}

void append_errors(std::vector<std::string>& target,
                   std::vector<std::string> source) {
    target.insert(target.end(), std::make_move_iterator(source.begin()),
                  std::make_move_iterator(source.end()));
}

bool safe_byte(unsigned char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
}

std::string escape_field(std::string_view text) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string result;
    for (const unsigned char c : text) {
        if (safe_byte(c)) {
            result.push_back(static_cast<char>(c));
        } else {
            result.push_back('%');
            result.push_back(hex[c >> 4U]);
            result.push_back(hex[c & 0x0FU]);
        }
    }
    return result;
}

int hex_value(char c) noexcept {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return -1;
}

std::optional<std::string> unescape_field(std::string_view text) {
    std::string result;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '%') {
            result.push_back(text[i]);
            continue;
        }
        if (i + 2U >= text.size()) {
            return std::nullopt;
        }
        const int high = hex_value(text[i + 1U]);
        const int low = hex_value(text[i + 2U]);
        if (high < 0 || low < 0) {
            return std::nullopt;
        }
        result.push_back(static_cast<char>((high << 4) | low));
        i += 2U;
    }
    return result;
}

std::vector<std::string_view> split_tabs(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    for (;;) {
        const std::size_t tab = line.find('\t', start);
        if (tab == std::string_view::npos) {
            fields.push_back(line.substr(start));
            break;
        }
        fields.push_back(line.substr(start, tab - start));
        start = tab + 1U;
    }
    return fields;
}

void append_line(std::string& output, const std::vector<std::string>& fields) {
    for (std::size_t i = 0; i < fields.size(); ++i) {
        if (i != 0U) {
            output.push_back('\t');
        }
        output += fields[i];
    }
    output.push_back('\n');
}

template <typename Integer>
bool parse_integer(std::string_view text, Integer& value) {
    if (text.empty()) {
        return false;
    }
    const auto result =
        std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}

bool parse_flag(std::string_view text, bool& value) noexcept {
    if (text == "0") {
        value = false;
        return true;
    }
    if (text == "1") {
        value = true;
        return true;
    }
    return false;
}

std::string lower_ascii(std::string_view text) {
    std::string result(text);
    for (char& c : result) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return result;
}

bool contains_ascii(std::string_view haystack, std::string_view needle) {
    return lower_ascii(haystack).find(lower_ascii(needle)) != std::string::npos;
}

int compare_text(std::string_view left, std::string_view right) {
    if (left < right) {
        return -1;
    }
    return left > right ? 1 : 0;
}

Preset make_preset(std::string id, std::string name, std::string description,
                   int weight, std::string scope, std::uint32_t budget,
                   std::string benchmark) {
    Preset preset;
    preset.id = std::move(id);
    preset.name = std::move(name);
    preset.description = std::move(description);
    preset.default_weight = weight;
    preset.default_scope = std::move(scope);
    preset.perf_budget_us = budget;
    preset.benchmark = std::move(benchmark);
    preset.microfunctionalities = standard_microfunctionalities();
    preset.ai_hooks = standard_ai_hooks();
    return preset;
}

}  // namespace

std::string_view to_string(Status status) noexcept {
    switch (status) {
        case Status::Planned: return "PLANNED";
        case Status::Partial: return "PARTIAL";
        case Status::Implemented: return "IMPLEMENTED";
        case Status::Verified: return "VERIFIED";
        case Status::Blocked: return "BLOCKED";
        case Status::Missing: return "MISSING";
    }
    return {};
}

std::optional<Status> status_from_string(std::string_view text) noexcept {
    for (const Status status : {Status::Planned, Status::Partial,
                                Status::Implemented, Status::Verified,
                                Status::Blocked, Status::Missing}) {
        if (to_string(status) == text) {
            return status;
        }
    }
    return std::nullopt;
}

std::string_view to_string(HookKind kind) noexcept {
    switch (kind) {
        case HookKind::Read: return "read";
        case HookKind::Suggest: return "suggest";
        case HookKind::Preview: return "preview";
        case HookKind::Apply: return "apply";
        case HookKind::Teach: return "teach";
        case HookKind::Explain: return "explain";
    }
    return {};
}

std::optional<HookKind> hook_from_string(std::string_view text) noexcept {
    for (const HookKind kind : kHookKinds) {
        if (to_string(kind) == text) {
            return kind;
        }
    }
    return std::nullopt;
}

std::vector<std::string> standard_microfunctionality_keys() {
    std::vector<std::string> result;
    result.reserve(kMicroKeys.size());
    for (const auto key : kMicroKeys) {
        result.emplace_back(key);
    }
    return result;
}

std::vector<Microfunctionality> standard_microfunctionalities() {
    std::vector<Microfunctionality> result;
    result.reserve(kMicroKeys.size());
    for (const auto key : kMicroKeys) {
        result.push_back({std::string(key), false});
    }
    return result;
}

std::vector<AiHook> standard_ai_hooks() {
    std::vector<AiHook> result;
    result.reserve(kHookKinds.size());
    for (const auto kind : kHookKinds) {
        result.push_back({kind, false});
    }
    return result;
}

std::vector<Preset> standard_templates() {
    return {
        make_preset("docs", "Documentation", "Low-weight governance documentation.",
                    1, "foundation/docs", 5000, "benchmarks/govdata-docs.json"),
        make_preset("data", "Ledger data", "Structured ledger and profile data.",
                    4, "foundation/data", 10000, "benchmarks/govdata-data.json"),
        make_preset("subsystem", "Subsystem", "Higher-weight subsystem depth model.",
                    8, "foundation/subsystem", 20000,
                    "benchmarks/govdata-subsystem.json")};
}

Feature make_feature(std::string id, std::string title) {
    Feature feature;
    feature.id = std::move(id);
    feature.title = std::move(title);
    feature.scope = "unscoped";
    feature.perf_budget_us = 10000;
    feature.benchmark = "benchmarks/pending.json";
    feature.microfunctionalities = standard_microfunctionalities();
    feature.ai_hooks = standard_ai_hooks();
    return feature;
}

Profile make_profile(std::string name) {
    Profile profile;
    profile.name = std::move(name);
    install_standard_templates(profile);
    return profile;
}

bool add_template(Profile& profile, Preset preset) {
    if (!validate(preset).empty() || profile.templates.contains(preset.id)) {
        return false;
    }
    const std::string key = preset.id;
    profile.templates.emplace(key, std::move(preset));
    return true;
}

void install_standard_templates(Profile& profile) {
    for (auto& preset : standard_templates()) {
        add_template(profile, std::move(preset));
    }
}

bool apply_template(const Profile& profile, std::string_view template_id,
                    Feature& feature) {
    const auto found = profile.templates.find(std::string(template_id));
    if (found == profile.templates.end() || !validate(found->second).empty()) {
        return false;
    }
    const Preset& preset = found->second;
    feature.status = preset.default_status;
    feature.weight = preset.default_weight;
    feature.scope = preset.default_scope;
    feature.perf_budget_us = preset.perf_budget_us;
    feature.benchmark = preset.benchmark;
    feature.microfunctionalities = preset.microfunctionalities;
    feature.ai_hooks = preset.ai_hooks;
    return true;
}

bool depth_complete(const Feature& feature) noexcept {
    if (feature.perf_budget_us == 0U || feature.benchmark.empty() ||
        feature.microfunctionalities.size() != kMicroKeys.size() ||
        feature.ai_hooks.size() != kHookKinds.size()) {
        return false;
    }
    for (const auto key : kMicroKeys) {
        const auto found = std::find_if(
            feature.microfunctionalities.begin(),
            feature.microfunctionalities.end(),
            [key](const Microfunctionality& item) {
                return item.key == key && item.complete;
            });
        if (found == feature.microfunctionalities.end()) {
            return false;
        }
    }
    for (const auto kind : kHookKinds) {
        const auto found = std::find_if(
            feature.ai_hooks.begin(), feature.ai_hooks.end(),
            [kind](const AiHook& hook) {
                return hook.kind == kind && hook.implemented;
            });
        if (found == feature.ai_hooks.end()) {
            return false;
        }
    }
    return true;
}

std::vector<std::string> validate(const Feature& feature) {
    std::vector<std::string> errors;
    if (feature.id.empty()) errors.emplace_back("feature id is empty");
    if (feature.title.empty()) errors.emplace_back("feature title is empty");
    if (to_string(feature.status).empty()) errors.emplace_back("invalid status");
    if (feature.weight < 1 || feature.weight > 10) {
        errors.emplace_back("weight must be between 1 and 10");
    }
    if (feature.scope.empty()) errors.emplace_back("scope is empty");
    if (feature.perf_budget_us == 0U) {
        errors.emplace_back("performance budget must be positive");
    }
    if (feature.benchmark.empty()) errors.emplace_back("benchmark is empty");
    if ((feature.status == Status::Implemented ||
         feature.status == Status::Verified) &&
        feature.evidence.empty()) {
        errors.emplace_back("implemented feature requires evidence");
    }
    if (feature.status == Status::Verified) {
        if (feature.platform.empty()) {
            errors.emplace_back("verified feature requires a platform");
        }
        if (!depth_complete(feature)) {
            errors.emplace_back("verified feature is not depth complete");
        }
    }
    append_errors(errors, validate_micro(feature.microfunctionalities));
    append_errors(errors, validate_hooks(feature.ai_hooks));
    return errors;
}

std::vector<std::string> validate(const Preset& preset) {
    std::vector<std::string> errors;
    if (preset.id.empty()) errors.emplace_back("template id is empty");
    if (preset.name.empty()) errors.emplace_back("template name is empty");
    if (preset.description.empty()) {
        errors.emplace_back("template description is empty");
    }
    if (to_string(preset.default_status).empty()) {
        errors.emplace_back("template has invalid status");
    }
    if (preset.default_weight < 1 || preset.default_weight > 10) {
        errors.emplace_back("template weight must be between 1 and 10");
    }
    if (preset.default_scope.empty()) {
        errors.emplace_back("template scope is empty");
    }
    if (preset.perf_budget_us == 0U) {
        errors.emplace_back("template performance budget must be positive");
    }
    if (preset.benchmark.empty()) errors.emplace_back("template benchmark is empty");
    append_errors(errors, validate_micro(preset.microfunctionalities));
    append_errors(errors, validate_hooks(preset.ai_hooks));
    return errors;
}

std::vector<std::string> validate(const Profile& profile) {
    std::vector<std::string> errors;
    if (profile.name.empty()) errors.emplace_back("profile name is empty");
    for (const auto& [key, feature] : profile.registry.entries()) {
        if (key != feature.id) {
            errors.emplace_back("registry key does not match feature id: " + key);
        }
        append_errors(errors, validate(feature));
    }
    for (const auto& [key, preset] : profile.templates) {
        if (key != preset.id) {
            errors.emplace_back("template key does not match template id: " + key);
        }
        append_errors(errors, validate(preset));
    }
    return errors;
}

bool Registry::add(Feature feature) {
    if (!validate(feature).empty() || entries_.contains(feature.id)) {
        return false;
    }
    const std::string key = feature.id;
    entries_.emplace(key, std::move(feature));
    return true;
}

bool Registry::upsert(Feature feature) {
    if (!validate(feature).empty()) {
        return false;
    }
    const std::string key = feature.id;
    entries_.insert_or_assign(key, std::move(feature));
    return true;
}

bool Registry::erase(std::string_view id) {
    return entries_.erase(std::string(id)) != 0U;
}

const Feature* Registry::find(std::string_view id) const noexcept {
    const auto found = entries_.find(std::string(id));
    return found == entries_.end() ? nullptr : &found->second;
}

const std::map<std::string, Feature>& Registry::entries() const noexcept {
    return entries_;
}

std::vector<const Feature*> search(const Profile& profile, const Query& query) {
    std::vector<const Feature*> result;
    for (const auto& [id, feature] : profile.registry.entries()) {
        (void)id;
        if (query.status && feature.status != *query.status) continue;
        if (!query.scope.empty() &&
            lower_ascii(feature.scope) != lower_ascii(query.scope)) {
            continue;
        }
        if (feature.weight < query.min_weight || feature.weight > query.max_weight) {
            continue;
        }
        if (query.depth == DepthFilter::Complete && !depth_complete(feature)) {
            continue;
        }
        if (query.depth == DepthFilter::Incomplete && depth_complete(feature)) {
            continue;
        }
        if (!query.text.empty() &&
            !contains_ascii(feature.id, query.text) &&
            !contains_ascii(feature.title, query.text) &&
            !contains_ascii(feature.scope, query.text) &&
            !contains_ascii(feature.evidence, query.text) &&
            !contains_ascii(feature.platform, query.text) &&
            !contains_ascii(feature.benchmark, query.text)) {
            continue;
        }
        result.push_back(&feature);
    }

    std::sort(result.begin(), result.end(), [&query](const Feature* left,
                                                     const Feature* right) {
        int order = 0;
        switch (query.sort_by) {
            case SortBy::Title:
                order = compare_text(lower_ascii(left->title),
                                     lower_ascii(right->title));
                break;
            case SortBy::Status:
                order = compare_text(to_string(left->status),
                                     to_string(right->status));
                break;
            case SortBy::Weight:
                order = left->weight < right->weight
                            ? -1
                            : (left->weight > right->weight ? 1 : 0);
                break;
            case SortBy::Scope:
                order = compare_text(lower_ascii(left->scope),
                                     lower_ascii(right->scope));
                break;
            case SortBy::Id:
            default:
                order = compare_text(left->id, right->id);
                break;
        }
        if (order != 0) {
            return query.descending ? order > 0 : order < 0;
        }
        return left->id < right->id;
    });
    return result;
}

std::optional<std::string> encode_profile(const Profile& profile,
                                          std::string* error) {
    if (error != nullptr) error->clear();
    const auto errors = validate(profile);
    if (!errors.empty()) {
        set_error(error, errors.front());
        return std::nullopt;
    }

    std::string output = "LUMEN-GOVDATA\t1\n";
    append_line(output, {"P", escape_field(profile.name)});

    for (const auto& [id, preset] : profile.templates) {
        append_line(output, {"T", escape_field(id), escape_field(preset.name),
                             escape_field(preset.description),
                             std::string(to_string(preset.default_status)),
                             std::to_string(preset.default_weight),
                             escape_field(preset.default_scope),
                             std::to_string(preset.perf_budget_us),
                             escape_field(preset.benchmark)});
        auto micro = preset.microfunctionalities;
        std::sort(micro.begin(), micro.end(),
                  [](const auto& a, const auto& b) { return a.key < b.key; });
        for (const auto& item : micro) {
            append_line(output, {"TM", escape_field(id), escape_field(item.key),
                                 item.complete ? "1" : "0"});
        }
        auto hooks = preset.ai_hooks;
        std::sort(hooks.begin(), hooks.end(), [](const auto& a, const auto& b) {
            return to_string(a.kind) < to_string(b.kind);
        });
        for (const auto& hook : hooks) {
            append_line(output, {"TH", escape_field(id),
                                 std::string(to_string(hook.kind)),
                                 hook.implemented ? "1" : "0"});
        }
    }

    for (const auto& [id, feature] : profile.registry.entries()) {
        append_line(output, {"E", escape_field(id), escape_field(feature.title),
                             std::string(to_string(feature.status)),
                             std::to_string(feature.weight),
                             escape_field(feature.scope),
                             escape_field(feature.evidence),
                             escape_field(feature.platform),
                             std::to_string(feature.perf_budget_us),
                             escape_field(feature.benchmark)});
        auto micro = feature.microfunctionalities;
        std::sort(micro.begin(), micro.end(),
                  [](const auto& a, const auto& b) { return a.key < b.key; });
        for (const auto& item : micro) {
            append_line(output, {"M", escape_field(id), escape_field(item.key),
                                 item.complete ? "1" : "0"});
        }
        auto hooks = feature.ai_hooks;
        std::sort(hooks.begin(), hooks.end(), [](const auto& a, const auto& b) {
            return to_string(a.kind) < to_string(b.kind);
        });
        for (const auto& hook : hooks) {
            append_line(output, {"H", escape_field(id),
                                 std::string(to_string(hook.kind)),
                                 hook.implemented ? "1" : "0"});
        }
    }
    return output;
}

std::optional<Profile> decode_profile(std::string_view encoded,
                                      std::string* error) {
    if (error != nullptr) error->clear();
    Profile profile;
    std::map<std::string, Feature> features;
    std::map<std::string, Preset> templates;
    bool header_seen = false;
    bool profile_seen = false;
    std::size_t line_number = 0;
    std::size_t position = 0;

    while (position < encoded.size()) {
        const std::size_t newline = encoded.find('\n', position);
        std::string_view line = newline == std::string_view::npos
                                    ? encoded.substr(position)
                                    : encoded.substr(position, newline - position);
        position = newline == std::string_view::npos ? encoded.size() : newline + 1U;
        ++line_number;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1U);

        const auto fail = [&](std::string_view message) -> std::optional<Profile> {
            set_error(error, "line " + std::to_string(line_number) + ": " +
                                 std::string(message));
            return std::nullopt;
        };

        if (line_number == 1U) {
            if (line != "LUMEN-GOVDATA\t1") return fail("unsupported profile header");
            header_seen = true;
            continue;
        }
        if (line.empty()) return fail("empty record");
        const auto fields = split_tabs(line);
        if (fields.empty()) return fail("empty record");

        if (fields[0] == "P") {
            if (fields.size() != 2U || profile_seen) return fail("invalid profile row");
            auto name = unescape_field(fields[1]);
            if (!name) return fail("invalid escaped profile name");
            profile.name = std::move(*name);
            profile_seen = true;
            continue;
        }
        if (!profile_seen) return fail("profile row must precede data");

        if (fields[0] == "T") {
            if (fields.size() != 9U) return fail("invalid template row");
            auto id = unescape_field(fields[1]);
            auto name = unescape_field(fields[2]);
            auto description = unescape_field(fields[3]);
            auto scope = unescape_field(fields[6]);
            auto benchmark = unescape_field(fields[8]);
            auto status = status_from_string(fields[4]);
            int weight = 0;
            std::uint32_t budget = 0;
            if (!id || !name || !description || !scope || !benchmark || !status ||
                !parse_integer(fields[5], weight) ||
                !parse_integer(fields[7], budget)) {
                return fail("invalid template fields");
            }
            Preset preset;
            preset.id = std::move(*id);
            preset.name = std::move(*name);
            preset.description = std::move(*description);
            preset.default_status = *status;
            preset.default_weight = weight;
            preset.default_scope = std::move(*scope);
            preset.perf_budget_us = budget;
            preset.benchmark = std::move(*benchmark);
            const std::string key = preset.id;
            if (!templates.emplace(key, std::move(preset)).second) {
                return fail("duplicate template id");
            }
            continue;
        }

        if (fields[0] == "E") {
            if (fields.size() != 10U) return fail("invalid entry row");
            auto id = unescape_field(fields[1]);
            auto title = unescape_field(fields[2]);
            auto scope = unescape_field(fields[5]);
            auto evidence = unescape_field(fields[6]);
            auto platform = unescape_field(fields[7]);
            auto benchmark = unescape_field(fields[9]);
            auto status = status_from_string(fields[3]);
            int weight = 0;
            std::uint32_t budget = 0;
            if (!id || !title || !scope || !evidence || !platform || !benchmark ||
                !status || !parse_integer(fields[4], weight) ||
                !parse_integer(fields[8], budget)) {
                return fail("invalid entry fields");
            }
            Feature feature;
            feature.id = std::move(*id);
            feature.title = std::move(*title);
            feature.status = *status;
            feature.weight = weight;
            feature.scope = std::move(*scope);
            feature.evidence = std::move(*evidence);
            feature.platform = std::move(*platform);
            feature.perf_budget_us = budget;
            feature.benchmark = std::move(*benchmark);
            const std::string key = feature.id;
            if (!features.emplace(key, std::move(feature)).second) {
                return fail("duplicate entry id");
            }
            continue;
        }

        if (fields[0] == "M" || fields[0] == "H") {
            if (fields.size() != 4U) return fail("invalid entry detail row");
            auto id = unescape_field(fields[1]);
            if (!id) return fail("invalid escaped entry id");
            const auto found = features.find(*id);
            if (found == features.end()) return fail("detail precedes entry row");
            bool value = false;
            if (fields[0] == "M") {
                auto key = unescape_field(fields[2]);
                if (!key || !parse_flag(fields[3], value)) {
                    return fail("invalid microfunctionality row");
                }
                found->second.microfunctionalities.push_back(
                    {std::move(*key), value});
            } else {
                auto kind = hook_from_string(fields[2]);
                if (!kind || !parse_flag(fields[3], value)) {
                    return fail("invalid AI hook row");
                }
                found->second.ai_hooks.push_back({*kind, value});
            }
            continue;
        }

        if (fields[0] == "TM" || fields[0] == "TH") {
            if (fields.size() != 4U) return fail("invalid template detail row");
            auto id = unescape_field(fields[1]);
            if (!id) return fail("invalid escaped template id");
            const auto found = templates.find(*id);
            if (found == templates.end()) return fail("detail precedes template row");
            bool value = false;
            if (fields[0] == "TM") {
                auto key = unescape_field(fields[2]);
                if (!key || !parse_flag(fields[3], value)) {
                    return fail("invalid template microfunctionality row");
                }
                found->second.microfunctionalities.push_back(
                    {std::move(*key), value});
            } else {
                auto kind = hook_from_string(fields[2]);
                if (!kind || !parse_flag(fields[3], value)) {
                    return fail("invalid template AI hook row");
                }
                found->second.ai_hooks.push_back({*kind, value});
            }
            continue;
        }
        return fail("unknown record type");
    }

    if (!header_seen || !profile_seen) {
        set_error(error, "profile header or profile row is missing");
        return std::nullopt;
    }
    for (auto& [key, feature] : features) {
        (void)key;
        if (!profile.registry.add(std::move(feature))) {
            set_error(error, "invalid registry entry");
            return std::nullopt;
        }
    }
    profile.templates = std::move(templates);
    const auto errors = validate(profile);
    if (!errors.empty()) {
        set_error(error, errors.front());
        return std::nullopt;
    }
    return profile;
}

}  // namespace lumen::govdata
