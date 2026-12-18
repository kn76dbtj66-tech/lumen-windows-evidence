#include "lumen/convplan/convplan.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>
#include <utility>

namespace lumen::convplan {
namespace {

std::string_view wire(Status value) {
    switch (value) {
    case Status::planned: return "planned";
    case Status::partial: return "partial";
    case Status::implemented: return "implemented";
    case Status::verified: return "verified";
    case Status::blocked: return "blocked";
    }
    return "planned";
}

std::string_view wire(Platform value) {
    switch (value) {
    case Platform::posix_target: return "linux";
    case Platform::windows_target: return "windows";
    case Platform::multi_target: return "multi";
    case Platform::docs: return "docs";
    }
    return "docs";
}

std::string_view wire(SortField value) {
    switch (value) {
    case SortField::id: return "id";
    case SortField::weight: return "weight";
    case SortField::status: return "status";
    case SortField::platform: return "platform";
    }
    return "id";
}

bool parse_status(std::string_view value, Status& result) {
    if (value == "planned") result = Status::planned;
    else if (value == "partial") result = Status::partial;
    else if (value == "implemented") result = Status::implemented;
    else if (value == "verified") result = Status::verified;
    else if (value == "blocked") result = Status::blocked;
    else return false;
    return true;
}

bool parse_platform(std::string_view value, Platform& result) {
    if (value == "linux") result = Platform::posix_target;
    else if (value == "windows") result = Platform::windows_target;
    else if (value == "multi") result = Platform::multi_target;
    else if (value == "docs") result = Platform::docs;
    else return false;
    return true;
}

bool parse_sort(std::string_view value, SortField& result) {
    if (value == "id") result = SortField::id;
    else if (value == "weight") result = SortField::weight;
    else if (value == "status") result = SortField::status;
    else if (value == "platform") result = SortField::platform;
    else return false;
    return true;
}

bool ai_complete(const AiHooks& hooks) {
    return hooks.read && hooks.suggest && hooks.preview && hooks.apply &&
           hooks.teach && hooks.explain;
}

bool perf_complete(const PerfBudget& budget) {
    return budget.numeric && budget.benchmark && budget.regression_gate;
}

std::string lowercase(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (const unsigned char character : value) {
        result.push_back(static_cast<char>(std::tolower(character)));
    }
    return result;
}

bool contains(std::string_view haystack, std::string_view needle) {
    return lowercase(haystack).find(needle) != std::string::npos;
}

bool matches(const LedgerRow& row, const Query& query) {
    if (query.status && row.status != *query.status) return false;
    if (query.platform && row.platform != *query.platform) return false;
    if (query.depth_complete &&
        row.depth_complete != *query.depth_complete) return false;
    if (query.ai_complete &&
        ai_complete(row.ai_hooks) != *query.ai_complete) return false;
    if (query.perf_complete &&
        perf_complete(row.perf_budget) != *query.perf_complete) return false;

    if (!query.text.empty()) {
        const std::string needle = lowercase(query.text);
        if (!contains(row.id, needle)) {
            const bool tag_match = std::any_of(
                row.tags.begin(), row.tags.end(),
                [&needle](const std::string& tag) {
                    return contains(tag, needle);
                });
            if (!tag_match) return false;
        }
    }
    return true;
}

int compare_rows(const LedgerRow& left, const LedgerRow& right,
                 SortField sort) {
    switch (sort) {
    case SortField::id:
        if (left.id < right.id) return -1;
        if (right.id < left.id) return 1;
        return 0;
    case SortField::weight:
        if (left.weight < right.weight) return -1;
        if (right.weight < left.weight) return 1;
        return 0;
    case SortField::status:
        if (wire(left.status) < wire(right.status)) return -1;
        if (wire(right.status) < wire(left.status)) return 1;
        return 0;
    case SortField::platform:
        if (wire(left.platform) < wire(right.platform)) return -1;
        if (wire(right.platform) < wire(left.platform)) return 1;
        return 0;
    }
    return 0;
}

void sort_unique(std::vector<std::string>& values) {
    std::sort(values.begin(), values.end());
    values.erase(std::unique(values.begin(), values.end()), values.end());
}

void append_json_string(std::string& output, std::string_view value) {
    static constexpr char hex[] = "0123456789abcdef";
    output.push_back('"');
    for (const unsigned char character : value) {
        switch (character) {
        case '"': output += "\\\""; break;
        case '\\': output += "\\\\"; break;
        case '\b': output += "\\b"; break;
        case '\f': output += "\\f"; break;
        case '\n': output += "\\n"; break;
        case '\r': output += "\\r"; break;
        case '\t': output += "\\t"; break;
        default:
            if (character < 0x20U) {
                output += "\\u00";
                output.push_back(hex[(character >> 4U) & 0x0fU]);
                output.push_back(hex[character & 0x0fU]);
            } else {
                output.push_back(static_cast<char>(character));
            }
        }
    }
    output.push_back('"');
}

void append_bool(std::string& output, bool value) {
    output += value ? "true" : "false";
}

void append_number(std::string& output, double value) {
    if (value == 0.0) {
        output.push_back('0');
        return;
    }
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    stream << std::setprecision(17) << value;
    output += stream.str();
}

void append_string_array(std::string& output,
                         const std::vector<std::string>& values) {
    output.push_back('[');
    for (std::size_t index = 0; index < values.size(); ++index) {
        if (index != 0U) output.push_back(',');
        append_json_string(output, values[index]);
    }
    output.push_back(']');
}

struct Json {
    enum class Kind { object, array, string, number, boolean, null_value };

