#include "lumen/macrobust/macrobust.hpp"

#include <algorithm>
#include <iterator>
#include <array>
#include <charconv>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace lumen::macrobust {
namespace {

Issue issue(ErrorCode code, RecordKind kind, std::size_t index,
            std::string field, std::string message) {
    return {code, kind, index, std::move(field), std::move(message)};
}

bool valid_id(std::string_view value) {
    if (value.empty() || value.size() > 64) {
        return false;
    }
    for (const unsigned char c : value) {
        const bool alpha = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
        const bool digit = c >= '0' && c <= '9';
        if (!alpha && !digit && c != '_' && c != '-' && c != '.') {
            return false;
        }
    }
    return true;
}

bool parse_u32(std::string_view value, std::uint32_t& result) {
    if (value.empty()) {
        return false;
    }
    const auto parsed = std::from_chars(value.data(),
                                        value.data() + value.size(), result);
    return parsed.ec == std::errc{} &&
           parsed.ptr == value.data() + value.size();
}

bool parse_bool(std::string_view value, bool& result) {
    if (value == "0") {
        result = false;
        return true;
    }
    if (value == "1") {
        result = true;
        return true;
    }
    return false;
}

std::vector<std::string_view> split(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t begin = 0;
    for (;;) {
        const auto end = line.find('|', begin);
        if (end == std::string_view::npos) {
            fields.push_back(line.substr(begin));
            return fields;
        }
        fields.push_back(line.substr(begin, end - begin));
        begin = end + 1;
    }
}

int hex_value(char c) {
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

bool unreserved(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '-' ||
           c == '.' || c == '~';
}

bool decode_field(std::string_view input, std::string& output) {
    output.clear();
    output.reserve(input.size());
    for (std::size_t i = 0; i < input.size(); ++i) {
        const auto c = static_cast<unsigned char>(input[i]);
        if (c == '%') {
            if (i + 2 >= input.size()) {
                return false;
            }
            const int high = hex_value(input[i + 1]);
            const int low = hex_value(input[i + 2]);
            if (high < 0 || low < 0) {
                return false;
            }
            output.push_back(static_cast<char>((high << 4) | low));
            i += 2;
        } else {
            if (!unreserved(c)) {
                return false;
            }
            output.push_back(static_cast<char>(c));
        }
    }
    return true;
}

std::string encode_field(std::string_view input) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string output;
    output.reserve(input.size());
    for (const unsigned char c : input) {
        if (unreserved(c)) {
            output.push_back(static_cast<char>(c));
        } else {
            output.push_back('%');
            output.push_back(hex[c >> 4]);
            output.push_back(hex[c & 0x0F]);
        }
    }
    return output;
}

std::string_view kind_name(TriggerKind kind) {
    switch (kind) {
    case TriggerKind::manual:
        return "manual";
    case TriggerKind::event:
        return "event";
    case TriggerKind::interval:
        return "interval";
    }
    return {};
}

bool parse_kind(std::string_view value, TriggerKind& kind) {
    if (value == "manual") {
        kind = TriggerKind::manual;
        return true;
    }
    if (value == "event") {
        kind = TriggerKind::event;
        return true;
    }
    if (value == "interval") {
        kind = TriggerKind::interval;
        return true;
    }
    return false;
}

bool append_line(std::string& output, const std::string& line) {
    if (line.size() + 1 > kMaxProfileBytes - output.size()) {
        return false;
    }
    output.append(line);
    output.push_back('\n');
    return true;
}

bool parse_record(std::string_view line, Profile& profile,
                  std::size_t line_number, Issue& error) {
    const auto fields = split(line);
    const char tag = fields.empty() || fields[0].empty() ? '\0' : fields[0][0];
    RecordKind record_kind = RecordKind::profile;
    if (tag == 'M') {
        record_kind = RecordKind::macro;
    } else if (tag == 'T') {
        record_kind = RecordKind::trigger;
    } else if (tag == 'S') {
        record_kind = RecordKind::schedule;
    }

    const auto fail = [&](ErrorCode code, std::string field,
                          std::string message) {
        error = issue(code, record_kind, line_number, std::move(field),
                      std::move(message));
        return false;
    };

    if (tag == 'M') {
        if (fields.size() < 5 || fields[0] != "M") {
            return fail(ErrorCode::malformed_record, "record",
                        "Malformed macro record.");
        }
        Macro value;
        if (!decode_field(fields[1], value.id) ||
            !decode_field(fields[2], value.name)) {
            return fail(ErrorCode::invalid_escape, "text",
                        "Invalid escaped macro text.");
        }
        std::uint32_t count = 0;
        if (!parse_bool(fields[3], value.enabled) ||
            !parse_u32(fields[4], count)) {
            return fail(ErrorCode::invalid_field, "enabled_or_step_count",
                        "Invalid macro flag or step count.");
        }
        if (count > kMaxStepsPerMacro) {
            return fail(ErrorCode::limit_exceeded, "steps",
                        "Macro exceeds the step limit.");
        }
        if (fields.size() != 5 + static_cast<std::size_t>(count)) {
            return fail(ErrorCode::malformed_record, "steps",
                        "Macro step count does not match its fields.");
        }
        value.steps.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            std::string step;
            if (!decode_field(fields[5 + i], step)) {
                return fail(ErrorCode::invalid_escape, "step",
                            "Invalid escaped macro step.");
            }
            value.steps.push_back(std::move(step));
        }
        profile.macros.push_back(std::move(value));
        return true;
    }

