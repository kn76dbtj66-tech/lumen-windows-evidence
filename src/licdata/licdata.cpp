#include "lumen/licdata/licdata.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace lumen::licdata {
namespace {

constexpr std::string_view inventory_header = "LUMEN-LICDATA/1";
constexpr std::string_view profile_header = "LUMEN-LICPROFILE/1";

std::string escape_text(std::string_view text) {
    std::string escaped;
    escaped.reserve(text.size());
    for (const char ch : text) {
        switch (ch) {
        case '\\': escaped += "\\\\"; break;
        case '\t': escaped += "\\t"; break;
        case '\n': escaped += "\\n"; break;
        case '\r': escaped += "\\r"; break;
        default: escaped += ch; break;
        }
    }
    return escaped;
}

bool unescape_text(std::string_view text, std::string& output) {
    output.clear();
    output.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '\\') {
            output += text[i];
            continue;
        }
        if (++i == text.size()) {
            return false;
        }
        switch (text[i]) {
        case '\\': output += '\\'; break;
        case 't': output += '\t'; break;
        case 'n': output += '\n'; break;
        case 'r': output += '\r'; break;
        default: return false;
        }
    }
    return true;
}

std::string bool_text(bool value) {
    return value ? "1" : "0";
}

bool parse_bool(std::string_view text, bool& value) {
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

std::string_view strip_cr(std::string_view line) {
    if (!line.empty() && line.back() == '\r') {
        line.remove_suffix(1);
    }
    return line;
}

std::vector<std::string_view> split_tabs(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    while (true) {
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

std::string fold_ascii(std::string_view value) {
    std::string folded(value);
    for (char& ch : folded) {
        const auto byte = static_cast<unsigned char>(ch);
        if (byte >= 'A' && byte <= 'Z') {
            ch = static_cast<char>(byte + ('a' - 'A'));
        }
    }
    return folded;
}

std::string_view field_value(const LicenseRecord& record, SearchField field) {
    switch (field) {
    case SearchField::id: return record.id;
    case SearchField::component: return record.component;
    case SearchField::version: return record.version;
    case SearchField::license: return record.license;
    case SearchField::copyright: return record.copyright;
    case SearchField::source_url: return record.source_url;
    case SearchField::attribution: return record.attribution;
    case SearchField::notes: return record.notes;
    }
    return {};
}

bool contains(
    std::string_view value, std::string_view query, bool case_sensitive) {
    if (case_sensitive) {
        return value.find(query) != std::string_view::npos;
    }
    return fold_ascii(value).find(fold_ascii(query)) != std::string::npos;
}

void add_issue(
    std::vector<ComplianceIssue>& issues, const LicenseRecord& record,
    std::string code, std::string message) {
    issues.push_back({record.id, std::move(code), std::move(message)});
}

} // namespace

bool Inventory::upsert(LicenseRecord record) {
    if (record.id.empty()) {
        return false;
    }
    const std::string key = record.id;
    records_.insert_or_assign(key, std::move(record));
    return true;
}

bool Inventory::erase(std::string_view id) {
    return records_.erase(std::string(id)) != 0;
}

const LicenseRecord* Inventory::find(std::string_view id) const {
    const auto found = records_.find(id);
    return found == records_.end() ? nullptr : &found->second;
}

const Inventory::Map& Inventory::records() const noexcept {
    return records_;
}

void Inventory::swap(Inventory& other) {
    records_.swap(other.records_);
}

bool TemplateRegistry::add(RecordTemplate record_template) {
    if (record_template.id.empty()) {
        return false;
    }
    const std::string key = record_template.id;
    return templates_.emplace(key, std::move(record_template)).second;
}

bool TemplateRegistry::erase(std::string_view id) {
    return templates_.erase(std::string(id)) != 0;
}

const RecordTemplate* TemplateRegistry::find(std::string_view id) const {
    const auto found = templates_.find(id);
    return found == templates_.end() ? nullptr : &found->second;
}

std::vector<RecordTemplate> TemplateRegistry::list() const {
    std::vector<RecordTemplate> result;
    result.reserve(templates_.size());
    for (const auto& entry : templates_) {
        result.push_back(entry.second);
    }
    return result;
}

std::optional<LicenseRecord> TemplateRegistry::instantiate(
    std::string_view template_id, std::string record_id) const {
    if (record_id.empty()) {
        return std::nullopt;
    }
    const RecordTemplate* record_template = find(template_id);
    if (record_template == nullptr) {
        return std::nullopt;
    }
    LicenseRecord record = record_template->defaults;
    record.id = std::move(record_id);
    return record;
}

std::vector<LicenseRecord> search(
    const Inventory& inventory, const SearchRequest& request) {
    constexpr std::array<SearchField, 8> all_fields{
        SearchField::id, SearchField::component, SearchField::version,
        SearchField::license, SearchField::copyright, SearchField::source_url,
        SearchField::attribution, SearchField::notes};

    std::vector<LicenseRecord> result;
    for (const auto& entry : inventory.records()) {
        const LicenseRecord& record = entry.second;
        if (!request.license_filter.empty()
            && record.license != request.license_filter) {
            continue;
        }
        if (request.commercial_use.has_value()
            && record.commercial_use != *request.commercial_use) {
            continue;
        }
        if (request.attribution_required.has_value()
            && record.attribution_required != *request.attribution_required) {
            continue;
        }

        bool found = request.query.empty();
        const auto test_field = [&](SearchField field) {
            return contains(
                field_value(record, field), request.query,
                request.case_sensitive);
        };
        if (!found) {
            if (request.fields.empty()) {
                for (const SearchField field : all_fields) {
                    if (test_field(field)) {
                        found = true;
                        break;
                    }
                }
            } else {
                for (const SearchField field : request.fields) {
                    if (test_field(field)) {
                        found = true;
                        break;
                    }
                }
            }
        }
        if (found) {
            result.push_back(record);
        }
    }

    std::sort(result.begin(), result.end(), [&](const auto& left, const auto& right) {
        const auto left_value = field_value(left, request.sort_by);
        const auto right_value = field_value(right, request.sort_by);
        if (left_value == right_value) {
            return left.id < right.id;
        }
        return request.descending
            ? left_value > right_value
            : left_value < right_value;
    });
    return result;
}

std::string export_inventory(const Inventory& inventory) {
    std::string output(inventory_header);
    output += '\n';
    for (const auto& entry : inventory.records()) {
        const LicenseRecord& record = entry.second;
        output += "R\t";
        output += escape_text(record.id);
        output += '\t';
        output += escape_text(record.component);
        output += '\t';
        output += escape_text(record.version);
        output += '\t';
        output += escape_text(record.license);
        output += '\t';
        output += escape_text(record.copyright);
        output += '\t';
        output += escape_text(record.source_url);
        output += '\t';
        output += escape_text(record.attribution);
        output += '\t';
        output += escape_text(record.notes);
        output += '\t';
        output += bool_text(record.commercial_use);
        output += '\t';
        output += bool_text(record.modification);
        output += '\t';
        output += bool_text(record.redistribution);
        output += '\t';
        output += bool_text(record.attribution_required);
        output += '\t';
        output += bool_text(record.notice_required);
        output += '\n';
    }
    return output;
}

ImportResult import_inventory(
    std::string_view data, Inventory& inventory, ImportMode mode) {
    const std::size_t header_end = data.find('\n');
    const std::string_view header = strip_cr(
        header_end == std::string_view::npos ? data : data.substr(0, header_end));
    if (header != inventory_header) {
        return {false, 0, "invalid inventory header"};
    }

    Inventory parsed;
    std::size_t position = header_end == std::string_view::npos
        ? data.size() : header_end + 1;
    std::size_t line_number = 2;
    while (position < data.size()) {
        const std::size_t end = data.find('\n', position);
        const std::string_view line = strip_cr(
            end == std::string_view::npos
                ? data.substr(position) : data.substr(position, end - position));
        const auto fields = split_tabs(line);
        const auto fail = [&](std::string message) {
            return ImportResult{
                false, 0, "line " + std::to_string(line_number) + ": "
                    + std::move(message)};
        };
        if (fields.size() != 14 || fields[0] != "R") {
            return fail("invalid record");
        }

        LicenseRecord record;
        const std::array<std::string*, 8> text_fields{
            &record.id, &record.component, &record.version, &record.license,
            &record.copyright, &record.source_url, &record.attribution,
            &record.notes};
        for (std::size_t i = 0; i < text_fields.size(); ++i) {
            if (!unescape_text(fields[i + 1], *text_fields[i])) {
                return fail("invalid text escape");
            }
        }
        const std::array<bool*, 5> bool_fields{
            &record.commercial_use, &record.modification, &record.redistribution,
            &record.attribution_required, &record.notice_required};
        for (std::size_t i = 0; i < bool_fields.size(); ++i) {
            if (!parse_bool(fields[i + 9], *bool_fields[i])) {
                return fail("invalid boolean");
            }
        }
        if (record.id.empty()) {
            return fail("empty record ID");
        }
        if (parsed.find(record.id) != nullptr) {
            return fail("duplicate record ID");
        }
        parsed.upsert(std::move(record));

        if (end == std::string_view::npos) {
            position = data.size();
        } else {
            position = end + 1;
            ++line_number;
        }
    }

    const std::size_t imported = parsed.records().size();
    if (mode == ImportMode::replace) {
        inventory.swap(parsed);
    } else {
        Inventory merged = inventory;
        for (const auto& entry : parsed.records()) {
            merged.upsert(entry.second);
        }
        inventory.swap(merged);
    }
    return {true, imported, {}};
}

std::string encode_profile(const ComplianceProfile& profile) {
    std::string output(profile_header);
    output += "\nname=" + escape_text(profile.name) + "\n";
    output += "require_component=" + bool_text(profile.require_component) + "\n";
    output += "require_license_identifier="
        + bool_text(profile.require_license_identifier) + "\n";
    output += "require_source_url=" + bool_text(profile.require_source_url) + "\n";
    output += "require_commercial_use="
        + bool_text(profile.require_commercial_use) + "\n";
    output += "require_modification=" + bool_text(profile.require_modification) + "\n";
    output += "require_redistribution="
        + bool_text(profile.require_redistribution) + "\n";
    output += "require_attribution_text="
        + bool_text(profile.require_attribution_text) + "\n";
    output += "require_notice_text="
        + bool_text(profile.require_notice_text) + "\n";
    output += "allow_unknown_license="
        + bool_text(profile.allow_unknown_license) + "\n";
    return output;
}

std::optional<ComplianceProfile> decode_profile(
    std::string_view data, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    const auto fail = [error](std::string message)
        -> std::optional<ComplianceProfile> {
        if (error != nullptr) {
            *error = std::move(message);
        }
        return std::nullopt;
    };

    const std::size_t header_end = data.find('\n');
    const std::string_view header = strip_cr(
        header_end == std::string_view::npos ? data : data.substr(0, header_end));
    if (header != profile_header) {
        return fail("invalid profile header");
    }

    std::map<std::string, std::string, std::less<>> values;
    std::size_t position = header_end == std::string_view::npos
        ? data.size() : header_end + 1;
    while (position < data.size()) {
        const std::size_t end = data.find('\n', position);
        const std::string_view line = strip_cr(
            end == std::string_view::npos
                ? data.substr(position) : data.substr(position, end - position));
        const std::size_t equals = line.find('=');
        if (equals == std::string_view::npos || equals == 0) {
            return fail("invalid profile field");
        }
        const std::string key(line.substr(0, equals));
        const std::string value(line.substr(equals + 1));
        if (!values.emplace(key, value).second) {
            return fail("duplicate profile field");
        }
        position = end == std::string_view::npos ? data.size() : end + 1;
    }
    if (values.size() != 10) {
        return fail("missing or unknown profile field");
    }

    ComplianceProfile profile;
    const auto name = values.find("name");
    if (name == values.end() || !unescape_text(name->second, profile.name)) {
        return fail("invalid profile name");
    }

    const auto read_flag = [&](std::string_view key, bool& target) {
        const auto found = values.find(key);
        return found != values.end() && parse_bool(found->second, target);
    };
    if (!read_flag("require_component", profile.require_component)
        || !read_flag("require_license_identifier", profile.require_license_identifier)
        || !read_flag("require_source_url", profile.require_source_url)
        || !read_flag("require_commercial_use", profile.require_commercial_use)
        || !read_flag("require_modification", profile.require_modification)
        || !read_flag("require_redistribution", profile.require_redistribution)
        || !read_flag("require_attribution_text", profile.require_attribution_text)
        || !read_flag("require_notice_text", profile.require_notice_text)
        || !read_flag("allow_unknown_license", profile.allow_unknown_license)) {
        return fail("invalid or missing profile flag");
    }
    return profile;
}

std::vector<ComplianceIssue> check_compliance(
    const Inventory& inventory, const ComplianceProfile& profile) {
    std::vector<ComplianceIssue> issues;
    for (const auto& entry : inventory.records()) {
        const LicenseRecord& record = entry.second;
        if (profile.require_component && record.component.empty()) {
            add_issue(issues, record, "missing_component", "Component is required.");
        }
        if (record.license.empty()) {
            if (profile.require_license_identifier) {
                add_issue(issues, record, "missing_license", "License identifier is required.");
            } else if (!profile.allow_unknown_license) {
                add_issue(issues, record, "unknown_license", "Unknown license is disallowed.");
            }
        }
        if (profile.require_source_url && record.source_url.empty()) {
            add_issue(issues, record, "missing_source", "Source URL is required.");
        }
        if (profile.require_commercial_use && !record.commercial_use) {
            add_issue(
                issues, record, "commercial_use_required",
                "Commercial use must be permitted.");
        }
        if (profile.require_modification && !record.modification) {
            add_issue(
                issues, record, "modification_required",
                "Modification must be permitted.");
        }
        if (profile.require_redistribution && !record.redistribution) {
            add_issue(
                issues, record, "redistribution_required",
                "Redistribution must be permitted.");
        }
        if (profile.require_attribution_text && record.attribution_required
            && record.attribution.empty()) {
            add_issue(
                issues, record, "missing_attribution",
                "Required attribution metadata is missing.");
        }
        if (profile.require_notice_text && record.notice_required
            && record.copyright.empty()) {
            add_issue(
                issues, record, "missing_copyright_notice",
                "Required copyright notice metadata is missing.");
        }
    }
    return issues;
}

} // namespace lumen::licdata
