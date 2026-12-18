#include "lumen/cueguard/cueguard.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <locale>
#include <set>
#include <sstream>
#include <utility>

namespace lumen::cueguard {
namespace {

std::string ascii_lower(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (const unsigned char ch : value) {
        if (ch >= 'A' && ch <= 'Z') {
            result.push_back(static_cast<char>(ch + ('a' - 'A')));
        } else {
            result.push_back(static_cast<char>(ch));
        }
    }
    return result;
}

void canonicalize_tags(std::vector<std::string>& tags) {
    std::sort(tags.begin(), tags.end());
    tags.erase(std::unique(tags.begin(), tags.end()), tags.end());
}

bool has_tag(const CueList& list, std::string_view tag) {
    const std::string wanted = ascii_lower(tag);
    for (const auto& item : list.tags) {
        if (ascii_lower(item) == wanted) {
            return true;
        }
    }
    for (const auto& cue : list.cues) {
        for (const auto& item : cue.tags) {
            if (ascii_lower(item) == wanted) {
                return true;
            }
        }
    }
    return false;
}

bool valid_number(double value) {
    return std::isfinite(value);
}

std::string format_number(double value) {
    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << std::setprecision(17) << value;
    return output.str();
}

std::string escape_field(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (const char ch : value) {
        switch (ch) {
        case '\\': result += "\\\\"; break;
        case '\t': result += "\\t"; break;
        case '\n': result += "\\n"; break;
        case '\r': result += "\\r"; break;
        default: result.push_back(ch); break;
        }
    }
    return result;
}

void append_row(std::string& output, const std::vector<std::string>& fields) {
    output.push_back('\n');
    for (std::size_t i = 0; i < fields.size(); ++i) {
        if (i != 0) {
            output.push_back('\t');
        }
        output += escape_field(fields[i]);
    }
}

std::vector<std::string_view> split_fields(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    while (start <= line.size()) {
        const std::size_t end = line.find('\t', start);
        if (end == std::string_view::npos) {
            fields.push_back(line.substr(start));
            break;
        }
        fields.push_back(line.substr(start, end - start));
        start = end + 1;
    }
    return fields;
}

std::vector<std::string_view> split_lines(std::string_view text) {
    std::vector<std::string_view> lines;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t end = text.find('\n', start);
        std::string_view line = end == std::string_view::npos
            ? text.substr(start)
            : text.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        if (!line.empty()) {
            lines.push_back(line);
        }
        if (end == std::string_view::npos) {
            break;
        }
        start = end + 1;
    }
    return lines;
}

bool unescape_field(std::string_view value, std::string& output) {
    output.clear();
    output.reserve(value.size());
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] != '\\') {
            output.push_back(value[i]);
            continue;
        }
        if (++i >= value.size()) {
            return false;
        }
        switch (value[i]) {
        case '\\': output.push_back('\\'); break;
        case 't': output.push_back('\t'); break;
        case 'n': output.push_back('\n'); break;
        case 'r': output.push_back('\r'); break;
        default: return false;
        }
    }
    return true;
}

bool parse_size(std::string_view value, std::size_t& result) {
    if (value.empty()) {
        return false;
    }
    const char* const begin = value.data();
    const char* const end = begin + value.size();
    const auto parsed = std::from_chars(begin, end, result);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

bool parse_double(std::string_view value, double& result) {
    std::istringstream input{std::string(value)};
    input.imbue(std::locale::classic());
    input >> result;
    if (!input) {
        return false;
    }
    input >> std::ws;
    return input.peek() == std::char_traits<char>::eof() && valid_number(result);
}

std::string optional_number(const std::optional<double>& value) {
    return value ? format_number(*value) : std::string{};
}

bool parse_optional_number(std::string_view value, std::optional<double>& result) {
    if (value.empty()) {
        result.reset();
        return true;
    }
    double parsed = 0.0;
    if (!parse_double(value, parsed)) {
        return false;
    }
    result = parsed;
    return true;
}

Severity mode_severity(GuardMode mode) {
    return mode == GuardMode::block ? Severity::blocked : Severity::warning;
}

bool text_matches(const CueList& list, std::string_view query) {
    const std::string needle = ascii_lower(query);
    if (needle.empty()) {
        return true;
    }
    const auto contains = [&needle](std::string_view value) {
        return ascii_lower(value).find(needle) != std::string::npos;
    };
    if (contains(list.id) || contains(list.name)) {
        return true;
    }
    for (const auto& tag : list.tags) {
        if (contains(tag)) {
            return true;
        }
    }
    for (const auto& cue : list.cues) {
        if (contains(cue.id) || contains(cue.name)) {
            return true;
        }
        for (const auto& tag : cue.tags) {
            if (contains(tag)) {
                return true;
            }
        }
    }
    return false;
}

} // namespace