    if (tag == 'T') {
        if (fields.size() != 7 || fields[0] != "T") {
            return fail(ErrorCode::malformed_record, "record",
                        "Malformed trigger record.");
        }
        Trigger value;
        if (!decode_field(fields[1], value.id) ||
            !decode_field(fields[2], value.macro_id) ||
            !decode_field(fields[4], value.event)) {
            return fail(ErrorCode::invalid_escape, "text",
                        "Invalid escaped trigger text.");
        }
        if (!parse_kind(fields[3], value.kind)) {
            return fail(ErrorCode::invalid_trigger, "kind",
                        "Unknown trigger kind.");
        }
        if (!parse_u32(fields[5], value.interval_ms) ||
            !parse_bool(fields[6], value.enabled)) {
            return fail(ErrorCode::invalid_field, "interval_or_enabled",
                        "Invalid trigger interval or flag.");
        }
        profile.triggers.push_back(std::move(value));
        return true;
    }

    if (tag == 'S') {
        if (fields.size() != 7 || fields[0] != "S") {
            return fail(ErrorCode::malformed_record, "record",
                        "Malformed schedule record.");
        }
        Schedule value;
        std::string id;
        std::string trigger_id;
        std::uint32_t days = 0;
        std::uint32_t start = 0;
        std::uint32_t end = 0;
        if (!decode_field(fields[1], id) ||
            !decode_field(fields[2], trigger_id)) {
            return fail(ErrorCode::invalid_escape, "text",
                        "Invalid escaped schedule text.");
        }
        if (!parse_u32(fields[3], days) || days > 255 ||
            !parse_u32(fields[4], start) || start > 65535 ||
            !parse_u32(fields[5], end) || end > 65535 ||
            !parse_bool(fields[6], value.enabled)) {
            return fail(ErrorCode::invalid_field, "time_or_days",
                        "Invalid schedule field.");
        }
        value.id = std::move(id);
        value.trigger_id = std::move(trigger_id);
        value.days_mask = static_cast<std::uint8_t>(days);
        value.start_minute = static_cast<std::uint16_t>(start);
        value.end_minute = static_cast<std::uint16_t>(end);
        profile.schedules.push_back(std::move(value));
        return true;
    }

    return fail(ErrorCode::malformed_record, "tag",
                "Unknown record type.");
}

} // namespace