    Kind kind = Kind::null_value;
    std::map<std::string, Json, std::less<>> object;
    std::vector<Json> array;
    std::string scalar;
    bool boolean = false;
};

class JsonParser {
public:
    explicit JsonParser(std::string_view input) : input_(input) {}

    std::optional<Json> parse() {
        auto result = value();
        whitespace();
        if (!result || position_ != input_.size()) return std::nullopt;
        return result;
    }

private:
    void whitespace() {
        while (position_ < input_.size() &&
               (input_[position_] == ' ' || input_[position_] == '\n' ||
                input_[position_] == '\r' || input_[position_] == '\t')) {
            ++position_;
        }
    }

    bool take(char expected) {
        whitespace();
        if (position_ >= input_.size() || input_[position_] != expected) {
            return false;
        }
        ++position_;
        return true;
    }

    bool literal(std::string_view expected) {
        if (input_.substr(position_, expected.size()) != expected) return false;
        position_ += expected.size();
        return true;
    }

    bool hex4(unsigned int& result) {
        if (position_ + 4U > input_.size()) return false;
        result = 0U;
        for (unsigned int index = 0; index < 4U; ++index) {
            const char character = input_[position_++];
            unsigned int digit = 0U;
            if (character >= '0' && character <= '9') {
                digit = static_cast<unsigned int>(character - '0');
            } else if (character >= 'a' && character <= 'f') {
                digit = static_cast<unsigned int>(character - 'a' + 10);
            } else if (character >= 'A' && character <= 'F') {
                digit = static_cast<unsigned int>(character - 'A' + 10);
            } else {
                return false;
            }
            result = (result << 4U) | digit;
        }
        return true;
    }

    static void append_utf8(std::string& output, unsigned int codepoint) {
        if (codepoint <= 0x7fU) {
            output.push_back(static_cast<char>(codepoint));
        } else if (codepoint <= 0x7ffU) {
            output.push_back(static_cast<char>(0xc0U | (codepoint >> 6U)));
            output.push_back(static_cast<char>(0x80U | (codepoint & 0x3fU)));
        } else if (codepoint <= 0xffffU) {
            output.push_back(static_cast<char>(0xe0U | (codepoint >> 12U)));
            output.push_back(static_cast<char>(
                0x80U | ((codepoint >> 6U) & 0x3fU)));
            output.push_back(static_cast<char>(0x80U | (codepoint & 0x3fU)));
        } else {
            output.push_back(static_cast<char>(0xf0U | (codepoint >> 18U)));
            output.push_back(static_cast<char>(
                0x80U | ((codepoint >> 12U) & 0x3fU)));
            output.push_back(static_cast<char>(
                0x80U | ((codepoint >> 6U) & 0x3fU)));
            output.push_back(static_cast<char>(0x80U | (codepoint & 0x3fU)));
        }
    }

