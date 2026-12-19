#include "lumen/tcdata/tcdata.hpp"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <string>
#include <set>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

namespace lumen::tcdata {
namespace {

void set_error(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

void clear_error(std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
}

std::uint32_t nominal_fps(const EncodeProfile& profile) {
    return (profile.fps_num + profile.fps_den - 1U) / profile.fps_den;
}

bool parse_uint(std::string_view text, std::uint32_t& value) {
    if (text.empty()) {
        return false;
    }
    const char* first = text.data();
    const char* last = first + text.size();
    const auto result = std::from_chars(first, last, value);
    return result.ec == std::errc{} && result.ptr == last;
}

char fold_ascii(char value) {
    const auto byte = static_cast<unsigned char>(value);
    if (byte >= static_cast<unsigned char>('A') &&
        byte <= static_cast<unsigned char>('Z')) {
        return static_cast<char>(byte + ('a' - 'A'));
    }
    return value;
}

std::string fold_ascii(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (char character : value) {
        result.push_back(fold_ascii(character));
    }
    return result;
}

bool contains_folded(std::string_view text, std::string_view needle) {
    if (needle.empty()) {
        return true;
    }
    return fold_ascii(text).find(fold_ascii(needle)) != std::string::npos;
}

int compare_timecode(const Timecode& left, const Timecode& right) {
    const auto left_tuple =
        std::tie(left.hours, left.minutes, left.seconds, left.frames);
    const auto right_tuple =
        std::tie(right.hours, right.minutes, right.seconds, right.frames);
    if (left_tuple < right_tuple) {
        return -1;
    }
    if (right_tuple < left_tuple) {
        return 1;
    }
    return 0;
}

bool has_any_tag(const Cue& cue, const std::vector<std::string>& wanted) {
    if (wanted.empty()) {
        return true;
    }
    for (const auto& tag : cue.tags) {
        for (const auto& candidate : wanted) {
            if (fold_ascii(tag) == fold_ascii(candidate)) {
                return true;
            }
        }
    }
    return false;
}

bool cue_matches(const Cue& cue, const CueFilter& filter) {
    if (filter.favorites_only && !cue.favorite) return false;
    if (filter.locked_only && !cue.locked) return false;
    if (filter.enabled.has_value() && cue.enabled != *filter.enabled) {
        return false;
    }
    if (filter.from.has_value() &&
        compare_timecode(cue.timecode, *filter.from) < 0) {
        return false;
    }
    if (filter.through.has_value() &&
        compare_timecode(cue.timecode, *filter.through) > 0) {
        return false;
    }
    if (!has_any_tag(cue, filter.tags_any)) {
        return false;
    }
    if (!filter.text.empty()) {
        bool found = contains_folded(cue.id, filter.text) ||
                     contains_folded(cue.label, filter.text) ||
                     contains_folded(cue.note, filter.text);
        for (const auto& tag : cue.tags) {
            found = found || contains_folded(tag, filter.text);
        }
        if (!found) {
            return false;
        }
    }
    return true;
}

bool prepare_cue(Cue& cue, const EncodeProfile& profile,
                 std::string* error) {
    if (cue.id.empty()) {
        set_error(error, "cue id must not be empty");
        return false;
    }
    if (cue.label.empty()) {
        set_error(error, "cue label must not be empty");
        return false;
    }
    if (!valid_timecode(cue.timecode, profile, error)) {
        return false;
    }
    for (const auto& tag : cue.tags) {
        if (tag.empty()) {
            set_error(error, "cue tags must not be empty");
            return false;
        }
    }
    std::sort(cue.tags.begin(), cue.tags.end());
    cue.tags.erase(std::unique(cue.tags.begin(), cue.tags.end()),
                   cue.tags.end());
    clear_error(error);
    return true;
}

bool prepare_template(CueTemplate& tpl, const EncodeProfile& profile,
                      std::string* error) {
    if (tpl.id.empty() || tpl.name.empty() || tpl.label.empty()) {
        set_error(error, "template id, name and label must not be empty");
        return false;
    }
    if (!valid_timecode(tpl.timecode, profile, error)) return false;
    for (const auto& tag : tpl.tags) {
        if (tag.empty()) {
            set_error(error, "template tags must not be empty");
            return false;
        }
    }
    std::sort(tpl.tags.begin(), tpl.tags.end());
    tpl.tags.erase(std::unique(tpl.tags.begin(), tpl.tags.end()),
                   tpl.tags.end());
    clear_error(error);
    return true;
}

std::string csv_escape(std::string_view v) {
    std::string out = "\"";
    for (char c : v) { if (c == '"') out += "\"\""; else out.push_back(c); }
    out.push_back('"');
    return out;
}

void append_two_digits(std::string& output, std::uint32_t value) {
    output.push_back(static_cast<char>('0' + (value / 10U)));
    output.push_back(static_cast<char>('0' + (value % 10U)));
}

std::string escape_field(std::string_view field) {
    std::string result;
    for (char value : field) {
        switch (value) {
            case '\\':
                result += "\\\\";
                break;
            case '\t':
                result += "\\t";
                break;
            case '\n':
                result += "\\n";
                break;
            case '\r':
                result += "\\r";
                break;
            case '\0':
                result += "\\0";
                break;
            default:
                result.push_back(value);
                break;
        }
    }
    return result;
}

bool parse_fields(std::string_view line, std::vector<std::string>& fields,
                  std::string* error) {
    fields.clear();
    fields.emplace_back();
    for (std::size_t index = 0; index < line.size(); ++index) {
        const char value = line[index];
        if (value == '\t') {
            fields.emplace_back();
            continue;
        }
        if (value != '\\') {
            fields.back().push_back(value);
            continue;
        }
        if (++index >= line.size()) {
            set_error(error, "trailing escape in data row");
            return false;
        }
        switch (line[index]) {
            case '\\':
                fields.back().push_back('\\');
                break;
            case 't':
                fields.back().push_back('\t');
                break;
            case 'n':
                fields.back().push_back('\n');
                break;
            case 'r':
                fields.back().push_back('\r');
                break;
            case '0':
                fields.back().push_back('\0');
                break;
            default:
                set_error(error, "unknown escape in data row");
                return false;
        }
    }
    return true;
}

}  // namespace

std::string_view profile_preset_name(ProfilePreset preset) {
    switch (preset) {
        case ProfilePreset::Film24:
            return "film24";
        case ProfilePreset::Pal25:
            return "pal25";
        case ProfilePreset::Ntsc30:
            return "ntsc30";
        case ProfilePreset::Ntsc2997:
            return "ntsc2997";
        case ProfilePreset::Ntsc2997Drop:
            return "ntsc2997-drop";
        case ProfilePreset::Film60:
            return "film60";
    }
    return "ntsc30";
}

EncodeProfile profile_preset(ProfilePreset preset) {
    switch (preset) {
        case ProfilePreset::Film24:
            return {24, 1, false};
        case ProfilePreset::Pal25:
            return {25, 1, false};
        case ProfilePreset::Ntsc30:
            return {30, 1, false};
        case ProfilePreset::Ntsc2997:
            return {30000, 1001, false};
        case ProfilePreset::Ntsc2997Drop:
            return {30000, 1001, true};
        case ProfilePreset::Film60:
            return {60, 1, false};
    }
    return {30, 1, false};
}

bool profile_preset(std::string_view name, EncodeProfile& output) {
    constexpr ProfilePreset presets[] = {
        ProfilePreset::Film24,       ProfilePreset::Pal25,
        ProfilePreset::Ntsc30,       ProfilePreset::Ntsc2997,
        ProfilePreset::Ntsc2997Drop, ProfilePreset::Film60};
    for (const auto preset : presets) {
        if (name == profile_preset_name(preset)) {
            output = profile_preset(preset);
            return true;
        }
    }
    return false;
}

bool valid_profile(const EncodeProfile& profile, std::string* error) {
    if (profile.fps_num == 0 || profile.fps_den == 0) {
        set_error(error, "frame rate numerator and denominator must be positive");
        return false;
    }
    const auto numerator = static_cast<std::uint64_t>(profile.fps_num);
    const auto denominator = static_cast<std::uint64_t>(profile.fps_den);
    if (numerator < denominator || numerator > denominator * 100U) {
        set_error(error, "frame rate must be between 1 and 100 fps");
        return false;
    }
    if (profile.drop_frame &&
        !((profile.fps_num == 30000 && profile.fps_den == 1001) ||
          (profile.fps_num == 60000 && profile.fps_den == 1001))) {
        set_error(error, "drop-frame is supported only at 30000/1001 or 60000/1001");
        return false;
    }
    clear_error(error);
    return true;
}

std::string encode_profile(const EncodeProfile& profile, std::string* error) {
    if (!valid_profile(profile, error)) {
        return {};
    }
    return "TC1|" + std::to_string(profile.fps_num) + "|" +
           std::to_string(profile.fps_den) + "|" +
           (profile.drop_frame ? "1" : "0");
}

bool decode_profile(std::string_view encoded, EncodeProfile& output,
                    std::string* error) {
    constexpr std::string_view prefix = "TC1|";
    if (!encoded.starts_with(prefix)) {
        set_error(error, "unsupported profile encoding");
        return false;
    }
    encoded.remove_prefix(prefix.size());
    const auto first = encoded.find('|');
    const auto second =
        first == std::string_view::npos
            ? std::string_view::npos
            : encoded.find('|', first + 1);
    if (first == std::string_view::npos ||
        second == std::string_view::npos ||
        encoded.find('|', second + 1) != std::string_view::npos) {
        set_error(error, "malformed profile encoding");
        return false;
    }

    EncodeProfile parsed;
    if (!parse_uint(encoded.substr(0, first), parsed.fps_num) ||
        !parse_uint(encoded.substr(first + 1, second - first - 1),
                    parsed.fps_den)) {
        set_error(error, "malformed profile frame rate");
        return false;
    }
    const auto drop = encoded.substr(second + 1);
    if (drop != "0" && drop != "1") {
        set_error(error, "malformed drop-frame flag");
        return false;
    }
    parsed.drop_frame = drop == "1";
    if (!valid_profile(parsed, error)) {
        return false;
    }
    output = parsed;
    clear_error(error);
    return true;
}

bool valid_timecode(const Timecode& timecode, const EncodeProfile& profile,
                    std::string* error) {
    if (!valid_profile(profile, error)) {
        return false;
    }
    if (timecode.hours > 99 || timecode.minutes > 59 ||
        timecode.seconds > 59 || timecode.frames >= nominal_fps(profile)) {
        set_error(error, "timecode field is outside the profile range");
        return false;
    }
    if (profile.drop_frame && timecode.minutes % 10U != 0 &&
        timecode.seconds == 0 &&
        timecode.frames < (profile.fps_num == 30000 ? 2U : 4U)) {
        set_error(error, "timecode uses a frame number omitted by drop-frame");
        return false;
    }
    clear_error(error);
    return true;
}

bool encode_timecode(const Timecode& timecode, const EncodeProfile& profile,
                     std::string& output, std::string* error) {
    if (!valid_timecode(timecode, profile, error)) {
        return false;
    }
    output.clear();
    append_two_digits(output, timecode.hours);
    output.push_back(':');
    append_two_digits(output, timecode.minutes);
    output.push_back(':');
    append_two_digits(output, timecode.seconds);
    output.push_back(profile.drop_frame ? ';' : ':');
    append_two_digits(output, timecode.frames);
    clear_error(error);
    return true;
}

bool decode_timecode(std::string_view encoded, const EncodeProfile& profile,
                     Timecode& output, std::string* error) {
    if (!valid_profile(profile, error)) {
        return false;
    }
    const char frame_separator = profile.drop_frame ? ';' : ':';
    if (encoded.size() != 11 || encoded[2] != ':' || encoded[5] != ':' ||
        encoded[8] != frame_separator) {
        set_error(error, "timecode must use HH:MM:SS:FF or HH:MM:SS;FF");
        return false;
    }
    const auto two_digits = [encoded](std::size_t offset,
                                      std::uint32_t& value) {
        const char first = encoded[offset];
        const char second = encoded[offset + 1];
        if (first < '0' || first > '9' || second < '0' || second > '9') {
            return false;
        }
        value = static_cast<std::uint32_t>(first - '0') * 10U +
                static_cast<std::uint32_t>(second - '0');
        return true;
    };
    Timecode parsed;
    if (!two_digits(0, parsed.hours) || !two_digits(3, parsed.minutes) ||
        !two_digits(6, parsed.seconds) || !two_digits(9, parsed.frames)) {
        set_error(error, "timecode fields must contain two digits");
        return false;
    }
    if (!valid_timecode(parsed, profile, error)) {
        return false;
    }
    output = parsed;
    clear_error(error);
    return true;
}

std::string_view cue_template_name(CueTemplatePreset preset) {
    switch (preset) {
        case CueTemplatePreset::Opening:
            return "opening";
        case CueTemplatePreset::Intermission:
            return "intermission";
        case CueTemplatePreset::Finale:
            return "finale";
    }
    return "opening";
}

Cue cue_template(CueTemplatePreset preset, std::string id) {
    switch (preset) {
        case CueTemplatePreset::Opening:
            return {std::move(id), "Opening", {0, 0, 0, 0}, true,
                    {"opening", "template"}};
        case CueTemplatePreset::Intermission:
            return {std::move(id), "Intermission", {0, 30, 0, 0}, true,
                    {"intermission", "template"}};
        case CueTemplatePreset::Finale:
            return {std::move(id), "Finale", {1, 0, 0, 0}, true,
                    {"finale", "template"}};
    }
    return {std::move(id), "Opening", {0, 0, 0, 0}, true,
            {"opening", "template"}};
}

CueRegistry::CueRegistry(EncodeProfile profile) : profile_(profile) {
    if (!valid_profile(profile_)) {
        profile_ = {};
    }
}

const EncodeProfile& CueRegistry::profile() const noexcept {
    return profile_;
}

bool CueRegistry::set_profile(const EncodeProfile& profile,
                              std::string* error) {
    if (!valid_profile(profile, error)) {
        return false;
    }
    if (!(profile == profile_)) {
        for (const auto& [id, cue] : cues_) {
            static_cast<void>(id);
            if (cue.locked) {
                set_error(error, "locked cue blocks profile change (unlock first)");
                return false;
            }
        }
        for (const auto& [id, tpl] : templates_) {
            static_cast<void>(id);
            if (tpl.locked) {
                set_error(error, "locked template blocks profile change (unlock first)");
                return false;
            }
        }
    }
    for (const auto& [id, cue] : cues_) {
        static_cast<void>(id);
        if (!valid_timecode(cue.timecode, profile, error)) {
            return false;
        }
    }
    for (const auto& [id, tpl] : templates_) {
        static_cast<void>(id);
        if (!valid_timecode(tpl.timecode, profile, error)) return false;
    }
    profile_ = profile;
    clear_error(error);
    return true;
}

bool CueRegistry::add(Cue cue, std::string* error) {
    if (!prepare_cue(cue, profile_, error)) {
        return false;
    }
    if (cues_.find(cue.id) != cues_.end()) {
        set_error(error, "cue id already exists");
        return false;
    }
    order_.push_back(cue.id);
    cues_.emplace(cue.id, std::move(cue));
    clear_error(error);
    return true;
}

bool CueRegistry::upsert(Cue cue, std::string* error) {
    if (!prepare_cue(cue, profile_, error)) {
        return false;
    }
    const auto existing = cues_.find(cue.id);
    if (existing != cues_.end() && existing->second.locked) {
        set_error(error, "cue is locked (unlock first)");
        return false;
    }
    if (existing == cues_.end()) order_.push_back(cue.id);
    cues_.insert_or_assign(cue.id, std::move(cue));
    clear_error(error);
    return true;
}

bool CueRegistry::erase(std::string_view id) {
    const auto found = cues_.find(id);
    if (found == cues_.end() || found->second.locked) return false;
    cues_.erase(found);
    order_.erase(std::remove(order_.begin(), order_.end(),
                             std::string(id)), order_.end());
    return true;
}

const Cue* CueRegistry::find(std::string_view id) const noexcept {
    const auto found = cues_.find(id);
    return found == cues_.end() ? nullptr : &found->second;
}

std::size_t CueRegistry::size() const noexcept {
    return cues_.size();
}

std::vector<Cue> CueRegistry::query(const CueFilter& filter, SortField sort,
                                    SortDirection direction) const {
    std::vector<Cue> result;
    if (filter.from.has_value() && filter.through.has_value() &&
        compare_timecode(*filter.from, *filter.through) > 0) {
        return result;
    }
    if (sort == SortField::Registry) {
        for (const auto& id : registry_order()) {
            const Cue& cue = cues_.at(id);
            if (cue_matches(cue, filter)) result.push_back(cue);
        }
        if (direction == SortDirection::Descending)
            std::reverse(result.begin(), result.end());
        return result;
    }
    for (const auto& [id, cue] : cues_) {
        static_cast<void>(id);
        if (cue_matches(cue, filter)) {
            result.push_back(cue);
        }
    }
    std::unordered_map<std::string, std::size_t> order_index;
    for (std::size_t i = 0; i < order_.size(); ++i)
        order_index[order_[i]] = i;
    const auto comparator = [sort, direction, &order_index](
                                const Cue& left, const Cue& right) {
        int comparison = 0;
        switch (sort) {
            case SortField::Id:
                if (left.id < right.id) {
                    comparison = -1;
                } else if (right.id < left.id) {
                    comparison = 1;
                }
                break;
            case SortField::Label: {
                const auto left_label = fold_ascii(left.label);
                const auto right_label = fold_ascii(right.label);
                if (left_label < right_label) {
                    comparison = -1;
                } else if (right_label < left_label) {
                    comparison = 1;
                }
                break;
            }
            case SortField::Timecode:
                comparison = compare_timecode(left.timecode, right.timecode);
                break;
            case SortField::Registry: {
                const auto li = order_index.count(left.id)
                    ? order_index.at(left.id) : order_index.size();
                const auto ri = order_index.count(right.id)
                    ? order_index.at(right.id) : order_index.size();
                comparison = li < ri ? -1 : (ri < li ? 1 : 0);
                break;
            }
            case SortField::Favorite:
                comparison = (left.favorite == right.favorite)
                    ? compare_timecode(left.timecode, right.timecode)
                    : (left.favorite ? -1 : 1);
                break;
        }
        if (comparison == 0) {
            return left.id < right.id;
        }
        return direction == SortDirection::Ascending ? comparison < 0
                                                      : comparison > 0;
    };
    std::sort(result.begin(), result.end(), comparator);
    return result;
}

std::string CueRegistry::export_text() const {
    // Codec v2: meta (locked/favorite/note) + user templates +
    // registry order + safety row. v1 payloads still decode.
    std::string output = "LUMEN-TCDATA\t2\nP\t";
    output += encode_profile(profile_);
    output += "\nS\tnoDevice\t1\ttxOff\t1\n";
    const auto row = [&](char kind, const std::string& id,
                         const std::string& name, const std::string& label,
                         const Timecode& tc, bool enabled, bool locked,
                         bool favorite, const std::string& note,
                         const std::vector<std::string>& tags) {
        std::string encoded_tc;
        static_cast<void>(encode_timecode(tc, profile_, encoded_tc));
        output.push_back(kind);
        output.push_back('\t'); output += escape_field(id);
        if (kind == 'T') { output.push_back('\t'); output += escape_field(name); }
        output.push_back('\t'); output += escape_field(label);
        output.push_back('\t'); output += encoded_tc;
        output.push_back('\t'); output += enabled ? "1" : "0";
        output.push_back('\t'); output += locked ? "1" : "0";
        output.push_back('\t'); output += favorite ? "1" : "0";
        output.push_back('\t'); output += escape_field(note);
        output.push_back('\t'); output += std::to_string(tags.size());
        for (const auto& tag : tags) {
            output.push_back('\t'); output += escape_field(tag);
        }
        output.push_back('\n');
    };
    for (const auto& id : registry_order()) {
        const Cue& cue = cues_.at(id);
        row('C', cue.id, {}, cue.label, cue.timecode, cue.enabled,
            cue.locked, cue.favorite, cue.note, cue.tags);
    }
    for (const auto& [id, tpl] : templates_) {
        static_cast<void>(id);
        row('T', tpl.id, tpl.name, tpl.label, tpl.timecode, tpl.enabled,
            tpl.locked, tpl.favorite, tpl.note, tpl.tags);
    }
    output += "O";
    for (const auto& id : registry_order()) {
        output.push_back('\t'); output += escape_field(id);
    }
    output.push_back('\n');
    return output;
}

bool CueRegistry::import_text(std::string_view text, std::string* error) {
    std::vector<std::string> fields;
    const auto next_line = [&text](std::size_t& offset,
                                   std::string_view& line) {
        if (offset >= text.size()) return false;
        const auto newline = text.find('\n', offset);
        if (newline == std::string_view::npos) {
            line = text.substr(offset); offset = text.size();
        } else {
            line = text.substr(offset, newline - offset);
            offset = newline + 1;
        }
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        return true;
    };
    const auto flag = [](const std::string& v, bool& out) {
        if (v != "0" && v != "1") return false;
        out = v == "1"; return true;
    };

    std::size_t offset = 0;
    std::string_view line;
    if (!next_line(offset, line) || !parse_fields(line, fields, error) ||
        fields.size() != 2 || fields[0] != "LUMEN-TCDATA" ||
        (fields[1] != "1" && fields[1] != "2")) {
        if (error == nullptr || error->empty())
            set_error(error, "invalid timecode data header");
        return false;
    }
    const bool v2 = fields[1] == "2";
    if (!next_line(offset, line) || !parse_fields(line, fields, error) ||
        fields.size() != 2 || fields[0] != "P") {
        if (error == nullptr || error->empty())
            set_error(error, "missing profile row");
        return false;
    }
    EncodeProfile imported_profile;
    if (!decode_profile(fields[1], imported_profile, error)) return false;
    CueRegistry imported(imported_profile);
    if (v2) {
        if (!next_line(offset, line) || !parse_fields(line, fields, error) ||
            fields.size() != 5 || fields[0] != "S" ||
            fields[1] != "noDevice" || fields[2] != "1" ||
            fields[3] != "txOff" || fields[4] != "1") {
            set_error(error, "safety row must declare noDevice=1 txOff=1");
            return false;
        }
    }
    bool saw_order = false;
    while (next_line(offset, line)) {
        if (line.empty()) {
            set_error(error, "blank row in timecode data");
            return false;
        }
        if (!parse_fields(line, fields, error)) return false;
        if (fields.empty()) { set_error(error, "malformed row"); return false; }
        if (!v2) {
            if (fields.size() < 5 || fields[0] != "C") {
                set_error(error, "malformed cue row"); return false;
            }
            Cue cue; cue.id = fields[1]; cue.label = fields[2];
            if (!decode_timecode(fields[3], imported_profile,
                                 cue.timecode, error)) return false;
            if (!flag(fields[4], cue.enabled)) {
                set_error(error, "invalid cue enabled flag"); return false;
            }
            cue.tags.assign(fields.begin() + 5, fields.end());
            if (!imported.add(std::move(cue), error)) return false;
            continue;
        }
        if (fields[0] == "O") {
            if (saw_order) { set_error(error, "duplicate order row"); return false; }
            saw_order = true;
            std::vector<std::string> order(fields.begin() + 1, fields.end());
            std::set<std::string> seen(order.begin(), order.end());
            if (seen.size() != order.size() ||
                order.size() != imported.cues_.size()) {
                set_error(error, "order row is not a permutation of cues");
                return false;
            }
            for (const auto& id : order) {
                if (!imported.cues_.count(id)) {
                    set_error(error, "order row names an unknown cue");
                    return false;
                }
            }
            imported.order_ = std::move(order);
            continue;
        }
        if (saw_order) {
            set_error(error, "data row after order row"); return false;
        }
        const bool is_template = fields[0] == "T";
        if (!is_template && fields[0] != "C") {
            set_error(error, "unknown row (device/output rows refused)");
            return false;
        }
        const std::size_t base = is_template ? 10 : 9;
        if (fields.size() < base) {
            set_error(error, "malformed data row"); return false;
        }
        std::size_t i = 1;
        Cue cue; CueTemplate tpl;
        std::string& id = is_template ? tpl.id : cue.id;
        std::string& label = is_template ? tpl.label : cue.label;
        Timecode& tc = is_template ? tpl.timecode : cue.timecode;
        bool& enabled = is_template ? tpl.enabled : cue.enabled;
        bool& locked = is_template ? tpl.locked : cue.locked;
        bool& favorite = is_template ? tpl.favorite : cue.favorite;
        std::string& note = is_template ? tpl.note : cue.note;
        std::vector<std::string>& tags = is_template ? tpl.tags : cue.tags;
        id = fields[i++];
        if (is_template) tpl.name = fields[i++];
        label = fields[i++];
        if (!decode_timecode(fields[i++], imported_profile, tc, error))
            return false;
        if (!flag(fields[i++], enabled) || !flag(fields[i++], locked) ||
            !flag(fields[i++], favorite)) {
            set_error(error, "invalid meta flag"); return false;
        }
        note = fields[i++];
        std::uint32_t tag_count = 0;
        if (!parse_uint(fields[i++], tag_count) ||
            fields.size() != i + tag_count) {
            set_error(error, "tag count mismatch"); return false;
        }
        tags.assign(fields.begin() + static_cast<long>(i), fields.end());
        if (is_template && imported.find_template(id) != nullptr) {
            set_error(error, "duplicate template id"); return false;
        }
        const bool ok = is_template
            ? imported.upsert_template(std::move(tpl), error)
            : imported.add(std::move(cue), error);
        if (!ok) return false;
    }
    *this = std::move(imported);
    clear_error(error);
    return true;
}

// ---- depth (S23.91) -------------------------------------------------
const CueTemplate* CueRegistry::find_template(std::string_view id) const noexcept {
    const auto f = templates_.find(id);
    return f == templates_.end() ? nullptr : &f->second;
}
std::vector<CueTemplate> CueRegistry::templates() const {
    std::vector<CueTemplate> out;
    for (const auto& [id, tpl] : templates_) { static_cast<void>(id); out.push_back(tpl); }
    return out;
}
std::vector<std::string> CueRegistry::registry_order() const {
    std::vector<std::string> out;
    std::set<std::string> seen;
    for (const auto& id : order_)
        if (cues_.count(id) && seen.insert(id).second) out.push_back(id);
    for (const auto& [id, cue] : cues_) {
        static_cast<void>(cue);
        if (seen.insert(id).second) out.push_back(id);
    }
    return out;
}
namespace {
Cue* mutable_cue(std::map<std::string, Cue, std::less<>>& cues,
                 std::string_view id, bool allow_locked, std::string* error) {
    auto f = cues.find(id);
    if (f == cues.end()) { set_error(error, "cue not found"); return nullptr; }
    if (f->second.locked && !allow_locked) {
        set_error(error, "cue is locked (unlock first)"); return nullptr;
    }
    return &f->second;
}
bool shift_timecode(Timecode& tc, int seconds, const EncodeProfile& profile) {
    long long total = static_cast<long long>(tc.hours) * 3600 +
                      static_cast<long long>(tc.minutes) * 60 +
                      static_cast<long long>(tc.seconds) + seconds;
    if (total < 0 || total > 99LL * 3600 + 59 * 60 + 59) return false;
    Timecode next{static_cast<std::uint32_t>(total / 3600),
                  static_cast<std::uint32_t>((total / 60) % 60),
                  static_cast<std::uint32_t>(total % 60), tc.frames};
    if (!valid_timecode(next, profile)) {
        // Drop-frame omitted number: land on first kept frame.
        next.frames = profile.fps_num == 30000 ? 2U : 4U;
        if (!valid_timecode(next, profile)) return false;
    }
    tc = next; return true;
}
}  // namespace

bool CueRegistry::set_locked(std::string_view id, bool value, std::string* error) {
    Cue* cue = mutable_cue(cues_, id, true, error);
    if (!cue) return false;
    cue->locked = value; clear_error(error); return true;
}
bool CueRegistry::set_favorite(std::string_view id, bool value, std::string* error) {
    Cue* cue = mutable_cue(cues_, id, false, error);
    if (!cue) return false;
    cue->favorite = value; clear_error(error); return true;
}
bool CueRegistry::set_note(std::string_view id, std::string note, std::string* error) {
    Cue* cue = mutable_cue(cues_, id, false, error);
    if (!cue) return false;
    cue->note = std::move(note); clear_error(error); return true;
}
bool CueRegistry::set_tags(std::string_view id, std::vector<std::string> tags,
                           std::string* error) {
    Cue* cue = mutable_cue(cues_, id, false, error);
    if (!cue) return false;
    Cue candidate = *cue; candidate.tags = std::move(tags);
    if (!prepare_cue(candidate, profile_, error)) return false;
    cue->tags = candidate.tags; clear_error(error); return true;
}
bool CueRegistry::move_cue(std::string_view id, std::size_t new_index,
                           std::string* error) {
    if (!mutable_cue(cues_, id, false, error)) return false;
    auto order = registry_order();
    order.erase(std::remove(order.begin(), order.end(), std::string(id)),
                order.end());
    if (new_index > order.size()) new_index = order.size();
    order.insert(order.begin() + static_cast<long>(new_index), std::string(id));
    order_ = std::move(order); clear_error(error); return true;
}
bool CueRegistry::rename_cue(std::string_view id, std::string new_id,
                             std::string* error) {
    Cue* cue = mutable_cue(cues_, id, false, error);
    if (!cue) return false;
    if (new_id.empty()) { set_error(error, "cue id must not be empty"); return false; }
    if (new_id != id && cues_.count(new_id)) {
        set_error(error, "cue id already exists"); return false;
    }
    Cue moved = *cue; moved.id = new_id;
    cues_.erase(std::string(id));
    cues_.emplace(new_id, std::move(moved));
    for (auto& entry : order_) if (entry == id) entry = new_id;
    clear_error(error); return true;
}
bool CueRegistry::duplicate_cue(std::string_view id, std::string new_id,
                                std::string* error) {
    const Cue* cue = find(id);
    if (!cue) { set_error(error, "cue not found"); return false; }
    Cue copy = *cue; copy.id = std::move(new_id); copy.locked = false;
    return add(std::move(copy), error);
}
bool CueRegistry::upsert_template(CueTemplate tpl, std::string* error) {
    if (!prepare_template(tpl, profile_, error)) return false;
    const auto existing = templates_.find(tpl.id);
    if (existing != templates_.end() && existing->second.locked) {
        set_error(error, "template is locked (unlock first)"); return false;
    }
    templates_.insert_or_assign(tpl.id, std::move(tpl));
    clear_error(error); return true;
}
bool CueRegistry::erase_template(std::string_view id, std::string* error) {
    const auto f = templates_.find(id);
    if (f == templates_.end()) { set_error(error, "template not found"); return false; }
    if (f->second.locked) {
        set_error(error, "template is locked (unlock first)"); return false;
    }
    templates_.erase(f); clear_error(error); return true;
}
bool CueRegistry::rename_template(std::string_view id, std::string new_name,
                                  std::string* error) {
    auto f = templates_.find(id);
    if (f == templates_.end()) { set_error(error, "template not found"); return false; }
    if (f->second.locked) {
        set_error(error, "template is locked (unlock first)"); return false;
    }
    if (new_name.empty()) { set_error(error, "template name must not be empty"); return false; }
    f->second.name = std::move(new_name); clear_error(error); return true;
}
bool CueRegistry::add_template_from_cue(std::string template_id, std::string name,
                                        std::string_view cue_id, std::string* error) {
    const Cue* cue = find(cue_id);
    if (!cue) { set_error(error, "cue not found"); return false; }
    if (templates_.count(template_id)) {
        set_error(error, "template id already exists"); return false;
    }
    CueTemplate tpl{std::move(template_id), std::move(name), cue->label,
                    cue->timecode, cue->enabled, cue->tags,
                    false, cue->favorite, cue->note};
    return upsert_template(std::move(tpl), error);
}
bool CueRegistry::apply_user_template(std::string_view template_id,
                                      std::string cue_id, std::string* error) {
    const CueTemplate* tpl = find_template(template_id);
    if (!tpl) { set_error(error, "template not found"); return false; }
    Cue cue{std::move(cue_id), tpl->label, tpl->timecode, tpl->enabled,
            tpl->tags, false, tpl->favorite, tpl->note};
    return add(std::move(cue), error);
}
BatchResult CueRegistry::batch_cues(const std::vector<std::string>& ids,
                                    std::string_view op,
                                    std::string_view value_text,
                                    int value_int, std::string* error) {
    BatchResult result;
    const bool known = op == "delete" || op == "add-tag" ||
        op == "remove-tag" || op == "prefix-label" || op == "favorite" ||
        op == "lock" || op == "enable" || op == "disable" ||
        op == "shift-seconds";
    if (!known) { set_error(error, "unknown batch op"); return result; }
    if ((op == "add-tag" || op == "remove-tag" || op == "prefix-label") &&
        value_text.empty()) {
        set_error(error, "batch value must not be empty"); return result;
    }
    result.valid = true;
    std::set<std::string> seen;
    for (const auto& id : ids) {
        if (!seen.insert(id).second) { ++result.skipped; continue; }
        auto f = cues_.find(id);
        if (f == cues_.end()) { ++result.missing; continue; }
        Cue& cue = f->second;
        if (op == "lock") {
            const bool want = value_int != 0;
            if (cue.locked == want) ++result.skipped;
            else { cue.locked = want; ++result.changed; }
            continue;
        }
        if (cue.locked) { ++result.locked; continue; }
        bool changed = false;
        if (op == "delete") {
            cues_.erase(f);
            order_.erase(std::remove(order_.begin(), order_.end(), id),
                         order_.end());
            changed = true;
        } else if (op == "add-tag") {
            if (std::find(cue.tags.begin(), cue.tags.end(),
                          std::string(value_text)) == cue.tags.end()) {
                cue.tags.emplace_back(value_text);
                std::sort(cue.tags.begin(), cue.tags.end());
                changed = true;
            }
        } else if (op == "remove-tag") {
            const auto before = cue.tags.size();
            cue.tags.erase(std::remove(cue.tags.begin(), cue.tags.end(),
                                       std::string(value_text)),
                           cue.tags.end());
            changed = cue.tags.size() != before;
        } else if (op == "prefix-label") {
            cue.label = std::string(value_text) + cue.label; changed = true;
        } else if (op == "favorite") {
            changed = cue.favorite != (value_int != 0);
            cue.favorite = value_int != 0;
        } else if (op == "enable" || op == "disable") {
            changed = cue.enabled != (op == "enable");
            cue.enabled = op == "enable";
        } else if (op == "shift-seconds") {
            changed = value_int != 0 &&
                      shift_timecode(cue.timecode, value_int, profile_);
        }
        if (changed) ++result.changed; else ++result.skipped;
    }
    clear_error(error);
    return result;
}
TcStats CueRegistry::stats() const {
    TcStats out; out.cues = cues_.size(); out.templates = templates_.size();
    std::map<std::string, std::size_t> labels, timecodes;
    for (const auto& [id, cue] : cues_) {
        if (cue.enabled) ++out.enabled;
        if (cue.locked) ++out.locked;
        if (cue.favorite) ++out.favorites;
        if (cue.tags.empty())
            out.diagnostics.push_back("untagged cue: " + id);
        ++labels[fold_ascii(cue.label)];
        std::string tc; encode_timecode(cue.timecode, profile_, tc);
        ++timecodes[tc];
    }
    for (const auto& [label, n] : labels)
        if (n > 1) out.diagnostics.push_back(
            "duplicate label: " + label + " x" + std::to_string(n));
    for (const auto& [tc, n] : timecodes)
        if (n > 1) out.diagnostics.push_back(
            "duplicate timecode: " + tc + " x" + std::to_string(n));
    if (cues_.empty()) out.diagnostics.push_back("empty cue registry");
    out.issue_count = out.diagnostics.size();
    return out;
}
std::size_t CueRegistry::favorite_tag_hits(
        const std::vector<std::string>& tags) const {
    std::size_t hits = 0;
    for (const auto& [id, cue] : cues_) {
        static_cast<void>(id);
        if (cue.favorite && has_any_tag(cue, tags)) ++hits;
    }
    return hits;
}
std::optional<std::string> CueRegistry::report(int format,
                                               std::string* error) const {
    if (format < 0 || format > 2) {
        set_error(error, "report format must be 0 text, 1 csv, 2 markdown");
        return std::nullopt;
    }
    const auto st = stats();
    std::string prof = encode_profile(profile_);
    std::string out;
    if (format == 1) {
        out = "id,label,timecode,enabled,locked,favorite,tags,note\n";
        for (const auto& cue : query({}, SortField::Registry)) {
            std::string tc; encode_timecode(cue.timecode, profile_, tc);
            std::string tags;
            for (const auto& t : cue.tags) { if (!tags.empty()) tags += ";"; tags += t; }
            out += csv_escape(cue.id) + "," + csv_escape(cue.label) + "," +
                   tc + "," + (cue.enabled ? "1" : "0") + "," +
                   (cue.locked ? "1" : "0") + "," +
                   (cue.favorite ? "1" : "0") + "," + csv_escape(tags) +
                   "," + csv_escape(cue.note) + "\n";
        }
    } else if (format == 2) {
        out = "# Timecode cues (registry only, no device, TX OFF)\n\n";
        out += "Profile " + prof + " · cues " + std::to_string(st.cues) +
               " · enabled " + std::to_string(st.enabled) + "\n\n";
        out += "| TC | Id | Label | On | Tags |\n|---|---|---|---|---|\n";
        for (const auto& cue : query({}, SortField::Timecode)) {
            std::string tc; encode_timecode(cue.timecode, profile_, tc);
            std::string tags;
            for (const auto& t : cue.tags) { if (!tags.empty()) tags += ", "; tags += t; }
            out += "| " + tc + " | " + cue.id + " | " + cue.label +
                   " | " + (cue.enabled ? "yes" : "no") + " | " + tags + " |\n";
        }
    } else {
        out = "Timecode cues - registry only, no device read, no cue fired, TX OFF\n";
        out += "profile " + prof + " cues " + std::to_string(st.cues) +
               " enabled " + std::to_string(st.enabled) +
               " locked " + std::to_string(st.locked) +
               " favorites " + std::to_string(st.favorites) +
               " templates " + std::to_string(st.templates) + "\n";
        for (const auto& cue : query({}, SortField::Timecode)) {
            std::string tc; encode_timecode(cue.timecode, profile_, tc);
            out += tc + " " + cue.id + " " + cue.label +
                   (cue.enabled ? " [on]" : " [off]") +
                   (cue.locked ? " [locked]" : "") +
                   (cue.favorite ? " [favorite]" : "") + "\n";
        }
        for (const auto& d : st.diagnostics) out += "diagnostic: " + d + "\n";
    }
    clear_error(error);
    return out;
}
bool CueRegistry::import_policy(std::string_view text, ImportPolicy policy,
                                ImportResult* result, std::string* error) {
    ImportResult out;
    CueRegistry incoming;
    if (!incoming.import_text(text, error)) {
        if (result) *result = out;
        return false;
    }
    if (!(incoming.profile_ == profile_)) {
        set_error(error, "import profile mismatch (merge needs same profile)");
        if (result) *result = out;
        return false;
    }
    CueRegistry merged = *this;
    const auto unique_id = [](const std::string& base, auto exists) {
        std::string candidate = base + "-import";
        for (int n = 2; exists(candidate); ++n)
            candidate = base + "-import-" + std::to_string(n);
        return candidate;
    };
    for (const auto& id : incoming.registry_order()) {
        Cue cue = incoming.cues_.at(id);
        const auto existing = merged.cues_.find(id);
        if (existing == merged.cues_.end()) {
            merged.order_.push_back(id);
            merged.cues_.emplace(id, std::move(cue)); ++out.added;
        } else if (policy == ImportPolicy::Reject) {
            set_error(error, "import rejected: cue id already exists: " + id);
            if (result) *result = out;
            return false;
        } else if (policy == ImportPolicy::SkipExisting) {
            ++out.skipped;
        } else if (policy == ImportPolicy::ReplaceUnlocked) {
            if (existing->second.locked) ++out.skipped;
            else { existing->second = std::move(cue); ++out.replaced; }
        } else {
            cue.id = unique_id(id, [&](const std::string& c) {
                return merged.cues_.count(c) > 0; });
            merged.order_.push_back(cue.id);
            merged.cues_.emplace(cue.id, std::move(cue)); ++out.renamed;
        }
    }
    for (const auto& [id, tpl_in] : incoming.templates_) {
        CueTemplate tpl = tpl_in;
        const auto existing = merged.templates_.find(id);
        if (existing == merged.templates_.end()) {
            merged.templates_.emplace(id, std::move(tpl)); ++out.added;
        } else if (policy == ImportPolicy::Reject) {
            set_error(error, "import rejected: template id already exists: " + id);
            if (result) *result = out;
            return false;
        } else if (policy == ImportPolicy::SkipExisting) {
            ++out.skipped;
        } else if (policy == ImportPolicy::ReplaceUnlocked) {
            if (existing->second.locked) ++out.skipped;
            else { existing->second = std::move(tpl); ++out.replaced; }
        } else {
            tpl.id = unique_id(id, [&](const std::string& c) {
                return merged.templates_.count(c) > 0; });
            merged.templates_.emplace(tpl.id, std::move(tpl)); ++out.renamed;
        }
    }
    out.valid = true;
    *this = std::move(merged);
    if (result) *result = out;
    clear_error(error);
    return true;
}

// ---- AI hooks --------------------------------------------------------
std::string cue_signature(const Cue& cue) {
    return cue.id + "|" + fold_ascii(cue.label) + "|" +
           std::to_string(cue.timecode.hours) + ":" +
           std::to_string(cue.timecode.minutes) + ":" +
           std::to_string(cue.timecode.seconds) + ":" +
           std::to_string(cue.timecode.frames);
}
CueProposal propose_cue(const CueRegistry& registry,
                        const CueRequest& request,
                        const TeachFeedback& teach) {
    CueProposal out;
    const std::string purpose = fold_ascii(request.purpose);
    struct Base { const char* key; Timecode tc; const char* label; };
    const Base bases[] = {{"opening", {0,0,0,0}, "Opening"},
                          {"act", {0,20,0,0}, "Act cue"},
                          {"intermission", {0,30,0,0}, "Intermission"},
                          {"finale", {1,0,0,0}, "Finale"},
                          {"encore", {1,10,0,0}, "Encore"}};
    const Base* base = nullptr;
    for (const auto& b : bases)
        if (purpose.find(b.key) != std::string::npos) { base = &b; break; }
    Cue cue;
    cue.label = base ? base->label : "Custom cue";
    cue.timecode = base ? base->tc : Timecode{0, 5, 0, 2};
    cue.enabled = true;
    cue.favorite = request.favorite;
    cue.note = "AI proposal (registry only, no device)";
    cue.tags = request.tags;
    cue.tags.push_back(base ? base->key : "custom");
    cue.tags.push_back("ai-proposal");
    std::string slug;
    for (char c : purpose)
        slug.push_back((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')
                       ? c : '-');
    if (slug.empty()) slug = "custom";
    cue.id = "ai-" + slug;
    for (int n = 2; registry.find(cue.id); ++n)
        cue.id = "ai-" + slug + "-" + std::to_string(n);
    const auto slot_taken = [&](const Timecode& tc) {
        for (const auto& other : registry.query({}))
            if (other.timecode == tc) return true;
        return false;
    };
    int shifts = 0;
    while ((slot_taken(cue.timecode) ||
            std::find(teach.rejected_signatures.begin(),
                      teach.rejected_signatures.end(),
                      cue_signature(cue)) !=
                teach.rejected_signatures.end()) &&
           shifts < 120) {
        if (!shift_timecode(cue.timecode, 60, registry.profile())) break;
        ++shifts;
    }
    const std::size_t fav_hits = registry.favorite_tag_hits(request.tags);
    const int purpose_score = base ? 50 : 20;
    const int fav_score = static_cast<int>(std::min<std::size_t>(fav_hits, 3)) * 10;
    const int slot_score = shifts == 0 ? 20 : 10;
    out.score = purpose_score + fav_score + slot_score;
    std::string tc;
    encode_timecode(cue.timecode, registry.profile(), tc);
    out.rationale = std::string(base ? "purpose recognized" :
                                      "custom purpose") +
                    ", slot " + tc + (shifts ? " (shifted to a free slot)" : " free");
    out.explain = "inputs purpose=" + request.purpose +
        " tags=" + std::to_string(request.tags.size()) +
        " teach accepted=" + std::to_string(teach.accepted) +
        " rejected=" + std::to_string(teach.rejected) +
        " edited=" + std::to_string(teach.edited) +
        " score purpose=" + std::to_string(purpose_score) +
        " favorite-tags=" + std::to_string(fav_score) +
        " slot=" + std::to_string(slot_score) +
        "; registry data only, no device read, no cue fired, "
        "output blocked, TX OFF";
    out.cue = std::move(cue);
    out.valid = valid_timecode(out.cue.timecode, registry.profile());
    return out;
}
std::string preview_cue(const CueRegistry& registry, const Cue& cue) {
    std::string error;
    Cue candidate = cue;
    if (!prepare_cue(candidate, registry.profile(), &error))
        return "preview refused: " + error + "; output blocked, TX OFF";
    if (const Cue* existing = registry.find(cue.id)) {
        return std::string("preview refused: duplicate id") +
               (existing->locked ? " (locked)" : "") +
               "; output blocked, TX OFF";
    }
    std::string tc;
    encode_timecode(cue.timecode, registry.profile(), tc);
    std::string verdict = "preview ok: " + cue.id + " at " + tc;
    for (const auto& other : registry.query({}))
        if (other.timecode == cue.timecode)
            verdict += " (warning: same timecode as " + other.id + ")";
    verdict += "; registry data only, no device, output blocked, TX OFF";
    return verdict;
}


}  // namespace lumen::tcdata