std::vector<Issue> validate(const Profile& profile) {
    std::vector<Issue> issues;
    if (profile.version != kFormatVersion) {
        issues.push_back(issue(ErrorCode::unsupported_version,
                               RecordKind::profile, 0, "version",
                               "Unsupported profile version."));
    }
    if (profile.macros.size() > kMaxMacros) {
        issues.push_back(issue(ErrorCode::limit_exceeded, RecordKind::macro,
                               kMaxMacros, "count",
                               "Profile exceeds the macro limit."));
    }
    if (profile.triggers.size() > kMaxTriggers) {
        issues.push_back(issue(ErrorCode::limit_exceeded, RecordKind::trigger,
                               kMaxTriggers, "count",
                               "Profile exceeds the trigger limit."));
    }
    if (profile.schedules.size() > kMaxSchedules) {
        issues.push_back(issue(ErrorCode::limit_exceeded,
                               RecordKind::schedule, kMaxSchedules, "count",
                               "Profile exceeds the schedule limit."));
    }

    std::unordered_set<std::string> macro_ids;
    const auto macro_count = std::min(profile.macros.size(), kMaxMacros);
    for (std::size_t i = 0; i < macro_count; ++i) {
        const auto& value = profile.macros[i];
        if (!valid_id(value.id)) {
            issues.push_back(issue(ErrorCode::invalid_identifier,
                                   RecordKind::macro, i, "id",
                                   "Macro ID is empty or invalid."));
        } else if (!macro_ids.insert(value.id).second) {
            issues.push_back(issue(ErrorCode::duplicate_id, RecordKind::macro,
                                   i, "id", "Duplicate macro ID."));
        }
        if (value.name.empty() || value.name.size() > 128) {
            issues.push_back(issue(ErrorCode::invalid_macro, RecordKind::macro,
                                   i, "name",
                                   "Macro name must contain 1 to 128 bytes."));
        }
        if (value.steps.empty()) {
            issues.push_back(issue(ErrorCode::invalid_macro, RecordKind::macro,
                                   i, "steps", "Macro has no steps."));
        }
        if (value.steps.size() > kMaxStepsPerMacro) {
            issues.push_back(issue(ErrorCode::limit_exceeded,
                                   RecordKind::macro, i, "steps",
                                   "Macro exceeds the step limit."));
        }
        const auto step_count =
            std::min(value.steps.size(), kMaxStepsPerMacro);
        for (std::size_t j = 0; j < step_count; ++j) {
            if (value.steps[j].empty() || value.steps[j].size() > 256) {
                issues.push_back(issue(ErrorCode::invalid_macro,
                                       RecordKind::macro, i, "step",
                                       "Macro step must contain 1 to 256 bytes."));
            }
        }
    }

    std::unordered_set<std::string> trigger_ids;
    std::unordered_map<std::string, bool> trigger_enabled;
    const auto trigger_count = std::min(profile.triggers.size(), kMaxTriggers);
    for (std::size_t i = 0; i < trigger_count; ++i) {
        const auto& value = profile.triggers[i];
        const bool id_ok = valid_id(value.id);
        if (!id_ok) {
            issues.push_back(issue(ErrorCode::invalid_identifier,
                                   RecordKind::trigger, i, "id",
                                   "Trigger ID is empty or invalid."));
        } else if (!trigger_ids.insert(value.id).second) {
            issues.push_back(issue(ErrorCode::duplicate_id,
                                   RecordKind::trigger, i, "id",
                                   "Duplicate trigger ID."));
        } else {
            trigger_enabled.emplace(value.id, value.enabled);
        }
        if (macro_ids.find(value.macro_id) == macro_ids.end()) {
            issues.push_back(issue(ErrorCode::missing_reference,
                                   RecordKind::trigger, i, "macro_id",
                                   "Trigger refers to a missing macro."));
        }

        switch (value.kind) {
        case TriggerKind::manual:
            if (!value.event.empty() || value.interval_ms != 0) {
                issues.push_back(issue(ErrorCode::invalid_trigger,
                                       RecordKind::trigger, i, "parameters",
                                       "Manual trigger has unexpected parameters."));
            }
            break;
        case TriggerKind::event:
            if (value.event.empty() || value.event.size() > 128 ||
                value.interval_ms != 0) {
                issues.push_back(issue(ErrorCode::invalid_trigger,
                                       RecordKind::trigger, i, "parameters",
                                       "Event trigger parameters are invalid."));
            }
            break;
        case TriggerKind::interval:
            if (!value.event.empty() || value.interval_ms == 0 ||
                value.interval_ms > 86400000U) {
                issues.push_back(issue(ErrorCode::invalid_trigger,
                                       RecordKind::trigger, i, "parameters",
                                       "Interval must be 1 to 86400000 ms."));
            }
            break;
        default:
            issues.push_back(issue(ErrorCode::invalid_trigger,
                                   RecordKind::trigger, i, "kind",
                                   "Unknown trigger kind."));
            break;
        }
    }

    std::array<std::array<bool, 1440>, 7> occupied{};
    std::unordered_set<std::string> schedule_ids;
    const auto schedule_count =
        std::min(profile.schedules.size(), kMaxSchedules);
    for (std::size_t i = 0; i < schedule_count; ++i) {
        const auto& value = profile.schedules[i];
        bool shape_ok = true;
        if (!valid_id(value.id)) {
            shape_ok = false;
            issues.push_back(issue(ErrorCode::invalid_identifier,
                                   RecordKind::schedule, i, "id",
                                   "Schedule ID is empty or invalid."));
        } else if (!schedule_ids.insert(value.id).second) {
            shape_ok = false;
            issues.push_back(issue(ErrorCode::duplicate_id,
                                   RecordKind::schedule, i, "id",
                                   "Duplicate schedule ID."));
        }
        const auto trigger = trigger_enabled.find(value.trigger_id);
        if (trigger == trigger_enabled.end()) {
            shape_ok = false;
            issues.push_back(issue(ErrorCode::missing_reference,
                                   RecordKind::schedule, i, "trigger_id",
                                   "Schedule refers to a missing trigger."));
        }
        if (value.days_mask == 0 || (value.days_mask & 0x80U) != 0) {
            shape_ok = false;
            issues.push_back(issue(ErrorCode::invalid_schedule,
                                   RecordKind::schedule, i, "days_mask",
                                   "Schedule must select one or more valid days."));
        }
        if (value.start_minute >= 1440 || value.end_minute >= 1440 ||
            value.start_minute == value.end_minute) {
            shape_ok = false;
            issues.push_back(issue(ErrorCode::invalid_schedule,
                                   RecordKind::schedule, i, "time",
                                   "Schedule times must differ and be within a day."));
        }

        if (!shape_ok || !value.enabled || trigger == trigger_enabled.end() ||
            !trigger->second) {
            continue;
        }

        const std::size_t duration =
            value.end_minute > value.start_minute
                ? value.end_minute - value.start_minute
                : 1440U - value.start_minute + value.end_minute;
        bool overlaps = false;
        for (std::size_t day = 0; day < 7; ++day) {
            if ((value.days_mask & (1U << day)) == 0) {
                continue;
            }
            for (std::size_t offset = 0; offset < duration; ++offset) {
                const std::size_t absolute = value.start_minute + offset;
                const std::size_t target_day = (day + absolute / 1440U) % 7U;
                const std::size_t minute = absolute % 1440U;
                if (occupied[target_day][minute]) {
                    overlaps = true;
                }
                occupied[target_day][minute] = true;
            }
        }
        if (overlaps) {
            issues.push_back(issue(ErrorCode::schedule_overlap,
                                   RecordKind::schedule, i, "time",
                                   "Enabled schedules for a trigger overlap."));
        }
    }
    return issues;
}