bool Evaluation::has_warnings() const {
    return std::any_of(findings.begin(), findings.end(), [](const Finding& finding) {
        return finding.severity == Severity::warning;
    });
}

std::size_t TemplateEvaluation::failed_count() const {
    return static_cast<std::size_t>(std::count_if(
        checks.begin(), checks.end(), [](const TemplateCheck& check) {
            return check.present && !check.passed;
        }));
}

std::size_t TemplateEvaluation::missing_count() const {
    return static_cast<std::size_t>(std::count_if(
        checks.begin(), checks.end(), [](const TemplateCheck& check) {
            return !check.present;
        }));
}

Evaluation evaluate(const CueList& list, const SafetyProfile& profile) {
    Evaluation result;
    const auto add = [&result](std::string rule, std::string cue_id, Severity severity,
                               std::string message) {
        if (severity == Severity::blocked) {
            result.blocked = true;
        }
        result.findings.push_back(
            {std::move(rule), std::move(cue_id), severity, std::move(message)});
    };

    const bool profile_valid =
        valid_number(profile.max_flashes_per_second) &&
        profile.max_flashes_per_second >= 0.0 &&
        valid_number(profile.intensity_jump_threshold) &&
        profile.intensity_jump_threshold >= 0.0 &&
        profile.intensity_jump_threshold <= 1.0 &&
        valid_number(profile.high_intensity_threshold) &&
        valid_number(profile.low_intensity_threshold) &&
        profile.low_intensity_threshold >= 0.0 &&
        profile.high_intensity_threshold <= 1.0 &&
        profile.high_intensity_threshold > profile.low_intensity_threshold;
    if (!profile_valid) {
        add("profile.invalid", {}, Severity::blocked, "Safety profile has invalid limits.");
        return result;
    }

    for (const auto& cue : list.cues) {
        const bool timing_valid =
            valid_number(cue.fade_in_s) && cue.fade_in_s >= 0.0 &&
            valid_number(cue.fade_out_s) && cue.fade_out_s >= 0.0 &&
            (!cue.follow_s || (valid_number(*cue.follow_s) && *cue.follow_s >= 0.0)) &&
            (!cue.hang_s || (valid_number(*cue.hang_s) && *cue.hang_s >= 0.0));
        const bool levels_valid =
            valid_number(cue.strobe_hz) && cue.strobe_hz >= 0.0 &&
            valid_number(cue.intensity_peak) &&
            cue.intensity_peak >= 0.0 && cue.intensity_peak <= 1.0;
        if (!timing_valid || !levels_valid) {
            add("cue.invalid", cue.id, Severity::blocked,
                "Cue contains an invalid time, strobe rate, or intensity.");
        }
        if (cue.blackout || cue.intensity_peak <= 0.0) {
            add("blackout", cue.id, mode_severity(profile.blackout_mode),
                "Blackout cue requires review.");
        }
        if (valid_number(cue.strobe_hz) &&
            cue.strobe_hz > profile.max_flashes_per_second) {
            add("strobe.rate", cue.id, mode_severity(profile.strobe_mode),
                "Strobe rate exceeds the photosensitivity limit.");
        }
    }

    for (std::size_t i = 1; i < list.cues.size(); ++i) {
        const Cue& previous = list.cues[i - 1];
        const Cue& current = list.cues[i];
        if (valid_number(previous.intensity_peak) && valid_number(current.intensity_peak) &&
            std::abs(current.intensity_peak - previous.intensity_peak) >
                profile.intensity_jump_threshold) {
            add("intensity.jump", current.id, mode_severity(profile.intensity_jump_mode),
                "Adjacent cue intensity peaks change sharply.");
        }
    }

    const auto interval = [&list](std::size_t index) {
        const Cue& from = list.cues[index];
        const Cue& to = list.cues[index + 1];
        if (from.follow_s) {
            return *from.follow_s;
        }
        if (from.hang_s) {
            return *from.hang_s;
        }
        return from.fade_out_s + to.fade_in_s;
    };
    for (std::size_t i = 0; i + 2 < list.cues.size(); ++i) {
        const Cue& first = list.cues[i];
        const Cue& middle = list.cues[i + 1];
        const Cue& last = list.cues[i + 2];
        const bool alternating =
            (first.intensity_peak >= profile.high_intensity_threshold &&
             middle.intensity_peak <= profile.low_intensity_threshold &&
             last.intensity_peak >= profile.high_intensity_threshold) ||
            (first.intensity_peak <= profile.low_intensity_threshold &&
             middle.intensity_peak >= profile.high_intensity_threshold &&
             last.intensity_peak <= profile.low_intensity_threshold);
        if (!alternating) {
            continue;
        }
        const double elapsed = interval(i) + interval(i + 1);
        if (!valid_number(elapsed) || elapsed <= 0.0) {
            continue;
        }
        const double flashes_per_second = 1.0 / elapsed;
        if (!valid_number(flashes_per_second) ||
            flashes_per_second > profile.max_flashes_per_second) {
            add("flash.sequence", last.id, mode_severity(profile.rapid_sequence_mode),
                "Alternating intensity peaks exceed the photosensitivity limit.");
        }
    }
    return result;
}