    bool string_value(std::string& result) {
        if (position_ >= input_.size() || input_[position_] != '"') return false;
        ++position_;
        result.clear();
        while (position_ < input_.size()) {
            const unsigned char character =
                static_cast<unsigned char>(input_[position_++]);
            if (character == '"') return true;
            if (character < 0x20U) return false;
            if (character != '\\') {
                result.push_back(static_cast<char>(character));
                continue;
            }
            if (position_ >= input_.size()) return false;
            const char escaped = input_[position_++];
            switch (escaped) {
            case '"': result.push_back('"'); break;
            case '\\': result.push_back('\\'); break;
            case '/': result.push_back('/'); break;
            case 'b': result.push_back('\b'); break;
            case 'f': result.push_back('\f'); break;
            case 'n': result.push_back('\n'); break;
            case 'r': result.push_back('\r'); break;
            case 't': result.push_back('\t'); break;
            case 'u': {
                unsigned int codepoint = 0U;
                if (!hex4(codepoint)) return false;
                if (codepoint >= 0xd800U && codepoint <= 0xdbffU) {
                    if (position_ + 2U > input_.size() ||
                        input_[position_] != '\\' ||
                        input_[position_ + 1U] != 'u') {
                        return false;
                    }
                    position_ += 2U;
                    unsigned int low = 0U;
                    if (!hex4(low) || low < 0xdc00U || low > 0xdfffU) {
                        return false;
                    }
                    codepoint = 0x10000U + ((codepoint - 0xd800U) << 10U) +
                                (low - 0xdc00U);
                } else if (codepoint >= 0xdc00U && codepoint <= 0xdfffU) {
                    return false;
                }
                append_utf8(result, codepoint);
                break;
            }
            default: return false;
            }
        }
        return false;
    }

    bool number_value(Json& result) {
        const std::size_t start = position_;
        if (position_ < input_.size() && input_[position_] == '-') ++position_;
        if (position_ >= input_.size()) return false;
        if (input_[position_] == '0') {
            ++position_;
        } else {
            if (input_[position_] < '1' || input_[position_] > '9') return false;
            while (position_ < input_.size() && input_[position_] >= '0' &&
                   input_[position_] <= '9') {
                ++position_;
            }
        }
        if (position_ < input_.size() && input_[position_] == '.') {
            ++position_;
            const std::size_t fraction_start = position_;
            while (position_ < input_.size() && input_[position_] >= '0' &&
                   input_[position_] <= '9') {
                ++position_;
            }
            if (fraction_start == position_) return false;
        }
        if (position_ < input_.size() &&
            (input_[position_] == 'e' || input_[position_] == 'E')) {
            ++position_;
            if (position_ < input_.size() &&
                (input_[position_] == '+' || input_[position_] == '-')) {
                ++position_;
            }
            const std::size_t exponent_start = position_;
            while (position_ < input_.size() && input_[position_] >= '0' &&
                   input_[position_] <= '9') {
                ++position_;
            }
            if (exponent_start == position_) return false;
        }
        result.kind = Json::Kind::number;
        result.scalar = std::string(input_.substr(start, position_ - start));
        return true;
    }

    std::optional<Json> value() {
        whitespace();
        if (position_ >= input_.size()) return std::nullopt;
        if (input_[position_] == '{') return object_value();
        if (input_[position_] == '[') return array_value();
        if (input_[position_] == '"') {
            Json result;
            result.kind = Json::Kind::string;
            if (!string_value(result.scalar)) return std::nullopt;
            return result;
        }
        if (input_[position_] == '-' ||
            (input_[position_] >= '0' && input_[position_] <= '9')) {
            Json result;
            if (!number_value(result)) return std::nullopt;
            return result;
        }
        Json result;
        if (literal("true")) {
            result.kind = Json::Kind::boolean;
            result.boolean = true;
            return result;
        }
        if (literal("false")) {
            result.kind = Json::Kind::boolean;
            result.boolean = false;
            return result;
        }
        if (literal("null")) return result;
        return std::nullopt;
    }

    std::optional<Json> object_value() {
        if (!take('{')) return std::nullopt;
        Json result;
        result.kind = Json::Kind::object;
        if (take('}')) return result;
        while (true) {
            std::string key;
            if (!string_value(key) || !take(':')) return std::nullopt;
            auto item = value();
            if (!item ||
                !result.object.emplace(std::move(key), std::move(*item)).second) {
                return std::nullopt;
            }
            if (take('}')) return result;
            if (!take(',')) return std::nullopt;
        }
    }