RecoveryAction recovery_policy(ErrorCode code) {
    switch (code) {
    case ErrorCode::invalid_profile:
    case ErrorCode::unsupported_version:
    case ErrorCode::truncated_input:
    case ErrorCode::limit_exceeded:
        return RecoveryAction::reject_profile;
    case ErrorCode::malformed_record:
    case ErrorCode::invalid_escape:
    case ErrorCode::invalid_field:
        return RecoveryAction::skip_record;
    default:
        return RecoveryAction::disable_record;
    }
}

EncodeResult encode(const Profile& profile) {
    EncodeResult result;
    result.issues = validate(profile);
    if (!result.issues.empty()) {
        return result;
    }

    if (!append_line(result.text, "LUMEN-MACRO-PROFILE|1")) {
        result.issues.push_back(issue(ErrorCode::limit_exceeded,
                                     RecordKind::profile, 0, "size",
                                     "Encoded profile exceeds the byte limit."));
        result.text.clear();
        return result;
    }

    for (const auto& value : profile.macros) {
        std::string line = "M|" + encode_field(value.id) + "|" +
                           encode_field(value.name) + "|" +
                           (value.enabled ? "1" : "0") + "|" +
                           std::to_string(value.steps.size());
        for (const auto& step : value.steps) {
            line += "|" + encode_field(step);
        }
        if (!append_line(result.text, line)) {
            result.issues.push_back(issue(ErrorCode::limit_exceeded,
                                         RecordKind::profile, 0, "size",
                                         "Encoded profile exceeds the byte limit."));
            result.text.clear();
            return result;
        }
    }

    for (const auto& value : profile.triggers) {
        const auto name = kind_name(value.kind);
        std::string line = "T|" + encode_field(value.id) + "|" +
                           encode_field(value.macro_id) + "|" +
                           std::string(name) + "|" + encode_field(value.event) +
                           "|" + std::to_string(value.interval_ms) + "|" +
                           (value.enabled ? "1" : "0");
        if (!append_line(result.text, line)) {
            result.issues.push_back(issue(ErrorCode::limit_exceeded,
                                         RecordKind::profile, 0, "size",
                                         "Encoded profile exceeds the byte limit."));
            result.text.clear();
            return result;
        }
    }

    for (const auto& value : profile.schedules) {
        std::string line = "S|" + encode_field(value.id) + "|" +
                           encode_field(value.trigger_id) + "|" +
                           std::to_string(value.days_mask) + "|" +
                           std::to_string(value.start_minute) + "|" +
                           std::to_string(value.end_minute) + "|" +
                           (value.enabled ? "1" : "0");
        if (!append_line(result.text, line)) {
            result.issues.push_back(issue(ErrorCode::limit_exceeded,
                                         RecordKind::profile, 0, "size",
                                         "Encoded profile exceeds the byte limit."));
            result.text.clear();
            return result;
        }
    }

    result.ok = true;
    return result;
}