std::string encode(const CueList& list) {
    std::string output = "LUMEN-CUEGUARD\t1";

    std::vector<std::string> list_tags = list.tags;
    canonicalize_tags(list_tags);
    std::vector<std::string> list_row{"L", list.id, list.name, std::to_string(list_tags.size())};
    list_row.insert(list_row.end(), list_tags.begin(), list_tags.end());
    append_row(output, list_row);

    for (const auto& cue : list.cues) {
        std::vector<std::string> cue_tags = cue.tags;
        canonicalize_tags(cue_tags);
        std::vector<std::string> row{
            "C", cue.id, cue.name, format_number(cue.fade_in_s),
            format_number(cue.fade_out_s), optional_number(cue.follow_s),
            optional_number(cue.hang_s), format_number(cue.strobe_hz),
            format_number(cue.intensity_peak), cue.blackout ? "1" : "0",
            std::to_string(cue_tags.size())
        };
        row.insert(row.end(), cue_tags.begin(), cue_tags.end());
        append_row(output, row);
    }
    return output;
}

std::optional<CueList> decode(std::string_view text, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    const auto reject = [error](std::string_view message) -> std::optional<CueList> {
        if (error != nullptr) {
            error->assign(message.data(), message.size());
        }
        return std::nullopt;
    };

    const auto lines = split_lines(text);
    if (lines.empty()) {
        return reject("Input is empty.");
    }
    const auto header = split_fields(lines.front());
    if (header.size() != 2 || header[0] != "LUMEN-CUEGUARD" || header[1] != "1") {
        return reject("Unsupported cue list header.");
    }

    CueList list;
    bool have_list = false;
    std::set<std::string> cue_ids;
    for (std::size_t line_index = 1; line_index < lines.size(); ++line_index) {
        const auto raw = split_fields(lines[line_index]);
        std::vector<std::string> fields;
        fields.reserve(raw.size());
        for (const auto field : raw) {
            std::string decoded_field;
            if (!unescape_field(field, decoded_field)) {
                return reject("Invalid escape sequence.");
            }
            fields.push_back(std::move(decoded_field));
        }

        if (fields.empty()) {
            return reject("Empty record.");
        }
        if (fields[0] == "L") {
            if (have_list || fields.size() < 4) {
                return reject("Invalid list record.");
            }
            std::size_t tag_count = 0;
            if (!parse_size(fields[3], tag_count) || fields.size() != 4 + tag_count) {
                return reject("Invalid list tag count.");
            }
            list.id = fields[1];
            list.name = fields[2];
            if (list.id.empty()) {
                return reject("List id is empty.");
            }
            list.tags.assign(fields.begin() + 4, fields.end());
            canonicalize_tags(list.tags);
            have_list = true;
            continue;
        }

        if (fields[0] != "C" || !have_list || fields.size() < 11) {
            return reject("Invalid cue record.");
        }
        std::size_t tag_count = 0;
        if (!parse_size(fields[10], tag_count) || fields.size() != 11 + tag_count) {
            return reject("Invalid cue tag count.");
        }

        Cue cue;
        cue.id = fields[1];
        cue.name = fields[2];
        if (cue.id.empty() || !cue_ids.insert(cue.id).second) {
            return reject("Cue id is empty or duplicated.");
        }
        if (!parse_double(fields[3], cue.fade_in_s) ||
            !parse_double(fields[4], cue.fade_out_s) ||
            !parse_optional_number(fields[5], cue.follow_s) ||
            !parse_optional_number(fields[6], cue.hang_s) ||
            !parse_double(fields[7], cue.strobe_hz) ||
            !parse_double(fields[8], cue.intensity_peak)) {
            return reject("Invalid cue number.");
        }
        if (fields[9] == "1") {
            cue.blackout = true;
        } else if (fields[9] == "0") {
            cue.blackout = false;
        } else {
            return reject("Invalid blackout flag.");
        }
        cue.tags.assign(fields.begin() + 11, fields.end());
        canonicalize_tags(cue.tags);
        list.cues.push_back(std::move(cue));
    }

    if (!have_list) {
        return reject("List record is missing.");
    }
    return list;
}

