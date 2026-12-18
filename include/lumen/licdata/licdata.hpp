#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::licdata {

struct LicenseRecord {
    std::string id;
    std::string component;
    std::string version;
    std::string license;
    std::string copyright;
    std::string source_url;
    std::string attribution;
    std::string notes;
    bool commercial_use{true};
    bool modification{true};
    bool redistribution{true};
    bool attribution_required{};
    bool notice_required{};

    friend bool operator==(const LicenseRecord&, const LicenseRecord&) = default;
};

class Inventory {
public:
    using Map = std::map<std::string, LicenseRecord, std::less<>>;

    // Inserts a record or replaces the record with the same ID.
    bool upsert(LicenseRecord record);
    bool erase(std::string_view id);
    const LicenseRecord* find(std::string_view id) const;
    const Map& records() const noexcept;

    void swap(Inventory& other);

private:
    Map records_;
};

struct RecordTemplate {
    std::string id;
    std::string name;
    LicenseRecord defaults;
};

using Preset = RecordTemplate;

class TemplateRegistry {
public:
    bool add(RecordTemplate record_template);
    bool erase(std::string_view id);
    const RecordTemplate* find(std::string_view id) const;
    std::vector<RecordTemplate> list() const;
    std::optional<LicenseRecord> instantiate(
        std::string_view template_id, std::string record_id) const;

private:
    std::map<std::string, RecordTemplate, std::less<>> templates_;
};

using PresetRegistry = TemplateRegistry;

enum class SearchField {
    id,
    component,
    version,
    license,
    copyright,
    source_url,
    attribution,
    notes
};

struct SearchRequest {
    std::string query;
    // Empty means search every field.
    std::vector<SearchField> fields;
    std::string license_filter;
    std::optional<bool> commercial_use;
    std::optional<bool> attribution_required;
    SearchField sort_by{SearchField::id};
    bool case_sensitive{};
    bool descending{};
};

std::vector<LicenseRecord> search(
    const Inventory& inventory, const SearchRequest& request);

enum class ImportMode { replace, merge };

struct ImportResult {
    bool ok{};
    std::size_t imported{};
    std::string error;
};

std::string export_inventory(const Inventory& inventory);
ImportResult import_inventory(
    std::string_view data, Inventory& inventory,
    ImportMode mode = ImportMode::replace);

struct ComplianceProfile {
    std::string name{"default"};
    bool require_component{true};
    bool require_license_identifier{true};
    bool require_source_url{};
    bool require_commercial_use{};
    bool require_modification{};
    bool require_redistribution{};
    bool require_attribution_text{true};
    bool require_notice_text{true};
    bool allow_unknown_license{true};

    friend bool operator==(
        const ComplianceProfile&, const ComplianceProfile&) = default;
};

std::string encode_profile(const ComplianceProfile& profile);
std::optional<ComplianceProfile> decode_profile(
    std::string_view data, std::string* error = nullptr);

struct ComplianceIssue {
    std::string record_id;
    std::string code;
    std::string message;

    friend bool operator==(
        const ComplianceIssue&, const ComplianceIssue&) = default;
};

std::vector<ComplianceIssue> check_compliance(
    const Inventory& inventory, const ComplianceProfile& profile);

} // namespace lumen::licdata
