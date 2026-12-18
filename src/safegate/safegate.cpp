#include "lumen/safegate/safegate.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <limits>
#include <sstream>
#include <utility>

namespace lumen::safegate {
namespace {

void canonicalize_tags(std::vector<std::string>& tags) {
    tags.erase(std::remove(tags.begin(), tags.end(), std::string{}), tags.end());
    std::sort(tags.begin(), tags.end());
    tags.erase(std::unique(tags.begin(), tags.end()), tags.end());
}

bool has_text(std::string_view text) {
    return std::any_of(text.begin(), text.end(), [](unsigned char ch) {
        return std::isspace(ch) == 0;
    });
}

std::string lowercase(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (const unsigned char ch : text) {
        result.push_back(static_cast<char>(std::tolower(ch)));
    }
    return result;
}

bool contains_case_insensitive(std::string_view text, std::string_view needle) {
    return lowercase(text).find(lowercase(needle)) != std::string::npos;
}

bool unreserved(unsigned char ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
           (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' ||
           ch == '.' || ch == '~';
}

std::string escape(std::string_view text) {
    static constexpr char digits[] = "0123456789ABCDEF";
    std::string result;
    for (const unsigned char ch : text) {
        if (unreserved(ch)) {
            result.push_back(static_cast<char>(ch));
        } else {
            result.push_back('%');
            result.push_back(digits[ch >> 4U]);
            result.push_back(digits[ch & 0x0FU]);
        }
    }
    return result;
}

int hex_value(char ch) {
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

std::optional<std::string> unescape(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '%') {
            result.push_back(text[i]);
            continue;
        }
        if (i + 2 >= text.size()) {
            return std::nullopt;
        }
        const int high = hex_value(text[i + 1]);
        const int low = hex_value(text[i + 2]);
        if (high < 0 || low < 0) {
            return std::nullopt;
        }
        result.push_back(static_cast<char>((high << 4) | low));
        i += 2;
    }
    return result;
}

std::vector<std::string_view> split(std::string_view text, char delimiter) {
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    while (true) {
        const std::size_t end = text.find(delimiter, start);
        if (end == std::string_view::npos) {
            parts.push_back(text.substr(start));
            break;
        }
        parts.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    return parts;
}

std::optional<bool> parse_bool(std::string_view text) {
    if (text == "0") {
        return false;
    }
    if (text == "1") {
        return true;
    }
    return std::nullopt;
}

std::optional<double> parse_double(std::string_view text) {
    if (text.empty()) {
        return std::nullopt;
    }
    const std::string input(text);
    const char* const start = input.c_str();
    char* end = nullptr;
    const double value = std::strtod(start, &end);
    if (end == start || end != start + input.size()) {
        return std::nullopt;
    }
    return value;
}

std::string format_double(double value) {
    std::ostringstream stream;
    stream << std::setprecision(std::numeric_limits<double>::max_digits10) << value;
    return stream.str();
}

bool known_evidence_key(std::string_view key) {
    return key == "output_enable" || key == "grand_master" ||
           key == "blackout" || key == "watchdog" ||
           key == "fail_safe_on_disconnect" || key == "laser_interlock";
}

int compare_double(double left, double right) {
    const bool left_nan = std::isnan(left);
    const bool right_nan = std::isnan(right);
    if (left_nan || right_nan) {
        if (left_nan && right_nan) {
            return 0;
        }
        return left_nan ? 1 : -1;
    }
    if (left < right) {
        return -1;
    }
    if (left > right) {
        return 1;
    }
    return 0;
}

} // namespace

SafetyGate::SafetyGate(Mode mode) : mode_(mode) {}

Mode SafetyGate::mode() const noexcept {
    return mode_;
}

void SafetyGate::set_mode(Mode mode) noexcept {
    mode_ = mode;
    if (mode_ == Mode::demo) {
        explicitly_enabled_.clear();
        for (auto& item : records_) {
            item.second.output_enabled = false;
        }
    }
}

bool SafetyGate::register_adapter(const SafetyRecord& record) {
    if (record.id.empty() || record.adapter.empty() || records_.find(record.id) != records_.end()) {
        return false;
    }
    SafetyRecord copy = record;
    copy.output_enabled = false;
    canonicalize_tags(copy.tags);
    records_.emplace(copy.id, std::move(copy));
    return true;
}

bool SafetyGate::upsert_adapter(const SafetyRecord& record) {
    if (record.id.empty() || record.adapter.empty()) {
        return false;
    }
    SafetyRecord copy = record;
    copy.output_enabled = false;
    canonicalize_tags(copy.tags);
    records_.insert_or_assign(copy.id, std::move(copy));
    explicitly_enabled_.erase(record.id);
    return true;
}

bool SafetyGate::merge_adapter(const SafetyRecord& record) {
    if (record.id.empty() || record.adapter.empty()) {
        return false;
    }
    const auto it = records_.find(record.id);
    if (it == records_.end()) {
        return register_adapter(record);
    }

    SafetyRecord merged = it->second;
    merged.adapter = record.adapter;
    merged.grand_master = record.grand_master;
    merged.blackout = record.blackout;
    merged.watchdog = record.watchdog;
    merged.fail_safe_on_disconnect = record.fail_safe_on_disconnect;
    merged.laser_interlock = record.laser_interlock;
    merged.tags.insert(merged.tags.end(), record.tags.begin(), record.tags.end());
    canonicalize_tags(merged.tags);
    for (const auto& evidence : record.evidence) {
        if (has_text(evidence.second)) {
            merged.evidence.insert_or_assign(evidence.first, evidence.second);
        }
    }
    merged.output_enabled = false;
    it->second = std::move(merged);
    explicitly_enabled_.erase(record.id);
    return true;
}

bool SafetyGate::erase_adapter(std::string_view id) {
    const auto it = records_.find(id);
    if (it == records_.end()) {
        return false;
    }
    explicitly_enabled_.erase(std::string(id));
    records_.erase(it);
    return true;
}

const SafetyRecord* SafetyGate::find(std::string_view id) const noexcept {
    const auto it = records_.find(id);
    return it == records_.end() ? nullptr : &it->second;
}

std::vector<SafetyRecord> SafetyGate::list() const {
    std::vector<SafetyRecord> result;
    result.reserve(records_.size());
    for (const auto& item : records_) {
        result.push_back(item.second);
    }
    return result;
}

bool SafetyGate::enable_output(std::string_view id, bool enabled) {
    const auto it = records_.find(id);
    if (it == records_.end()) {
        return false;
    }
    if (enabled && mode_ != Mode::physical) {
        return false;
    }
    it->second.output_enabled = enabled;
    if (enabled) {
        explicitly_enabled_.insert(it->first);
    } else {
        explicitly_enabled_.erase(it->first);
    }
    return true;
}

bool SafetyGate::set_evidence(std::string_view id, std::string_view criterion,
                              std::string_view evidence) {
    if (!known_evidence_key(criterion)) {
        return false;
    }
    const auto it = records_.find(id);
    if (it == records_.end()) {
        return false;
    }
    it->second.evidence[std::string(criterion)] = std::string(evidence);
    it->second.output_enabled = false;
    explicitly_enabled_.erase(it->first);
    return true;
}

Evaluation SafetyGate::evaluate(std::string_view id) const {
    Evaluation result;
    const auto it = records_.find(id);
    if (it == records_.end()) {
        result.failures.push_back("adapter_not_found");
        return result;
    }

    const SafetyRecord& record = it->second;
    if (mode_ == Mode::demo) {
        result.failures.push_back("demo_mode");
    }
    if (!record.output_enabled) {
        result.failures.push_back("output_disabled");
    }
    if (explicitly_enabled_.find(id) == explicitly_enabled_.end()) {
        result.failures.push_back("explicit_enable_required");
    }
    if (!std::isfinite(record.grand_master) || record.grand_master < 0.0 ||
        record.grand_master > 1.0) {
        result.failures.push_back("grand_master_out_of_range");
    }
    if (record.blackout) {
        result.failures.push_back("blackout_active");
    }
    if (!record.watchdog) {
        result.failures.push_back("watchdog_inactive");
    }
    if (!record.fail_safe_on_disconnect) {
        result.failures.push_back("disconnect_fail_safe_inactive");
    }
    if (!record.laser_interlock) {
        result.failures.push_back("laser_interlock_inactive");
    }

    static constexpr std::string_view criteria[] = {
        "output_enable", "grand_master", "blackout",
        "watchdog", "fail_safe_on_disconnect", "laser_interlock"
    };
    for (const std::string_view criterion : criteria) {
        const auto evidence = record.evidence.find(criterion);
        if (evidence == record.evidence.end() || !has_text(evidence->second)) {
            result.failures.push_back("missing_evidence:" + std::string(criterion));
        }
    }
    result.allowed = result.failures.empty();
    return result;
}

std::vector<std::string> SafetyGate::preset_names() {
    return {"locked", "ready"};
}

bool SafetyGate::apply_preset(std::string_view id, std::string_view name) {
    const auto it = records_.find(id);
    if (it == records_.end() || (name != "locked" && name != "ready")) {
        return false;
    }

    SafetyRecord& record = it->second;
    record.output_enabled = false;
    record.evidence.clear();
    if (name == "locked") {
        record.grand_master = 0.0;
        record.blackout = true;
        record.watchdog = true;
        record.fail_safe_on_disconnect = true;
        record.laser_interlock = false;
    } else {
        record.grand_master = 0.5;
        record.blackout = false;
        record.watchdog = true;
        record.fail_safe_on_disconnect = true;
        record.laser_interlock = true;
    }
    explicitly_enabled_.erase(it->first);
    return true;
}

bool SafetyGate::apply_template(std::string_view id, std::string_view name) {
    return apply_preset(id, name);
}

std::string SafetyGate::encode(const SafetyRecord& record) {
    std::vector<std::string> tags = record.tags;
    canonicalize_tags(tags);

    std::ostringstream stream;
    stream << "SG1"
           << "\tid=" << escape(record.id)
           << "\tadapter=" << escape(record.adapter)
           << "\toutput_enabled=" << (record.output_enabled ? '1' : '0')
           << "\tgrand_master=" << format_double(record.grand_master)
           << "\tblackout=" << (record.blackout ? '1' : '0')
           << "\twatchdog=" << (record.watchdog ? '1' : '0')
           << "\tfail_safe_on_disconnect="
           << (record.fail_safe_on_disconnect ? '1' : '0')
           << "\tlaser_interlock=" << (record.laser_interlock ? '1' : '0')
           << "\ttags=";
    for (std::size_t i = 0; i < tags.size(); ++i) {
        if (i != 0) {
            stream << ',';
        }
        stream << escape(tags[i]);
    }
    stream << "\tevidence=";
    bool first = true;
    for (const auto& item : record.evidence) {
        if (!first) {
            stream << ',';
        }
        first = false;
        stream << escape(item.first) << ':' << escape(item.second);
    }
    return stream.str();
}

std::optional<SafetyRecord> SafetyGate::decode(std::string_view encoded,
                                                std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    const auto fail = [error](const char* message) -> std::optional<SafetyRecord> {
        if (error != nullptr) {
            *error = message;
        }
        return std::nullopt;
    };

    const std::vector<std::string_view> parts = split(encoded, '\t');
    if (parts.size() != 11 || parts.front() != "SG1") {
        return fail("invalid_record_shape");
    }

    std::map<std::string, std::string_view, std::less<>> fields;
    for (std::size_t i = 1; i < parts.size(); ++i) {
        const std::size_t equal = parts[i].find('=');
        if (equal == std::string_view::npos ||
            !fields.emplace(std::string(parts[i].substr(0, equal)),
                            parts[i].substr(equal + 1)).second) {
            return fail("invalid_or_duplicate_field");
        }
    }
    static constexpr std::string_view required[] = {
        "id", "adapter", "output_enabled", "grand_master", "blackout",
        "watchdog", "fail_safe_on_disconnect", "laser_interlock", "tags",
        "evidence"
    };
    if (fields.size() != 10) {
        return fail("unknown_field");
    }
    for (const std::string_view key : required) {
        if (fields.find(key) == fields.end()) {
            return fail("missing_field");
        }
    }

    const auto id = unescape(fields.at("id"));
    const auto adapter = unescape(fields.at("adapter"));
    if (!id || !adapter || id->empty() || adapter->empty()) {
        return fail("invalid_identity");
    }
    const auto output_enabled = parse_bool(fields.at("output_enabled"));
    const auto blackout = parse_bool(fields.at("blackout"));
    const auto watchdog = parse_bool(fields.at("watchdog"));
    const auto disconnect = parse_bool(fields.at("fail_safe_on_disconnect"));
    const auto laser = parse_bool(fields.at("laser_interlock"));
    const auto grand_master = parse_double(fields.at("grand_master"));
    if (!output_enabled || !blackout || !watchdog || !disconnect || !laser ||
        !grand_master) {
        return fail("invalid_value");
    }

    SafetyRecord record;
    record.id = *id;
    record.adapter = *adapter;
    record.output_enabled = *output_enabled;
    record.grand_master = *grand_master;
    record.blackout = *blackout;
    record.watchdog = *watchdog;
    record.fail_safe_on_disconnect = *disconnect;
    record.laser_interlock = *laser;

    const std::string_view raw_tags = fields.at("tags");
    if (!raw_tags.empty()) {
        for (const std::string_view part : split(raw_tags, ',')) {
            const auto tag = unescape(part);
            if (!tag) {
                return fail("invalid_tag_escape");
            }
            record.tags.push_back(*tag);
        }
    }
    canonicalize_tags(record.tags);

    const std::string_view raw_evidence = fields.at("evidence");
    if (!raw_evidence.empty()) {
        for (const std::string_view part : split(raw_evidence, ',')) {
            const std::size_t colon = part.find(':');
            if (colon == std::string_view::npos) {
                return fail("invalid_evidence_entry");
            }
            const auto key = unescape(part.substr(0, colon));
            const auto value = unescape(part.substr(colon + 1));
            if (!key || !value ||
                !record.evidence.emplace(*key, *value).second) {
                return fail("invalid_or_duplicate_evidence");
            }
        }
    }
    return record;
}

std::string SafetyGate::export_all() const {
    std::string result;
    for (const auto& item : records_) {
        if (!result.empty()) {
            result.push_back('\n');
        }
        result += encode(item.second);
    }
    return result;
}

bool SafetyGate::import_all(std::string_view encoded,
                            std::vector<std::string>* errors) {
    if (errors != nullptr) {
        errors->clear();
    }
    bool success = true;
    std::size_t line_number = 1;
    std::size_t start = 0;
    while (start < encoded.size()) {
        const std::size_t end = encoded.find('\n', start);
        std::string_view line = encoded.substr(
            start, end == std::string_view::npos ? encoded.size() - start : end - start);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        if (!line.empty()) {
            std::string error;
            const auto record = decode(line, &error);
            if (!record || !merge_adapter(*record)) {
                success = false;
                if (errors != nullptr) {
                    errors->push_back("line " + std::to_string(line_number) + ": " +
                                      (error.empty() ? "merge_failed" : error));
                }
            }
        }
        if (end == std::string_view::npos) {
            break;
        }
        start = end + 1;
        ++line_number;
    }
    return success;
}

std::vector<SafetyRecord> SafetyGate::search(const SearchOptions& options) const {
    std::vector<SafetyRecord> result;
    for (const auto& item : records_) {
        const SafetyRecord& record = item.second;
        if (options.adapter_filter && record.adapter != *options.adapter_filter) {
            continue;
        }
        if (options.output_enabled.has_value() &&
            record.output_enabled != *options.output_enabled) {
            continue;
        }
        if (options.blackout.has_value() && record.blackout != *options.blackout) {
            continue;
        }
        if (!options.text.empty()) {
            bool matches = contains_case_insensitive(record.id, options.text) ||
                           contains_case_insensitive(record.adapter, options.text);
            for (const std::string& tag : record.tags) {
                matches = matches || contains_case_insensitive(tag, options.text);
            }
            if (!matches) {
                continue;
            }
        }
        result.push_back(record);
    }

    const auto compare = [&options](const SafetyRecord& left,
                                    const SafetyRecord& right) {
        int order = 0;
        switch (options.sort_by) {
        case SortField::id:
            order = left.id < right.id ? -1 : (left.id > right.id ? 1 : 0);
            break;
        case SortField::adapter:
            order = left.adapter < right.adapter ? -1 :
                    (left.adapter > right.adapter ? 1 : 0);
            break;
        case SortField::grand_master:
            order = compare_double(left.grand_master, right.grand_master);
            break;
        case SortField::output_enabled:
            order = left.output_enabled == right.output_enabled ? 0 :
                    (left.output_enabled ? 1 : -1);
            break;
        }
        if (order != 0) {
            return options.descending ? order > 0 : order < 0;
        }
        return left.id < right.id;
    };
    std::sort(result.begin(), result.end(), compare);
    return result;
}

} // namespace lumen::safegate