std::vector<Preset> built_in_presets() {
    Cue fade;
    fade.id = "cue.fade";
    fade.name = "Soft Fade";
    fade.fade_in_s = 1.0;
    fade.fade_out_s = 1.0;
    fade.intensity_peak = 0.6;
    fade.tags = {"demo-safe", "fade"};

    CueList safe_list;
    safe_list.id = "preset.safe_fade";
    safe_list.name = "Safe Fade Demo";
    safe_list.tags = {"demo-safe", "fade"};
    safe_list.cues.push_back(fade);

    Cue blackout;
    blackout.id = "cue.blackout";
    blackout.name = "Blackout";
    blackout.blackout = true;
    blackout.intensity_peak = 0.0;
    blackout.tags = {"blackout"};

    CueList blackout_list;
    blackout_list.id = "preset.blackout";
    blackout_list.name = "Blackout Demo";
    blackout_list.tags = {"demo-safe", "blackout"};
    blackout_list.cues.push_back(blackout);

    return {{"safe_fade", "Safe Fade Demo", std::move(safe_list)},
            {"blackout", "Blackout Demo", std::move(blackout_list)}};
}

std::vector<CueTemplate> built_in_templates() {
    CueTemplate safe;
    safe.id = "template.safe_demo";
    safe.name = "Safe Demo";
    safe.required_tags = {"demo-safe"};
    safe.min_cues = 1;
    safe.max_strobe_hz = 3.0;
    return {std::move(safe)};
}

TemplateEvaluation evaluate_template(const CueList& list, const CueTemplate& cue_template) {
    TemplateEvaluation result;
    const auto add = [&result](std::string criterion, bool present, bool passed) {
        result.checks.push_back({std::move(criterion), present, passed});
        if (!present || !passed) {
            result.matches = false;
        }
    };

    for (const auto& tag : cue_template.required_tags) {
        add("tag:" + tag, true, has_tag(list, tag));
    }
    if (cue_template.min_cues) {
        add("min_cues", true, list.cues.size() >= *cue_template.min_cues);
    }
    if (cue_template.max_strobe_hz) {
        const bool present = !list.cues.empty();
        double maximum = 0.0;
        for (const auto& cue : list.cues) {
            maximum = std::max(maximum, cue.strobe_hz);
        }
        add("max_strobe_hz", present,
            present && maximum <= *cue_template.max_strobe_hz);
    }
    return result;
}

