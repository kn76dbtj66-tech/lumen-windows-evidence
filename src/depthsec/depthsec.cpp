#include "lumen/depthsec/depthsec.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <limits>
#include <utility>

namespace lumen::depthsec {
namespace {

constexpr std::array<FeatureStatus, 6> statuses{
    FeatureStatus::planned,
    FeatureStatus::partial,
    FeatureStatus::implemented,
    FeatureStatus::verified,
    FeatureStatus::blocked,
    FeatureStatus::missing
};

bool fail(std::string* error, std::string message)
{
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

bool is_space(char value)
{
    return value == ' ' || value == '\t' || value == '\r' ||
           value == '\n' || value == '\f' || value == '\v';
}

bool has_non_space(std::string_view value)
{
    return std::any_of(value.begin(), value.end(), [](char ch) {
        return !is_space(ch);
    });
}

bool known_status(FeatureStatus status)
{
    switch (status) {
    case FeatureStatus::planned:
    case FeatureStatus::partial:
    case FeatureStatus::implemented:
    case FeatureStatus::verified:
    case FeatureStatus::blocked:
    case FeatureStatus::missing:
        return true;
    }
    return false;
}

std::string_view status_token(FeatureStatus status)
{
    switch (status) {
    case FeatureStatus::planned: return "p";
    case FeatureStatus::partial: return "pa";
    case FeatureStatus::implemented: return "i";
    case FeatureStatus::verified: return "v";
    case FeatureStatus::blocked: return "b";
    case FeatureStatus::missing: return "m";
    }
    return {};
}

std::optional<FeatureStatus> parse_status(std::string_view token)
{
    for (const auto status : statuses) {
        if (status_token(status) == token) {
            return status;
        }
    }
    return std::nullopt;
}

bool known_ai_state(AiHooksState state)
{
    return state == AiHooksState::absent ||
           state == AiHooksState::partial ||
           state == AiHooksState::implemented;
}

bool known_perf_state(PerfState state)
{
    return state == PerfState::unmeasured ||
           state == PerfState::measured ||
           state == PerfState::over_budget;
}

std::size_t feature_total(const Section& section)
{
    std::size_t total = 0;
    for (const auto& [status, count] : section.feature_counts) {
        (void)status;
        if (count > std::numeric_limits<std::size_t>::max() - total) {
            return std::numeric_limits<std::size_t>::max();
        }
        total += count;
    }
    return total;
}

void normalize_tags(std::vector<std::string>& tags)
{
    std::sort(tags.begin(), tags.end());
    tags.erase(std::unique(tags.begin(), tags.end()), tags.end());
}

std::string percent_encode(std::string_view value)
{
    constexpr char digits[] = "0123456789ABCDEF";
    std::string result;
    for (const unsigned char ch : value) {
        const bool unreserved =
            (ch >= 'a' && ch <= 'z') ||
            (ch >= 'A' && ch <= 'Z') ||
            (ch >= '0' && ch <= '9') ||
            ch == '-' || ch == '_' || ch == '.' || ch == '~';
        if (unreserved) {
            result.push_back(static_cast<char>(ch));
        } else {
            result.push_back('%');
            result.push_back(digits[ch >> 4U]);
            result.push_back(digits[ch & 0x0FU]);
        }
    }
    return result;
}

int hex_value(char ch)
{
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    return -1;
}

bool percent_decode(std::string_view encoded, std::string& result)
{
    result.clear();
    result.reserve(encoded.size());
    for (std::size_t index = 0; index < encoded.size(); ++index) {
        if (encoded[index] != '%') {
            result.push_back(encoded[index]);
            continue;
        }
        if (index + 2 >= encoded.size()) {
            return false;
        }
        const int high = hex_value(encoded[index + 1]);
        const int low = hex_value(encoded[index + 2]);
        if (high < 0 || low < 0) {
            return false;
        }
        result.push_back(static_cast<char>((high << 4) | low));
        index += 2;
    }
    return true;
}

std::vector<std::string_view> split(std::string_view text, char delimiter)
{
    std::vector<std::string_view> result;
    std::size_t start = 0;
    while (start <= text.size()) {
        const auto end = text.find(delimiter, start);
        if (end == std::string_view::npos) {
            result.push_back(text.substr(start));
            break;
        }
        result.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    return result;
}

bool parse_size(std::string_view text, std::size_t& value)
{
    if (text.empty()) {
        return false;
    }
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}

bool validate(const Section& section, std::string* error)
{
    if (!has_non_space(section.id)) {
        return fail(error, "section id is empty");
    }
    if (section.micro_done > section.micro_total) {
        return fail(error, "micro_done exceeds micro_total");
    }
    if (!known_ai_state(section.ai_hooks)) {
        return fail(error, "unknown ai_hooks state");
    }
    if (!known_perf_state(section.perf)) {
        return fail(error, "unknown performance state");
    }

    std::size_t total = 0;
    for (const auto& [status, count] : section.feature_counts) {
        if (!known_status(status)) {
            return fail(error, "unknown feature status");
        }
        if (count > std::numeric_limits<std::size_t>::max() - total) {
            return fail(error, "feature count overflow");
        }
        total += count;
    }
    if (section.depth_complete_count > total) {
        return fail(error, "depth_complete_count exceeds feature count");
    }
    for (const auto& tag : section.tags) {
        if (!has_non_space(tag)) {
            return fail(error, "tags cannot be empty");
        }
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

std::string lower_ascii(std::string_view text)
{
    std::string result;
    result.reserve(text.size());
    for (const unsigned char ch : text) {
        if (ch >= 'A' && ch <= 'Z') {
            result.push_back(static_cast<char>(ch - 'A' + 'a'));
        } else {
            result.push_back(static_cast<char>(ch));
        }
    }
    return result;
}

bool contains_text(std::string_view value, std::string_view needle)
{
    return lower_ascii(value).find(needle) != std::string::npos;
}

bool text_matches(const Section& section, std::string_view needle)
{
    if (contains_text(section.id, needle) ||
        contains_text(section.name, needle) ||
        contains_text(section.scope, needle) ||
        contains_text(section.description, needle) ||
        contains_text(section.windows_evidence, needle)) {
        return true;
    }
    return std::any_of(section.tags.begin(), section.tags.end(),
                       [needle](const std::string& tag) {
                           return contains_text(tag, needle);
                       });
}

bool has_status(const Section& section, FeatureStatus status)
{
    const auto found = section.feature_counts.find(status);
    return found != section.feature_counts.end() && found->second != 0;
}

int ai_rank(AiHooksState state)
{
    switch (state) {
    case AiHooksState::absent: return 0;
    case AiHooksState::partial: return 1;
    case AiHooksState::implemented: return 2;
    }
    return 0;
}

} // namespace

std::string_view status_name(FeatureStatus status)
{
    switch (status) {
    case FeatureStatus::planned: return "planned";
    case FeatureStatus::partial: return "partial";
    case FeatureStatus::implemented: return "implemented";
    case FeatureStatus::verified: return "verified";
    case FeatureStatus::blocked: return "blocked";
    case FeatureStatus::missing: return "missing";
    }
    return "unknown";
}

std::string_view ai_hooks_name(AiHooksState state)
{
    switch (state) {
    case AiHooksState::absent: return "absent";
    case AiHooksState::partial: return "partial";
    case AiHooksState::implemented: return "implemented";
    }
    return "unknown";
}

std::string_view perf_name(PerfState state)
{
    switch (state) {
    case PerfState::unmeasured: return "unmeasured";
    case PerfState::measured: return "measured";
    case PerfState::over_budget: return "over_budget";
    }
    return "unknown";
}

bool valid_section(const Section& section, std::string* error)
{
    return validate(section, error);
}

ClosureEvaluation evaluate_closure(const Section& section)
{
    ClosureEvaluation result;
    const auto total = feature_total(section);
    const auto disallowed =
        has_status(section, FeatureStatus::planned) ||
        has_status(section, FeatureStatus::partial) ||
        has_status(section, FeatureStatus::blocked) ||
        has_status(section, FeatureStatus::missing);

    result.feature_statuses_ready = total != 0 && !disallowed;
    result.microfunctionalities_ready = section.micro_done == section.micro_total;
    result.ai_hooks_ready = section.ai_hooks == AiHooksState::implemented;
    result.performance_ready = section.perf == PerfState::measured;
    result.depth_count_ready =
        total != 0 && section.depth_complete_count == total;
    result.windows_evidence_present = has_non_space(section.windows_evidence);
    result.ready = result.feature_statuses_ready &&
                   result.microfunctionalities_ready &&
                   result.ai_hooks_ready &&
                   result.performance_ready &&
                   result.depth_count_ready &&
                   result.windows_evidence_present;

    if (!result.feature_statuses_ready) {
        result.unmet.emplace_back("features must be implemented or verified");
    }
    if (!result.microfunctionalities_ready) {
        result.unmet.emplace_back("microfunctionalities are incomplete");
    }
    if (!result.ai_hooks_ready) {
        result.unmet.emplace_back("AI hooks are not implemented");
    }
    if (!result.performance_ready) {
        result.unmet.emplace_back("performance is not measured within budget");
    }
    if (!result.depth_count_ready) {
        result.unmet.emplace_back("depth-complete count does not cover all features");
    }
    if (!result.windows_evidence_present) {
        result.unmet.emplace_back("Windows evidence is missing");
    }
    return result;
}

Section merge_sections(const Section& destination, const Section& source)
{
    if (destination.id != source.id) {
        return destination;
    }

    Section result = destination;
    for (const auto status : statuses) {
        const auto left = result.feature_counts.find(status);
        const auto right = source.feature_counts.find(status);
        const std::size_t left_count =
            left == result.feature_counts.end() ? 0 : left->second;
        const std::size_t right_count =
            right == source.feature_counts.end() ? 0 : right->second;
        result.feature_counts[status] = std::max(left_count, right_count);
    }
    result.micro_done = std::max(destination.micro_done, source.micro_done);
    result.micro_total = std::max(destination.micro_total, source.micro_total);
    result.depth_complete_count =
        std::max(destination.depth_complete_count, source.depth_complete_count);
    if (ai_rank(source.ai_hooks) > ai_rank(result.ai_hooks)) {
        result.ai_hooks = source.ai_hooks;
    }
    if (destination.perf == PerfState::over_budget ||
        source.perf == PerfState::over_budget) {
        result.perf = PerfState::over_budget;
    } else if (destination.perf == PerfState::measured ||
               source.perf == PerfState::measured) {
        result.perf = PerfState::measured;
    }
    if (result.name.empty()) result.name = source.name;
    if (result.scope.empty()) result.scope = source.scope;
    if (result.description.empty()) result.description = source.description;
    if (!has_non_space(result.windows_evidence)) {
        result.windows_evidence = source.windows_evidence;
    }
    result.tags.insert(result.tags.end(), source.tags.begin(), source.tags.end());
    normalize_tags(result.tags);
    return result;
}

std::vector<SectionTemplate> section_templates()
{
    return {
        {"blank", "Blank section", 0},
        {"depth28", "28-point depth checklist", default_microfunctionalities}
    };
}

std::optional<Section> make_from_template(
    std::string_view template_id,
    std::string id,
    std::string* error)
{
    for (const auto& section_template : section_templates()) {
        if (section_template.id != template_id) {
            continue;
        }
        Section section;
        section.id = std::move(id);
        section.name = section_template.label;
        section.scope = std::string(default_scope);
        section.micro_total = section_template.micro_total;
        if (!valid_section(section, error)) {
            return std::nullopt;
        }
        return section;
    }
    fail(error, "unknown section template");
    return std::nullopt;
}

std::optional<std::string> encode_section(
    const Section& section,
    std::string* error)
{
    if (!valid_section(section, error)) {
        return std::nullopt;
    }

    Section canonical = section;
    normalize_tags(canonical.tags);

    std::string counts;
    for (const auto status : statuses) {
        if (!counts.empty()) counts.push_back(',');
        const auto found = canonical.feature_counts.find(status);
        const auto count = found == canonical.feature_counts.end() ? 0 : found->second;
        counts.append(status_token(status));
        counts.push_back('=');
        counts.append(std::to_string(count));
    }

    std::string tags;
    for (const auto& tag : canonical.tags) {
        if (!tags.empty()) tags.push_back(',');
        tags.append(percent_encode(tag));
    }

    std::string result = "LDS1|";
    result.append(percent_encode(canonical.id));
    result.push_back('|');
    result.append(percent_encode(canonical.name));
    result.push_back('|');
    result.append(percent_encode(canonical.scope));
    result.push_back('|');
    result.append(percent_encode(canonical.description));
    result.push_back('|');
    result.append(counts);
    result.push_back('|');
    result.append(std::to_string(canonical.micro_done));
    result.push_back('|');
    result.append(std::to_string(canonical.micro_total));
    result.push_back('|');
    result.append(ai_hooks_name(canonical.ai_hooks));
    result.push_back('|');
    result.append(perf_name(canonical.perf));
    result.push_back('|');
    result.append(std::to_string(canonical.depth_complete_count));
    result.push_back('|');
    result.append(percent_encode(canonical.windows_evidence));
    result.push_back('|');
    result.append(tags);
    if (error != nullptr) error->clear();
    return result;
}

std::optional<Section> decode_section(
    std::string_view encoded,
    std::string* error)
{
    const auto fields = split(encoded, '|');
    if (fields.size() != 13 || fields[0] != "LDS1") {
        fail(error, "expected LDS1 record with 13 fields");
        return std::nullopt;
    }

    Section section;
    if (!percent_decode(fields[1], section.id) ||
        !percent_decode(fields[2], section.name) ||
        !percent_decode(fields[3], section.scope) ||
        !percent_decode(fields[4], section.description) ||
        !percent_decode(fields[11], section.windows_evidence)) {
        fail(error, "invalid percent escape");
        return std::nullopt;
    }

    const auto count_items = split(fields[5], ',');
    if (count_items.size() != statuses.size()) {
        fail(error, "feature counts must contain six statuses");
        return std::nullopt;
    }
    for (const auto item : count_items) {
        const auto separator = item.find('=');
        if (separator == std::string_view::npos) {
            fail(error, "invalid feature count");
            return std::nullopt;
        }
        const auto status = parse_status(item.substr(0, separator));
        std::size_t count = 0;
        if (!status || !parse_size(item.substr(separator + 1), count) ||
            section.feature_counts.contains(*status)) {
            fail(error, "invalid or duplicate feature count");
            return std::nullopt;
        }
        section.feature_counts.emplace(*status, count);
    }

    if (!parse_size(fields[6], section.micro_done) ||
        !parse_size(fields[7], section.micro_total) ||
        !parse_size(fields[10], section.depth_complete_count)) {
        fail(error, "invalid numeric field");
        return std::nullopt;
    }

    if (fields[8] == "absent") {
        section.ai_hooks = AiHooksState::absent;
    } else if (fields[8] == "partial") {
        section.ai_hooks = AiHooksState::partial;
    } else if (fields[8] == "implemented") {
        section.ai_hooks = AiHooksState::implemented;
    } else {
        fail(error, "unknown ai_hooks state");
        return std::nullopt;
    }

    if (fields[9] == "unmeasured") {
        section.perf = PerfState::unmeasured;
    } else if (fields[9] == "measured") {
        section.perf = PerfState::measured;
    } else if (fields[9] == "over_budget") {
        section.perf = PerfState::over_budget;
    } else {
        fail(error, "unknown performance state");
        return std::nullopt;
    }

    if (!fields[12].empty()) {
        for (const auto tag : split(fields[12], ',')) {
            std::string decoded;
            if (!percent_decode(tag, decoded)) {
                fail(error, "invalid tag escape");
                return std::nullopt;
            }
            section.tags.push_back(std::move(decoded));
        }
    }
    normalize_tags(section.tags);
    if (!valid_section(section, error)) {
        return std::nullopt;
    }
    return section;
}

bool Registry::upsert(Section section, std::string* error)
{
    if (!valid_section(section, error)) {
        return false;
    }
    normalize_tags(section.tags);
    sections_.insert_or_assign(section.id, std::move(section));
    return true;
}

bool Registry::merge(const Section& section, std::string* error)
{
    if (!valid_section(section, error)) {
        return false;
    }
    const auto found = sections_.find(section.id);
    if (found == sections_.end()) {
        return upsert(section, error);
    }
    return upsert(merge_sections(found->second, section), error);
}

bool Registry::erase(std::string_view id)
{
    return sections_.erase(std::string(id)) != 0;
}

void Registry::clear()
{
    sections_.clear();
}

const Section* Registry::find(std::string_view id) const
{
    const auto found = sections_.find(id);
    return found == sections_.end() ? nullptr : &found->second;
}

Section* Registry::find(std::string_view id)
{
    const auto found = sections_.find(id);
    return found == sections_.end() ? nullptr : &found->second;
}

std::vector<Section> Registry::sections() const
{
    std::vector<Section> result;
    result.reserve(sections_.size());
    for (const auto& [id, section] : sections_) {
        (void)id;
        result.push_back(section);
    }
    return result;
}

std::size_t Registry::size() const
{
    return sections_.size();
}

std::string export_registry(const Registry& registry)
{
    std::string result;
    for (const auto& section : registry.sections()) {
        const auto encoded = encode_section(section);
        if (!encoded) {
            continue;
        }
        result.append(*encoded);
        result.push_back('\n');
    }
    return result;
}

bool import_registry(
    Registry& registry,
    std::string_view encoded,
    ImportMode mode,
    std::string* error)
{
    Registry candidate = mode == ImportMode::merge ? registry : Registry{};
    std::size_t line_number = 0;
    std::size_t start = 0;
    while (start < encoded.size()) {
        ++line_number;
        const auto end = encoded.find('\n', start);
        const auto line_end =
            end == std::string_view::npos ? encoded.size() : end;
        auto line = encoded.substr(start, line_end - start);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        if (!line.empty()) {
            std::string decode_error;
            const auto section = decode_section(line, &decode_error);
            if (!section) {
                return fail(error, "line " + std::to_string(line_number) +
                                       ": " + decode_error);
            }
            std::string update_error;
            const bool updated = mode == ImportMode::merge
                                     ? candidate.merge(*section, &update_error)
                                     : candidate.upsert(*section, &update_error);
            if (!updated) {
                return fail(error, "line " + std::to_string(line_number) +
                                       ": " + update_error);
            }
        }
        if (end == std::string_view::npos) {
            break;
        }
        start = end + 1;
    }
    registry = std::move(candidate);
    if (error != nullptr) error->clear();
    return true;
}

std::vector<Section> search(
    const Registry& registry,
    const SearchOptions& options)
{
    std::vector<Section> result;
    const auto needle = lower_ascii(options.filter.text);
    for (const auto& section : registry.sections()) {
        if (!needle.empty() && !text_matches(section, needle)) {
            continue;
        }
        if (options.filter.exact_scope &&
            section.scope != *options.filter.exact_scope) {
            continue;
        }
        if (options.filter.feature_status &&
            !has_status(section, *options.filter.feature_status)) {
            continue;
        }
        if (options.filter.ai_hooks &&
            section.ai_hooks != *options.filter.ai_hooks) {
            continue;
        }
        if (options.filter.perf && section.perf != *options.filter.perf) {
            continue;
        }
        if (options.filter.closure_ready &&
            evaluate_closure(section).ready != *options.filter.closure_ready) {
            continue;
        }
        result.push_back(section);
    }

    const auto primary_less = [&options](const Section& left,
                                         const Section& right) {
        switch (options.sort_by) {
        case SortBy::id:
            return options.descending ? left.id > right.id : left.id < right.id;
        case SortBy::name:
            return options.descending ? left.name > right.name
                                      : left.name < right.name;
        case SortBy::scope:
            return options.descending ? left.scope > right.scope
                                      : left.scope < right.scope;
        case SortBy::feature_count: {
            const auto left_count = feature_total(left);
            const auto right_count = feature_total(right);
            return options.descending ? left_count > right_count
                                      : left_count < right_count;
        }
        case SortBy::closure_readiness: {
            const auto left_ready = evaluate_closure(left).ready;
            const auto right_ready = evaluate_closure(right).ready;
            return options.descending ? left_ready > right_ready
                                      : left_ready < right_ready;
        }
        }
        return left.id < right.id;
    };

    std::sort(result.begin(), result.end(), [&primary_less](const Section& left,
                                                            const Section& right) {
        if (primary_less(left, right)) return true;
        if (primary_less(right, left)) return false;
        return left.id < right.id;
    });
    return result;
}

} // namespace lumen::depthsec
