#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::provgate {

enum class LicenseKind {
    unknown,
    cc0,
    cc_by,
    cc_by_sa,
    free_other,
    restricted
};

enum class IngestionStatus {
    not_started,
    downloaded,
    ingested,
    failed
};

enum class SortField {
    id,
    category,
    author,
    duration_seconds,
    verification_date,
    ingestion_status
};

enum class ImportMode {
    replace,
    merge
};

struct Record {
    std::string id;
    std::string source_url;
    std::string author;
    std::string exact_license;
    LicenseKind license_kind{LicenseKind::unknown};
    bool license_verified{false};
    std::string verification_date;
    double duration_seconds{0.0};
    std::string category;
    IngestionStatus ingestion_status{IngestionStatus::not_started};
    std::string sha256;
    bool download_permitted{false};
    bool download_permission_verified{false};
    bool authorization_claimed{false};
    std::vector<std::string> tags;
};

struct GateResult {
    bool ingestible{false};
    std::string reason;
};

struct Statistics {
    double total_hours{0.0};
    std::map<std::string, double, std::less<>> category_hours;
};

struct SearchQuery {
    std::string text;
    std::optional<std::string> category;
    std::optional<LicenseKind> license_kind;
    std::optional<IngestionStatus> ingestion_status;
    std::optional<bool> ingestible;
    SortField sort_by{SortField::id};
    bool descending{false};
};

struct Preset {
    std::string name;
    SearchQuery query;
};

struct Template {
    std::string name;
    std::string category;
    LicenseKind license_kind{LicenseKind::unknown};
    std::vector<std::string> default_tags;
};

GateResult evaluate(const Record& record);
std::string encode(const Record& record);
std::optional<Record> decode(std::string_view encoded,
                             std::string* error = nullptr);

class Registry {
public:
    bool insert(const Record& record);
    bool upsert(const Record& record);
    bool erase(std::string_view id);
    const Record* find(std::string_view id) const;

    std::size_t size() const;
    std::vector<Record> all() const;
    std::size_t merge_from(const Registry& other);

    Statistics statistics() const;
    std::vector<Record> search(const SearchQuery& query = {}) const;

    bool save_preset(const Preset& preset);
    std::vector<Record> search_preset(std::string_view name) const;

    bool save_template(const Template& value);
    std::optional<Record> apply_template(std::string_view name,
                                         Record record) const;

    std::string export_all() const;
    bool import_all(std::string_view encoded,
                    ImportMode mode = ImportMode::merge,
                    std::string* error = nullptr);

private:
    using RecordMap = std::map<std::string, Record, std::less<>>;
    using PresetMap = std::map<std::string, Preset, std::less<>>;
    using TemplateMap = std::map<std::string, Template, std::less<>>;

    RecordMap records_;
    PresetMap presets_;
    TemplateMap templates_;
};

} // namespace lumen::provgate