bool Registry::insert(CueList list) {
    if (list.id.empty()) {
        return false;
    }
    const std::string id = list.id;
    return entries_.emplace(id, std::move(list)).second;
}

void Registry::upsert(CueList list) {
    if (!list.id.empty()) {
        entries_.insert_or_assign(list.id, std::move(list));
    }
}

bool Registry::erase(std::string_view id) {
    return entries_.erase(std::string(id)) != 0;
}

const CueList* Registry::find(std::string_view id) const {
    const auto found = entries_.find(id);
    return found == entries_.end() ? nullptr : &found->second;
}

std::vector<std::string> Registry::ids() const {
    std::vector<std::string> result;
    result.reserve(entries_.size());
    for (const auto& entry : entries_) {
        result.push_back(entry.first);
    }
    return result;
}

std::vector<CueList> Registry::search(const SearchOptions& options) const {
    std::vector<CueList> result;
    for (const auto& entry : entries_) {
        const CueList& list = entry.second;
        if (!text_matches(list, options.query)) {
            continue;
        }
        if (options.tag && !has_tag(list, *options.tag)) {
            continue;
        }
        result.push_back(list);
    }

    const auto compare = [&options](const CueList& left, const CueList& right) {
        int order = 0;
        if (options.sort_by == SortField::id) {
            const std::string left_id = ascii_lower(left.id);
            const std::string right_id = ascii_lower(right.id);
            order = left_id < right_id ? -1 : (left_id > right_id ? 1 : 0);
        } else if (options.sort_by == SortField::cue_count) {
            order = left.cues.size() < right.cues.size()
                ? -1 : (left.cues.size() > right.cues.size() ? 1 : 0);
        } else {
            const std::string left_name = ascii_lower(left.name);
            const std::string right_name = ascii_lower(right.name);
            order = left_name < right_name ? -1 : (left_name > right_name ? 1 : 0);
        }
        if (order != 0) {
            return options.descending ? order > 0 : order < 0;
        }
        return left.id < right.id;
    };
    std::sort(result.begin(), result.end(), compare);
    return result;
}

void Registry::merge(const Registry& other) {
    for (const auto& entry : other.entries_) {
        entries_.insert_or_assign(entry.first, entry.second);
    }
}

std::string Registry::export_text() const {
    std::string result;
    for (const auto& entry : entries_) {
        if (!result.empty()) {
            result += "\n\n";
        }
        result += encode(entry.second);
    }
    return result;
}

bool Registry::import_text(std::string_view text, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (text.empty()) {
        return true;
    }

    std::vector<CueList> imported;
    std::set<std::string> imported_ids;
    std::size_t start = 0;
    while (start < text.size()) {
        const std::size_t end = text.find("\n\n", start);
        const std::string_view block = end == std::string_view::npos
            ? text.substr(start)
            : text.substr(start, end - start);
        if (!block.empty()) {
            auto list = decode(block, error);
            if (!list) {
                return false;
            }
            if (!imported_ids.insert(list->id).second) {
                if (error != nullptr) {
                    *error = "Duplicate list id in import.";
                }
                return false;
            }
            imported.push_back(std::move(*list));
        }
        if (end == std::string_view::npos) {
            break;
        }
        start = end + 2;
    }

    for (auto& list : imported) {
        upsert(std::move(list));
    }
    return true;
}

bool Registry::add_preset(std::string_view preset_id, std::string id, std::string name) {
    if (id.empty()) {
        return false;
    }
    for (const auto& preset : built_in_presets()) {
        if (preset.id != preset_id) {
            continue;
        }
        CueList list = preset.cue_list;
        list.id = std::move(id);
        if (!name.empty()) {
            list.name = std::move(name);
        }
        return insert(std::move(list));
    }
    return false;
}

} // namespace lumen::cueguard