    std::optional<Json> array_value() {
        if (!take('[')) return std::nullopt;
        Json result;
        result.kind = Json::Kind::array;
        if (take(']')) return result;
        while (true) {
            auto item = value();
            if (!item) return std::nullopt;
            result.array.push_back(std::move(*item));
            if (take(']')) return result;
            if (!take(',')) return std::nullopt;
        }
    }

    std::string_view input_;
    std::size_t position_ = 0U;
};

const Json* member(const Json& value, std::string_view key) {
    if (value.kind != Json::Kind::object) return nullptr;
    const auto found = value.object.find(key);
    return found == value.object.end() ? nullptr : &found->second;
}

bool read_string(const Json& value, std::string& result) {
    if (value.kind != Json::Kind::string) return false;
    result = value.scalar;
    return true;
}

bool read_bool(const Json& value, bool& result) {
    if (value.kind != Json::Kind::boolean) return false;
    result = value.boolean;
    return true;
}

bool read_number(const Json& value, double& result) {
    if (value.kind != Json::Kind::number) return false;
    char* end = nullptr;
    result = std::strtod(value.scalar.c_str(), &end);
    return end == value.scalar.c_str() + value.scalar.size() &&
           std::isfinite(result);
}

bool read_strings(const Json& value, std::vector<std::string>& result) {
    if (value.kind != Json::Kind::array) return false;
    result.clear();
    for (const Json& item : value.array) {
        std::string text;
        if (!read_string(item, text)) return false;
        result.push_back(std::move(text));
    }
    return true;
}

bool read_nullable_status(const Json& value, std::optional<Status>& result) {
    if (value.kind == Json::Kind::null_value) {
        result.reset();
        return true;
    }
    std::string text;
    Status parsed = Status::planned;
    if (!read_string(value, text) || !parse_status(text, parsed)) return false;
    result = parsed;
    return true;
}

bool read_nullable_platform(const Json& value,
                            std::optional<Platform>& result) {
    if (value.kind == Json::Kind::null_value) {
        result.reset();
        return true;
    }
    std::string text;
    Platform parsed = Platform::docs;
    if (!read_string(value, text) || !parse_platform(text, parsed)) return false;
    result = parsed;
    return true;
}

bool read_nullable_bool(const Json& value, std::optional<bool>& result) {
    if (value.kind == Json::Kind::null_value) {
        result.reset();
        return true;
    }
    bool parsed = false;
    if (!read_bool(value, parsed)) return false;
    result = parsed;
    return true;
}

bool read_hooks(const Json& value, AiHooks& result) {
    const Json* read = member(value, "read");
    const Json* suggest = member(value, "suggest");
    const Json* preview = member(value, "preview");
    const Json* apply = member(value, "apply");
    const Json* teach = member(value, "teach");
    const Json* explain = member(value, "explain");
    return read && suggest && preview && apply && teach && explain &&
           read_bool(*read, result.read) &&
           read_bool(*suggest, result.suggest) &&
           read_bool(*preview, result.preview) &&
           read_bool(*apply, result.apply) &&
           read_bool(*teach, result.teach) &&
           read_bool(*explain, result.explain);
}

bool read_budget(const Json& value, PerfBudget& result) {
    const Json* numeric = member(value, "numeric");
    const Json* benchmark = member(value, "benchmark");
    const Json* regression_gate = member(value, "regression_gate");
    return numeric && benchmark && regression_gate &&
           read_bool(*numeric, result.numeric) &&
           read_bool(*benchmark, result.benchmark) &&
           read_bool(*regression_gate, result.regression_gate);
}

bool read_query(const Json& value, Query& result) {
    const Json* text = member(value, "text");
    const Json* status = member(value, "status");
    const Json* platform = member(value, "platform");
    const Json* depth = member(value, "depth_complete");
    const Json* ai = member(value, "ai_complete");
    const Json* perf = member(value, "perf_complete");
    return text && status && platform && depth && ai && perf &&
           read_string(*text, result.text) &&
           read_nullable_status(*status, result.status) &&
           read_nullable_platform(*platform, result.platform) &&
           read_nullable_bool(*depth, result.depth_complete) &&
           read_nullable_bool(*ai, result.ai_complete) &&
           read_nullable_bool(*perf, result.perf_complete);
}

void append_query(std::string& output, const Query& query) {
    output += "{\"text\":";
    append_json_string(output, query.text);
    output += ",\"status\":";
    if (query.status) append_json_string(output, wire(*query.status));
    else output += "null";
    output += ",\"platform\":";
    if (query.platform) append_json_string(output, wire(*query.platform));
    else output += "null";
    output += ",\"depth_complete\":";
    if (query.depth_complete) append_bool(output, *query.depth_complete);
    else output += "null";
    output += ",\"ai_complete\":";
    if (query.ai_complete) append_bool(output, *query.ai_complete);
    else output += "null";
    output += ",\"perf_complete\":";
    if (query.perf_complete) append_bool(output, *query.perf_complete);
    else output += "null";
    output.push_back('}');
}

} // namespace

double row_points(const LedgerRow& row, Platform target) {
    double credit = 0.0;
    switch (row.status) {
    case Status::verified:
        credit = row.platform == target ? 1.0 : 0.5;
        break;
    case Status::implemented: credit = 0.5; break;
    case Status::partial: credit = 0.25; break;
    case Status::planned:
    case Status::blocked: credit = 0.0; break;
    }
    return row.weight * credit;
}

bool Registry::add_row(LedgerRow row_value) {
    if (row_value.id.empty() || !std::isfinite(row_value.weight) ||
        row_value.weight < 0.0) {
        return false;
    }
    sort_unique(row_value.tags);
    const std::string id = row_value.id;
    rows_.insert_or_assign(id, std::move(row_value));
    return true;
}

bool Registry::add_suite(SuiteResult suite) {
    if (suite.row_id.empty()) return false;
    sort_unique(suite.checks);
    SuiteKey key{suite.row_id, suite.platform};
    suites_.insert_or_assign(std::move(key), std::move(suite));
    return true;
}

bool Registry::add_preset(Preset preset) {
    if (preset.id.empty()) return false;
    const std::string id = preset.id;
    presets_.insert_or_assign(id, std::move(preset));
    return true;
}

bool Registry::add_template(SuiteTemplate suite_template) {
    if (suite_template.id.empty()) return false;
    sort_unique(suite_template.required_checks);
    const std::string id = suite_template.id;
    templates_.insert_or_assign(id, std::move(suite_template));
    return true;
}

bool Registry::erase_row(std::string_view id) {
    const std::string owned_id(id);
    const bool erased = rows_.erase(owned_id) != 0U;
    for (auto it = suites_.begin(); it != suites_.end();) {
        if (it->first.first == owned_id) it = suites_.erase(it);
        else ++it;
    }
    return erased;
}

std::optional<LedgerRow> Registry::row(std::string_view id) const {
    const auto found = rows_.find(id);
    if (found == rows_.end()) return std::nullopt;
    return found->second;
}

const std::map<std::string, LedgerRow, std::less<>>&
Registry::rows() const noexcept {
    return rows_;
}

std::vector<LedgerRow> Registry::search(const Query& query, SortField sort,
                                        bool descending) const {
    std::vector<LedgerRow> result;
    for (const auto& entry : rows_) {
        if (matches(entry.second, query)) result.push_back(entry.second);
    }
    std::sort(result.begin(), result.end(),
              [sort, descending](const LedgerRow& left,
                                 const LedgerRow& right) {
                  const int comparison = compare_rows(left, right, sort);
                  if (comparison != 0) {
                      return descending ? comparison > 0 : comparison < 0;
                  }
                  return left.id < right.id;
              });
    return result;
}

std::vector<LedgerRow> Registry::search_preset(
    std::string_view preset_id) const {
    const auto found = presets_.find(preset_id);
    if (found == presets_.end()) return {};
    return search(found->second.query, found->second.sort,
                  found->second.descending);
}

TemplateResult Registry::evaluate_template(std::string_view template_id,
                                           std::string_view row_id,
                                           Platform platform) const {
    const auto selected_template = templates_.find(template_id);
    if (selected_template == templates_.end()) return TemplateResult::missing;
    const SuiteKey key{std::string(row_id), platform};
    const auto suite = suites_.find(key);
    if (suite == suites_.end()) return TemplateResult::missing;
    if (!suite->second.passed) return TemplateResult::failed;
    for (const std::string& required :
         selected_template->second.required_checks) {
        if (!std::binary_search(suite->second.checks.begin(),
                                suite->second.checks.end(), required)) {
            return TemplateResult::failed;
        }
    }
    return TemplateResult::passed;
}

ConversionReport Registry::evaluate_windows_conversion() const {
    ConversionReport report;
    for (const auto& entry : rows_) {
        const LedgerRow& source = entry.second;
        Conversion conversion;
        conversion.row_id = source.id;
        conversion.status = source.status;
        conversion.platform = source.platform;
        conversion.points_before = row_points(source);
        conversion.points_after = conversion.points_before;

        const SuiteKey key{source.id, Platform::windows_target};
        const auto suite = suites_.find(key);
        const bool eligible_status = source.status != Status::planned &&
                                     source.status != Status::blocked;
        const bool ready = eligible_status && suite != suites_.end() &&
                           suite->second.passed && source.depth_complete &&
                           ai_complete(source.ai_hooks) &&
                           perf_complete(source.perf_budget);
        if (ready && (source.status != Status::verified ||
                      source.platform != Platform::windows_target)) {
            conversion.converted = true;
            conversion.status = Status::verified;
            conversion.platform = Platform::windows_target;
            LedgerRow converted = source;
            converted.status = conversion.status;
            converted.platform = conversion.platform;
            conversion.points_after = row_points(converted);
        }

        report.points_before += conversion.points_before;
        report.points_after += conversion.points_after;
        report.points_gained +=
            conversion.points_after - conversion.points_before;
        report.rows.push_back(std::move(conversion));
    }
    return report;
}

void Registry::merge(const Registry& other) {
    for (const auto& entry : other.rows_) add_row(entry.second);
    for (const auto& entry : other.suites_) add_suite(entry.second);
    for (const auto& entry : other.presets_) add_preset(entry.second);
    for (const auto& entry : other.templates_) add_template(entry.second);
}

std::string Registry::encode() const {
    std::string output = "{\"version\":1,\"rows\":[";
    bool first = true;
    for (const auto& entry : rows_) {
        if (!first) output.push_back(',');
        first = false;
        const LedgerRow& row_value = entry.second;
        output += "{\"id\":";
        append_json_string(output, row_value.id);
        output += ",\"weight\":";
        append_number(output, row_value.weight);
        output += ",\"status\":";
        append_json_string(output, wire(row_value.status));
        output += ",\"platform\":";
        append_json_string(output, wire(row_value.platform));
        output += ",\"depth_complete\":";
        append_bool(output, row_value.depth_complete);
        output += ",\"ai_hooks\":{\"read\":";
        append_bool(output, row_value.ai_hooks.read);
        output += ",\"suggest\":";
        append_bool(output, row_value.ai_hooks.suggest);
        output += ",\"preview\":";
        append_bool(output, row_value.ai_hooks.preview);
        output += ",\"apply\":";
        append_bool(output, row_value.ai_hooks.apply);
        output += ",\"teach\":";
        append_bool(output, row_value.ai_hooks.teach);
        output += ",\"explain\":";
        append_bool(output, row_value.ai_hooks.explain);
        output += "},\"perf_budget\":{\"numeric\":";
        append_bool(output, row_value.perf_budget.numeric);
        output += ",\"benchmark\":";
        append_bool(output, row_value.perf_budget.benchmark);
        output += ",\"regression_gate\":";
        append_bool(output, row_value.perf_budget.regression_gate);
        output += "},\"tags\":";
        std::vector<std::string> tags = row_value.tags;
        sort_unique(tags);
        append_string_array(output, tags);
        output.push_back('}');
    }

    output += "],\"suites\":[";
    first = true;
    for (const auto& entry : suites_) {
        if (!first) output.push_back(',');
        first = false;
        const SuiteResult& suite = entry.second;
        output += "{\"row_id\":";
        append_json_string(output, suite.row_id);
        output += ",\"platform\":";
        append_json_string(output, wire(suite.platform));
        output += ",\"passed\":";
        append_bool(output, suite.passed);
        output += ",\"checks\":";
        append_string_array(output, suite.checks);
        output.push_back('}');
    }

    output += "],\"presets\":[";
    first = true;
    for (const auto& entry : presets_) {
        if (!first) output.push_back(',');
        first = false;
        const Preset& preset = entry.second;
        output += "{\"id\":";
        append_json_string(output, preset.id);
        output += ",\"query\":";
        append_query(output, preset.query);
        output += ",\"sort\":";
        append_json_string(output, wire(preset.sort));
        output += ",\"descending\":";
        append_bool(output, preset.descending);
        output.push_back('}');
    }

    output += "],\"templates\":[";
    first = true;
    for (const auto& entry : templates_) {
        if (!first) output.push_back(',');
        first = false;
        const SuiteTemplate& suite_template = entry.second;
        output += "{\"id\":";
        append_json_string(output, suite_template.id);
        output += ",\"required_checks\":";
        append_string_array(output, suite_template.required_checks);
        output.push_back('}');
    }
    output += "]}";
    return output;
}

std::optional<Registry> Registry::decode(std::string_view input) {
    JsonParser parser(input);
    auto document = parser.parse();
    if (!document || document->kind != Json::Kind::object) return std::nullopt;

    const Json* version = member(*document, "version");
    const Json* rows = member(*document, "rows");
    const Json* suites = member(*document, "suites");
    const Json* presets = member(*document, "presets");
    const Json* templates = member(*document, "templates");
    if (!version || version->kind != Json::Kind::number ||
        version->scalar != "1" || !rows || rows->kind != Json::Kind::array ||
        !suites || suites->kind != Json::Kind::array ||
        !presets || presets->kind != Json::Kind::array ||
        !templates || templates->kind != Json::Kind::array) {
        return std::nullopt;
    }

    Registry result;
    for (const Json& item : rows->array) {
        const Json* id = member(item, "id");
        const Json* weight = member(item, "weight");
        const Json* status = member(item, "status");
        const Json* platform = member(item, "platform");
        const Json* depth = member(item, "depth_complete");
        const Json* hooks = member(item, "ai_hooks");
        const Json* budget = member(item, "perf_budget");
        const Json* tags = member(item, "tags");
        if (!id || !weight || !status || !platform || !depth || !hooks ||
            !budget || !tags) {
            return std::nullopt;
        }

        LedgerRow decoded;
        std::string status_text;
        std::string platform_text;
        if (!read_string(*id, decoded.id) ||
            !read_number(*weight, decoded.weight) ||
            !read_string(*status, status_text) ||
            !parse_status(status_text, decoded.status) ||
            !read_string(*platform, platform_text) ||
            !parse_platform(platform_text, decoded.platform) ||
            !read_bool(*depth, decoded.depth_complete) ||
            !read_hooks(*hooks, decoded.ai_hooks) ||
            !read_budget(*budget, decoded.perf_budget) ||
            !read_strings(*tags, decoded.tags) || !result.add_row(decoded)) {
            return std::nullopt;
        }
    }

    for (const Json& item : suites->array) {
        const Json* row_id = member(item, "row_id");
        const Json* platform = member(item, "platform");
        const Json* passed = member(item, "passed");
        const Json* checks = member(item, "checks");
        if (!row_id || !platform || !passed || !checks) return std::nullopt;

        SuiteResult decoded;
        std::string platform_text;
        if (!read_string(*row_id, decoded.row_id) ||
            !read_string(*platform, platform_text) ||
            !parse_platform(platform_text, decoded.platform) ||
            !read_bool(*passed, decoded.passed) ||
            !read_strings(*checks, decoded.checks) ||
            !result.add_suite(decoded)) {
            return std::nullopt;
        }
    }

    for (const Json& item : presets->array) {
        const Json* id = member(item, "id");
        const Json* query = member(item, "query");
        const Json* sort = member(item, "sort");
        const Json* descending = member(item, "descending");
        if (!id || !query || !sort || !descending) return std::nullopt;

        Preset decoded;
        std::string sort_text;
        if (!read_string(*id, decoded.id) ||
            !read_query(*query, decoded.query) ||
            !read_string(*sort, sort_text) ||
            !parse_sort(sort_text, decoded.sort) ||
            !read_bool(*descending, decoded.descending) ||
            !result.add_preset(decoded)) {
            return std::nullopt;
        }
    }

    for (const Json& item : templates->array) {
        const Json* id = member(item, "id");
        const Json* checks = member(item, "required_checks");
        if (!id || !checks) return std::nullopt;

        SuiteTemplate decoded;
        if (!read_string(*id, decoded.id) ||
            !read_strings(*checks, decoded.required_checks) ||
            !result.add_template(decoded)) {
            return std::nullopt;
        }
    }
    return result;
}

} // namespace lumen::convplan
