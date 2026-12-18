#include "lumen/relgate/relgate.hpp"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <string>
#include <system_error>
#include <utility>

namespace lumen::relgate {
namespace {

constexpr std::string_view kHeader = "LUMEN-RELGATE/1";

std::optional<std::size_t> criterion_position(Criterion criterion) noexcept {
    const auto& required = required_criteria();
    for (std::size_t i = 0; i < required.size(); ++i) {
        if (required[i] == criterion) {
            return i;
        }
    }
    return std::nullopt;
}

bool empty_evidence(std::string_view evidence) {
    for (const char ch : evidence) {
        if (ch != ' ' && ch != '\t' && ch != '\n' && ch != '\r' &&
            ch != '\f' && ch != '\v') {
            return false;
        }
    }
    return true;
}

char ascii_lower(char ch) {
    if (ch >= 'A' && ch <= 'Z') {
        return static_cast<char>(ch - 'A' + 'a');
    }
    return ch;
}

std::string lower_ascii(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (const char ch : text) {
        result.push_back(ascii_lower(ch));
    }
    return result;
}

bool contains_ci(std::string_view text, std::string_view needle) {
    return lower_ascii(text).find(lower_ascii(needle)) != std::string::npos;
}

bool has_tag(const ReleaseRecord& record, std::string_view tag) {
    return std::any_of(record.tags.begin(), record.tags.end(),
                       [tag](const std::string& item) {
                           return contains_ci(item, tag) &&
                                  contains_ci(tag, item);
                       });
}

bool has_criterion(const ReleaseRecord& record, Criterion criterion) {
    return std::any_of(record.criteria.begin(), record.criteria.end(),
                       [criterion](const CriterionRecord& item) {
                           return item.criterion == criterion;
                       });
}

bool matches_text(const ReleaseRecord& record, std::string_view text) {
    if (text.empty() || contains_ci(record.id, text) ||
        contains_ci(record.name, text) || contains_ci(record.version, text) ||
        contains_ci(record.notes, text)) {
        return true;
    }
    for (const auto& tag : record.tags) {
        if (contains_ci(tag, text)) {
            return true;
        }
    }
    for (const auto& item : record.criteria) {
        if (contains_ci(criterion_name(item.criterion), text) ||
            contains_ci(item.evidence, text)) {
            return true;
        }
    }
    return false;
}

std::string escape_field(std::string_view field) {
    std::string result;
    result.reserve(field.size());
    for (const char ch : field) {
        switch (ch) {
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
        default:
            result.push_back(ch);
            break;
        }
    }
    return result;
}

void append_field(std::string& line, std::string_view field) {
    if (!line.empty()) {
        line.push_back('\t');
    }
    line += escape_field(field);
}

std::string record_line(const ReleaseRecord& record) {
    std::string line;
    append_field(line, "R");
    append_field(line, record.id);
    append_field(line, record.name);
    append_field(line, record.version);
    append_field(line, record.notes);

    auto tags = record.tags;
    std::sort(tags.begin(), tags.end());
    append_field(line, std::to_string(tags.size()));
    for (const auto& tag : tags) {
        append_field(line, tag);
    }

    std::vector<const CriterionRecord*> criteria;
    criteria.reserve(record.criteria.size());
    for (const auto& item : record.criteria) {
        criteria.push_back(&item);
    }
    std::sort(criteria.begin(), criteria.end(),
              [](const CriterionRecord* left, const CriterionRecord* right) {
                  if (left->criterion != right->criterion) {
                      return static_cast<unsigned>(left->criterion) <
                             static_cast<unsigned>(right->criterion);
                  }
                  if (left->passed != right->passed) {
                      return left->passed < right->passed;
                  }
                  return left->evidence < right->evidence;
              });

    append_field(line, std::to_string(criteria.size()));
    for (const auto* item : criteria) {
        append_field(line, criterion_name(item->criterion));
        append_field(line, item->passed ? "1" : "0");
        append_field(line, item->evidence);
    }
    return line;
}

bool unescape_field(std::string_view field, std::string& result) {
    result.clear();
    result.reserve(field.size());
    for (std::size_t i = 0; i < field.size(); ++i) {
        if (field[i] != '\\') {
            result.push_back(field[i]);
            continue;
        }
        if (++i == field.size()) {
            return false;
        }
        switch (field[i]) {
        case '\\':
            result.push_back('\\');
            break;
        case 't':
            result.push_back('\t');
            break;
        case 'n':
            result.push_back('\n');
            break;
        case 'r':
            result.push_back('\r');
            break;
        default:
            return false;
        }
    }
    return true;
}

bool parse_count(const std::string& text, std::size_t& value) {
    if (text.empty()) {
        return false;
    }
    const char* begin = text.data();
    const char* end = begin + text.size();
    const auto parsed = std::from_chars(begin, end, value);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

bool parse_record_line(std::string_view line,
                       ReleaseRecord& record,
                       std::string* error) {
    std::vector<std::string> fields;
    std::size_t start = 0;
    while (true) {
        const std::size_t tab = line.find('\t', start);
        const std::string_view raw =
            tab == std::string_view::npos
                ? line.substr(start)
                : line.substr(start, tab - start);
        std::string decoded;
        if (!unescape_field(raw, decoded)) {
            if (error != nullptr) {
                *error = "invalid field escape";
            }
            return false;
        }
        fields.push_back(std::move(decoded));
        if (tab == std::string_view::npos) {
            break;
        }
        start = tab + 1;
    }

    if (fields.size() < 7 || fields[0] != "R") {
        if (error != nullptr) {
            *error = "invalid record row";
        }
        return false;
    }

    record.id = fields[1];
    record.name = fields[2];
    record.version = fields[3];
    record.notes = fields[4];
    if (record.id.empty()) {
        if (error != nullptr) {
            *error = "record id is empty";
        }
        return false;
    }

    std::size_t index = 5;
    std::size_t tag_count = 0;
    if (!parse_count(fields[index++], tag_count) ||
        tag_count > fields.size() - index) {
        if (error != nullptr) {
            *error = "invalid tag count";
        }
        return false;
    }
    record.tags.clear();
    record.tags.reserve(tag_count);
    for (std::size_t i = 0; i < tag_count; ++i) {
        record.tags.push_back(fields[index++]);
    }

    if (index >= fields.size()) {
        if (error != nullptr) {
            *error = "missing criterion count";
        }
        return false;
    }
    std::size_t criterion_count = 0;
    if (!parse_count(fields[index++], criterion_count) ||
        criterion_count > (fields.size() - index) / 3) {
        if (error != nullptr) {
            *error = "invalid criterion count";
        }
        return false;
    }

    record.criteria.clear();
    record.criteria.reserve(criterion_count);
    for (std::size_t i = 0; i < criterion_count; ++i) {
        const auto criterion = criterion_from_name(fields[index++]);
        const std::string& passed_text = fields[index++];
        const std::string& evidence = fields[index++];
        if (!criterion || (passed_text != "0" && passed_text != "1")) {
            if (error != nullptr) {
                *error = "invalid criterion record";
            }
            return false;
        }
        record.criteria.push_back(
            CriterionRecord{*criterion, passed_text == "1", evidence});
    }
    if (index != fields.size()) {
        if (error != nullptr) {
            *error = "unexpected trailing fields";
        }
        return false;
    }
    return true;
}

bool parse_document(std::string_view text,
                    std::vector<ReleaseRecord>& records,
                    std::string* error) {
    const std::size_t header_end = text.find('\n');
    const std::string_view header =
        header_end == std::string_view::npos ? text : text.substr(0, header_end);
    if (header != kHeader) {
        if (error != nullptr) {
            *error = "unsupported document header";
        }
        return false;
    }

    records.clear();
    std::map<std::string, bool, std::less<>> seen;
    std::size_t position =
        header_end == std::string_view::npos ? text.size() : header_end + 1;
    while (position < text.size()) {
        const std::size_t line_end = text.find('\n', position);
        const std::string_view line =
            line_end == std::string_view::npos
                ? text.substr(position)
                : text.substr(position, line_end - position);
        if (line.empty()) {
            if (error != nullptr) {
                *error = "empty record row";
            }
            return false;
        }
        ReleaseRecord record;
        if (!parse_record_line(line, record, error)) {
            return false;
        }
        if (!seen.emplace(record.id, true).second) {
            if (error != nullptr) {
                *error = "duplicate id in document";
            }
            return false;
        }
        records.push_back(std::move(record));
        position = line_end == std::string_view::npos ? text.size() : line_end + 1;
    }
    return true;
}

} // namespace

const std::array<Criterion, 9>& required_criteria() noexcept {
    static constexpr std::array<Criterion, 9> criteria{
        Criterion::Build,
        Criterion::Run,
        Criterion::DepthComplete,
        Criterion::AiHooks,
        Criterion::Performance,
        Criterion::Installer,
        Criterion::SafetyDemoOff,
        Criterion::DatasetProvenance,
        Criterion::Documentation
    };
    return criteria;
}

std::string_view criterion_name(Criterion criterion) noexcept {
    switch (criterion) {
    case Criterion::Build:
        return "build";
    case Criterion::Run:
        return "run";
    case Criterion::DepthComplete:
        return "depth_complete";
    case Criterion::AiHooks:
        return "ai_hooks";
    case Criterion::Performance:
        return "performance";
    case Criterion::Installer:
        return "installer";
    case Criterion::SafetyDemoOff:
        return "safety_demo_off";
    case Criterion::DatasetProvenance:
        return "dataset_provenance";
    case Criterion::Documentation:
        return "documentation";
    }
    return {};
}

std::optional<Criterion> criterion_from_name(std::string_view name) noexcept {
    for (const Criterion criterion : required_criteria()) {
        if (criterion_name(criterion) == name) {
            return criterion;
        }
    }
    return std::nullopt;
}

GateEvaluation evaluate(const ReleaseRecord& record) {
    GateEvaluation result;
    std::array<std::size_t, 9> counts{};
    for (const auto& item : record.criteria) {
        const auto position = criterion_position(item.criterion);
        if (!position) {
            ++result.invalid_records;
        } else {
            ++counts[*position];
        }
    }

    const auto& required = required_criteria();
    for (std::size_t i = 0; i < required.size(); ++i) {
        const Criterion criterion = required[i];
        if (counts[i] == 0) {
            result.missing.push_back(criterion);
            continue;
        }
        if (counts[i] > 1) {
            result.duplicate.push_back(criterion);
            continue;
        }
        const auto item = std::find_if(
            record.criteria.begin(), record.criteria.end(),
            [criterion](const CriterionRecord& candidate) {
                return candidate.criterion == criterion;
            });
        if (item == record.criteria.end()) {
            result.missing.push_back(criterion);
            continue;
        }
        const bool has_evidence = !empty_evidence(item->evidence);
        if (!has_evidence) {
            result.missing_evidence.push_back(criterion);
        }
        if (!item->passed) {
            result.failed.push_back(criterion);
        } else if (has_evidence) {
            ++result.passed;
        }
    }
    result.ready = result.invalid_records == 0 && result.passed == required.size() &&
                   result.missing.empty() && result.failed.empty() &&
                   result.missing_evidence.empty() && result.duplicate.empty();
    return result;
}

ReleaseRecord make_template(std::string id,
                            std::string name,
                            std::string version) {
    ReleaseRecord record;
    record.id = std::move(id);
    record.name = std::move(name);
    record.version = std::move(version);
    for (const Criterion criterion : required_criteria()) {
        record.criteria.push_back(CriterionRecord{criterion, false, {}});
    }
    return record;
}

std::vector<std::string> preset_names() {
    return {"windows1", "windows1-demo"};
}

std::optional<ReleaseRecord> make_preset(std::string_view preset_name) {
    if (preset_name == "windows1" || preset_name == "windows-1.0") {
        auto record =
            make_template("windows-1.0", "LUMEN Windows 1.0", "1.0.0");
        record.notes =
            "Windows-first candidate template. Attach evidence for every gate criterion.";
        record.tags = {"release", "windows", "windows1"};
        return record;
    }
    if (preset_name == "windows1-demo" || preset_name == "demo") {
        auto record =
            make_template("windows-1.0-demo", "LUMEN Windows 1.0 Demo", "1.0.0");
        record.notes =
            "Local demo candidate template. Physical output stays disabled.";
        record.tags = {"demo", "windows", "windows1"};
        return record;
    }
    return std::nullopt;
}

std::string encode(const ReleaseRecord& record) {
    std::string text(kHeader);
    text.push_back('\n');
    text += record_line(record);
    text.push_back('\n');
    return text;
}

std::optional<ReleaseRecord> decode(std::string_view text, std::string* error) {
    std::vector<ReleaseRecord> records;
    if (!parse_document(text, records, error)) {
        return std::nullopt;
    }
    if (records.size() != 1) {
        if (error != nullptr) {
            *error = "expected exactly one record";
        }
        return std::nullopt;
    }
    if (error != nullptr) {
        error->clear();
    }
    return records.front();
}

bool Registry::add(ReleaseRecord record) {
    if (record.id.empty()) {
        return false;
    }
    const auto inserted =
        records_.emplace(record.id, std::move(record)).second;
    return inserted;
}

bool Registry::upsert(ReleaseRecord record) {
    if (record.id.empty()) {
        return false;
    }
    records_.insert_or_assign(record.id, std::move(record));
    return true;
}

bool Registry::erase(std::string_view id) {
    return records_.erase(std::string(id)) != 0;
}

const ReleaseRecord* Registry::find(std::string_view id) const {
    const auto item = records_.find(id);
    return item == records_.end() ? nullptr : &item->second;
}

std::size_t Registry::size() const noexcept {
    return records_.size();
}

bool Registry::empty() const noexcept {
    return records_.empty();
}

void Registry::clear() {
    records_.clear();
}

GateEvaluation Registry::evaluate(std::string_view id) const {
    const ReleaseRecord* record = find(id);
    return record == nullptr ? lumen::relgate::evaluate(ReleaseRecord{}) : lumen::relgate::evaluate(*record);
}

std::vector<ReleaseRecord> Registry::search(SearchFilter filter) const {
    struct Candidate {
        const ReleaseRecord* record;
        bool ready;
    };
    std::vector<Candidate> candidates;
    for (const auto& entry : records_) {
        const ReleaseRecord& record = entry.second;
        if (!matches_text(record, filter.text)) {
            continue;
        }
        if (!filter.tag.empty() && !has_tag(record, filter.tag)) {
            continue;
        }
        if (filter.criterion && !has_criterion(record, *filter.criterion)) {
            continue;
        }
        const bool ready = lumen::relgate::evaluate(record).ready;
        if (filter.ready && ready != *filter.ready) {
            continue;
        }
        candidates.push_back(Candidate{&record, ready});
    }

    const auto compare_primary = [&filter](const Candidate& left,
                                           const Candidate& right) {
        switch (filter.sort_by) {
        case SortField::Id:
            return left.record->id.compare(right.record->id);
        case SortField::Name:
            return left.record->name.compare(right.record->name);
        case SortField::Version:
            return left.record->version.compare(right.record->version);
        case SortField::Readiness:
            if (left.ready == right.ready) {
                return 0;
            }
            return left.ready ? 1 : -1;
        }
        return left.record->id.compare(right.record->id);
    };
    std::sort(candidates.begin(), candidates.end(),
              [&compare_primary, &filter](const Candidate& left,
                                          const Candidate& right) {
                  int comparison = compare_primary(left, right);
                  if (filter.descending) {
                      comparison = -comparison;
                  }
                  if (comparison != 0) {
                      return comparison < 0;
                  }
                  return left.record->id < right.record->id;
              });

    std::vector<ReleaseRecord> result;
    result.reserve(candidates.size());
    for (const auto& candidate : candidates) {
        result.push_back(*candidate.record);
    }
    return result;
}

bool Registry::merge_from(const Registry& other) {
    for (const auto& entry : other.records_) {
        if (!upsert(entry.second)) {
            return false;
        }
    }
    return true;
}

std::string Registry::export_text() const {
    std::string text(kHeader);
    text.push_back('\n');
    for (const auto& entry : records_) {
        text += record_line(entry.second);
        text.push_back('\n');
    }
    return text;
}

bool Registry::import_text(std::string_view text,
                           ImportMode mode,
                           std::string* error) {
    std::vector<ReleaseRecord> imported;
    if (!parse_document(text, imported, error)) {
        return false;
    }

    std::map<std::string, ReleaseRecord, std::less<>> replacement;
    if (mode == ImportMode::Merge) {
        replacement = records_;
    }
    for (auto& record : imported) {
        replacement.insert_or_assign(record.id, std::move(record));
    }
    records_.swap(replacement);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace lumen::relgate