DecodeResult decode(std::string_view text) {
    DecodeResult result;
    if (text.empty()) {
        result.issues.push_back(issue(ErrorCode::truncated_input,
                                     RecordKind::profile, 0, "header",
                                     "Profile input is empty."));
        return result;
    }
    if (text.size() > kMaxProfileBytes) {
        result.issues.push_back(issue(ErrorCode::limit_exceeded,
                                     RecordKind::profile, 0, "size",
                                     "Profile input exceeds the byte limit."));
        return result;
    }

    const auto header_end = text.find('\n');
    auto header = text.substr(
        0, header_end == std::string_view::npos ? text.size() : header_end);
    if (!header.empty() && header.back() == '\r') {
        header.remove_suffix(1);
    }
    const auto header_fields = split(header);
    std::uint32_t version = 0;
    if (header_fields.size() != 2 ||
        header_fields[0] != "LUMEN-MACRO-PROFILE" ||
        !parse_u32(header_fields[1], version)) {
        result.issues.push_back(issue(ErrorCode::invalid_profile,
                                     RecordKind::profile, 0, "header",
                                     "Invalid profile header."));
        return result;
    }
    if (version != kFormatVersion) {
        result.issues.push_back(issue(ErrorCode::unsupported_version,
                                     RecordKind::profile, 0, "version",
                                     "Unsupported profile version."));
        return result;
    }
    result.profile.version = static_cast<std::uint16_t>(version);

    if (header_end == std::string_view::npos) {
        result.ok = true;
        return result;
    }

    std::size_t position = header_end + 1;
    std::size_t line_number = 2;
    constexpr std::size_t max_records =
        kMaxMacros + kMaxTriggers + kMaxSchedules;
    while (position < text.size()) {
        const auto end = text.find('\n', position);
        auto line = text.substr(
            position, end == std::string_view::npos ? text.size() - position
                                                    : end - position);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        if (result.profile.macros.size() + result.profile.triggers.size() +
                result.profile.schedules.size() >= max_records) {
            result.issues.push_back(issue(ErrorCode::limit_exceeded,
                                         RecordKind::profile, line_number,
                                         "records",
                                         "Profile exceeds the record limit."));
            break;
        }
        Issue parse_issue;
        if (line.empty() ||
            !parse_record(line, result.profile, line_number, parse_issue)) {
            if (line.empty()) {
                parse_issue = issue(ErrorCode::malformed_record,
                                    RecordKind::profile, line_number, "record",
                                    "Empty profile record.");
            }
            result.issues.push_back(std::move(parse_issue));
        }
        if (end == std::string_view::npos) {
            break;
        }
        position = end + 1;
        ++line_number;
    }

    auto validation_issues = validate(result.profile);
    result.issues.insert(result.issues.end(),
                         std::make_move_iterator(validation_issues.begin()),
                         std::make_move_iterator(validation_issues.end()));
    result.ok = result.issues.empty();
    return result;
}

} // namespace lumen::macrobust
