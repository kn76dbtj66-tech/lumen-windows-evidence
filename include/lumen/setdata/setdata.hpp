#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::setdata {

using StringMap = std::map<std::string, std::string, std::less<>>;

enum class ValueType { Text, Integer, Real, Boolean };

struct FieldDefinition {
    std::string name;
    ValueType type = ValueType::Text;
    bool required = false;
};

struct Record {
    std::string id;
    StringMap fields;
};

struct Dataset {
    std::string id;
    std::string name;
    std::string description;
    StringMap provenance;
    std::vector<FieldDefinition> schema;
    std::vector<Record> records;
};

struct Manifest {
    std::string dataset_id;
    std::string name;
    std::string version = "1";
    std::string source;
    bool synthetic = true;
    std::size_t record_count = 0;
    StringMap provenance;
};

struct Preset {
    std::string id;
    std::string name;
    std::string description;
    std::vector<FieldDefinition> schema;
    StringMap defaults;
};

struct Query {
    std::string text;
    StringMap equals;
    std::string sort_field;
    bool ascending = true;
};

bool validate_dataset(const Dataset& dataset, std::string* error = nullptr);
bool validate_preset(const Preset& preset, std::string* error = nullptr);

std::optional<Record> instantiate(
    const Preset& preset,
    std::string id,
    const StringMap& overrides = {},
    std::string* error = nullptr);

std::vector<Record> search_records(
    const Dataset& dataset,
    std::string_view text);
std::vector<Record> filter_records(
    const Dataset& dataset,
    const StringMap& equals);
std::vector<Record> sort_records(
    const Dataset& dataset,
    std::vector<Record> records,
    std::string_view field,
    bool ascending = true);
std::vector<Record> query_records(const Dataset& dataset, const Query& query);

std::optional<std::string> encode_profile(
    const Dataset& dataset,
    std::string* error = nullptr);
std::optional<Dataset> decode_profile(
    std::string_view profile,
    std::string* error = nullptr);

class Registry {
public:
    bool add_dataset(Dataset dataset, std::string* error = nullptr);
    bool import_profile(std::string_view profile, std::string* error = nullptr);
    std::optional<std::string> export_profile(
        std::string_view dataset_id,
        std::string* error = nullptr) const;

    const Dataset* find_dataset(std::string_view dataset_id) const;
    std::optional<Manifest> manifest(std::string_view dataset_id) const;
    std::vector<Manifest> manifests() const;

    bool add_preset(Preset preset, std::string* error = nullptr);
    std::optional<Preset> find_preset(std::string_view preset_id) const;
    std::vector<Preset> presets() const;

private:
    std::map<std::string, Dataset, std::less<>> datasets_;
    std::map<std::string, Preset, std::less<>> presets_;
};

}  // namespace lumen::setdata
