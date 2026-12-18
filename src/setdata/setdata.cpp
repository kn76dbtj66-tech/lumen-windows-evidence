#include "lumen/setdata/setdata.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <set>
#include <system_error>
#include <utility>

namespace lumen::setdata {
namespace {

constexpr std::string_view kMagic = "LUMEN-SETDATA/1";

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

void clear_error(std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
}

bool valid_type(ValueType type) {
    switch (type) {
        case ValueType::Text:
        case ValueType::Integer:
        case ValueType::Real:
        case ValueType::Boolean:
            return true;
    }
    return false;
}

std::string_view type_name(ValueType type) {
    switch (type) {
        case ValueType::Text: return "text";
        case ValueType::Integer: return "integer";
        case ValueType::Real: return "real";
        case ValueType::Boolean: return "boolean";
    }
    return {};
}

std::optional<ValueType> parse_type(std::string_view name) {
    if (name == "text") return ValueType::Text;
    if (name == "integer") return ValueType::Integer;
    if (name == "real") return ValueType::Real;
    if (name == "boolean") return ValueType::Boolean;
    return std::nullopt;
}

bool valid_value(ValueType type, std::string_view value) {
    switch (type) {
        case ValueType::Text:
            return true;
        case ValueType::Integer: {
            std::int64_t parsed = 0;
            const auto result = std::from_chars(
                value.data(), value.data() + value.size(), parsed);
            return !value.empty() && result.ec == std::errc{} &&
                   result.ptr == value.data() + value.size();
        }
        case ValueType::Real: {
            double parsed = 0.0;
            const auto result = std::from_chars(
                value.data(), value.data() + value.size(), parsed,
                std::chars_format::general);
            return !value.empty() && result.ec == std::errc{} &&
                   result.ptr == value.data() + value.size() &&
                   std::isfinite(parsed);
        }
        case ValueType::Boolean:
            return value == "true" || value == "false";
    }
    return false;
}

bool validate_schema(
    const std::vector<FieldDefinition>& schema,
    std::string* error) {
    std::set<std::string, std::less<>> names;
    for (const auto& field : schema) {
        if (field.name.empty()) {
            return fail(error, "schema field name is empty");
        }
        if (!valid_type(field.type)) {
            return fail(error, "schema field has an invalid type");
        }
        if (!names.emplace(field.name).second) {
            return fail(error, "schema contains a duplicate field");
        }
    }
    return true;
}

bool validate_values(
    const std::vector<FieldDefinition>& schema,
    const StringMap& values,
    bool require_required,
    std::string* error) {
    for (const auto& [name, value] : values) {
        const auto field = std::find_if(
            schema.begin(), schema.end(),
            [&name](const FieldDefinition& item) { return item.name == name; });
        if (field == schema.end()) {
            return fail(error, "value refers to an unknown field: " + name);
        }
        if (!valid_value(field->type, value)) {
            return fail(error, "value has the wrong type for field: " + name);
        }
    }
    if (require_required) {
        for (const auto& field : schema) {
            if (field.required && values.find(field.name) == values.end()) {
                return fail(error, "required field is missing: " + field.name);
            }
        }
    }
    return true;
}

bool validate_record(
    const std::vector<FieldDefinition>& schema,
    const Record& record,
    std::string* error) {
    if (record.id.empty()) {
        return fail(error, "record id is empty");
    }
    return validate_values(schema, record.fields, true, error);
}

std::string ascii_fold(std::string_view value) {
    std::string folded;
    folded.reserve(value.size());
    for (const unsigned char c : value) {
        folded.push_back(c >= 'A' && c <= 'Z'
            ? static_cast<char>(c - 'A' + 'a')
            : static_cast<char>(c));
    }
    return folded;
}

bool contains_ascii_ci(std::string_view value, std::string_view needle) {
    return ascii_fold(value).find(ascii_fold(needle)) != std::string::npos;
}

int compare_text(std::string_view left, std::string_view right) {
    const std::string folded_left = ascii_fold(left);
    const std::string folded_right = ascii_fold(right);
    if (folded_left < folded_right) return -1;
    if (folded_right < folded_left) return 1;
    if (left < right) return -1;
    if (right < left) return 1;
    return 0;
}

const FieldDefinition* find_field(
    const Dataset& dataset,
    std::string_view name) {
    const auto found = std::find_if(
        dataset.schema.begin(), dataset.schema.end(),
        [name](const FieldDefinition& field) { return field.name == name; });
    return found == dataset.schema.end() ? nullptr : &*found;
}

int compare_values(
    std::string_view left,
    std::string_view right,
    ValueType type) {
    if (type == ValueType::Integer) {
        std::int64_t a = 0;
        std::int64_t b = 0;
        const auto parsed_a = std::from_chars(
            left.data(), left.data() + left.size(), a);
        const auto parsed_b = std::from_chars(
            right.data(), right.data() + right.size(), b);
        if (parsed_a.ec == std::errc{} && parsed_b.ec == std::errc{}) {
            return a < b ? -1 : (a > b ? 1 : 0);
        }
    } else if (type == ValueType::Real) {
        double a = 0.0;
        double b = 0.0;
        const auto parsed_a = std::from_chars(
            left.data(), left.data() + left.size(), a,
            std::chars_format::general);
        const auto parsed_b = std::from_chars(
            right.data(), right.data() + right.size(), b,
            std::chars_format::general);
        if (parsed_a.ec == std::errc{} && parsed_b.ec == std::errc{}) {
            return a < b ? -1 : (a > b ? 1 : 0);
        }
    } else if (type == ValueType::Boolean) {
        if (left != right) return left == "false" ? -1 : 1;
        return 0;
    }
    return compare_text(left, right);
}

std::string encode_token(std::string_view value) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string encoded;
    encoded.reserve(value.size());
    for (const unsigned char c : value) {
        const bool safe =
            (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' ||
            c == '.' || c == '~';
        if (safe) {
            encoded.push_back(static_cast<char>(c));
        } else {
            encoded.push_back('%');
            encoded.push_back(hex[c >> 4]);
            encoded.push_back(hex[c & 0x0F]);
        }
    }
    return encoded;
}

int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool decode_token(std::string_view encoded, std::string* decoded) {
    decoded->clear();
    for (std::size_t i = 0; i < encoded.size(); ++i) {
        const char c = encoded[i];
        if (c == '\r') return false;
        if (c != '%') {
            decoded->push_back(c);
            continue;
        }
        if (i + 2 >= encoded.size()) return false;
        const int high = hex_value(encoded[i + 1]);
        const int low = hex_value(encoded[i + 2]);
        if (high < 0 || low < 0) return false;
        decoded->push_back(static_cast<char>((high << 4) | low));
        i += 2;
    }
    return true;
}

std::vector<std::string_view> split_tabs(std::string_view line) {
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= line.size(); ++i) {
        if (i == line.size() || line[i] == '\t') {
            parts.push_back(line.substr(start, i - start));
            start = i + 1;
        }
    }
    return parts;
}

bool read_token(
    std::string_view token,
    std::string* output,
    std::string* error) {
    if (!decode_token(token, output)) {
        return fail(error, "profile contains an invalid escape");
    }
    return true;
}

}  // namespace

bool validate_dataset(const Dataset& dataset, std::string* error) {
    if (dataset.id.empty()) return fail(error, "dataset id is empty");
    if (dataset.name.empty()) return fail(error, "dataset name is empty");
    for (const auto& [key, value] : dataset.provenance) {
        (void)value;
        if (key.empty()) return fail(error, "provenance key is empty");
    }
    const auto mode = dataset.provenance.find("mode");
    const auto source = dataset.provenance.find("source");
    const auto creator = dataset.provenance.find("created_by");
    const auto created = dataset.provenance.find("created_at");
    if (mode == dataset.provenance.end() || mode->second != "synthetic-demo") {
        return fail(error, "dataset mode must be synthetic-demo");
    }
    if (source == dataset.provenance.end() ||
        source->second != "local-synthetic") {
        return fail(error, "dataset source must be local-synthetic");
    }
    if (creator == dataset.provenance.end() || creator->second.empty()) {
        return fail(error, "provenance created_by is required");
    }
    if (created == dataset.provenance.end() || created->second.empty()) {
        return fail(error, "provenance created_at is required");
    }
    if (!validate_schema(dataset.schema, error)) return false;

    std::set<std::string, std::less<>> ids;
    for (const auto& record : dataset.records) {
        if (!validate_record(dataset.schema, record, error)) return false;
        if (!ids.emplace(record.id).second) {
            return fail(error, "dataset contains a duplicate record id");
        }
    }
    clear_error(error);
    return true;
}

bool validate_preset(const Preset& preset, std::string* error) {
    if (preset.id.empty()) return fail(error, "preset id is empty");
    if (preset.name.empty()) return fail(error, "preset name is empty");
    if (!validate_schema(preset.schema, error)) return false;
    if (!validate_values(preset.schema, preset.defaults, false, error)) {
        return false;
    }
    clear_error(error);
    return true;
}

std::optional<Record> instantiate(
    const Preset& preset,
    std::string id,
    const StringMap& overrides,
    std::string* error) {
    if (!validate_preset(preset, error)) return std::nullopt;
    if (id.empty()) {
        fail(error, "record id is empty");
        return std::nullopt;
    }
    StringMap values = preset.defaults;
    for (const auto& [key, value] : overrides) {
        values.insert_or_assign(key, value);
    }
    if (!validate_values(preset.schema, values, true, error)) {
        return std::nullopt;
    }
    clear_error(error);
    return Record{std::move(id), std::move(values)};
}

std::vector<Record> search_records(
    const Dataset& dataset,
    std::string_view text) {
    std::vector<Record> matches;
    for (const auto& record : dataset.records) {
        bool matched = text.empty() || contains_ascii_ci(record.id, text);
        for (const auto& [key, value] : record.fields) {
            if (matched) break;
            matched = contains_ascii_ci(key, text) ||
                      contains_ascii_ci(value, text);
        }
        if (matched) matches.push_back(record);
    }
    return matches;
}

std::vector<Record> filter_records(
    const Dataset& dataset,
    const StringMap& equals) {
    std::vector<Record> matches;
    for (const auto& record : dataset.records) {
        const bool matched = std::all_of(
            equals.begin(), equals.end(),
            [&record](const auto& expected) {
                const auto found = record.fields.find(expected.first);
                return found != record.fields.end() &&
                       found->second == expected.second;
            });
        if (matched) matches.push_back(record);
    }
    return matches;
}

std::vector<Record> sort_records(
    const Dataset& dataset,
    std::vector<Record> records,
    std::string_view field,
    bool ascending) {
    const FieldDefinition* definition = find_field(dataset, field);
    std::stable_sort(records.begin(), records.end(),
        [field, definition, ascending](const Record& left, const Record& right) {
            int comparison = 0;
            if (!field.empty()) {
                const auto a = left.fields.find(field);
                const auto b = right.fields.find(field);
                const bool has_a = a != left.fields.end();
                const bool has_b = b != right.fields.end();
                if (has_a != has_b) {
                    return ascending ? !has_a : has_a;
                }
                if (has_a) {
                    comparison = definition == nullptr
                        ? compare_text(a->second, b->second)
                        : compare_values(a->second, b->second, definition->type);
                }
            }
            if (!ascending) comparison = -comparison;
            if (comparison != 0) return comparison < 0;
            if (left.id != right.id) return left.id < right.id;
            return left.fields < right.fields;
        });
    return records;
}

std::vector<Record> query_records(const Dataset& dataset, const Query& query) {
    std::vector<Record> candidates = filter_records(dataset, query.equals);
    if (!query.text.empty()) {
        const std::string needle = ascii_fold(query.text);
        candidates.erase(
            std::remove_if(candidates.begin(), candidates.end(),
                [&needle](const Record& record) {
                    if (ascii_fold(record.id).find(needle) != std::string::npos) {
                        return false;
                    }
                    for (const auto& [key, value] : record.fields) {
                        if (ascii_fold(key).find(needle) != std::string::npos ||
                            ascii_fold(value).find(needle) != std::string::npos) {
                            return false;
                        }
                    }
                    return true;
                }),
            candidates.end());
    }
    return sort_records(dataset, std::move(candidates),
                        query.sort_field, query.ascending);
}

std::optional<std::string> encode_profile(
    const Dataset& dataset,
    std::string* error) {
    if (!validate_dataset(dataset, error)) return std::nullopt;

    std::string output(kMagic);
    output.push_back('\n');
    const auto row = [&output](std::string_view tag, std::string_view value) {
        output.append(tag);
        output.push_back('\t');
        output.append(encode_token(value));
        output.push_back('\n');
    };
    row("D", dataset.id);
    row("N", dataset.name);
    row("X", dataset.description);
    for (const auto& [key, value] : dataset.provenance) {
        output.append("P\t");
        output.append(encode_token(key));
        output.push_back('\t');
        output.append(encode_token(value));
        output.push_back('\n');
    }

    std::vector<FieldDefinition> schema = dataset.schema;
    std::sort(schema.begin(), schema.end(),
        [](const FieldDefinition& a, const FieldDefinition& b) {
            return a.name < b.name;
        });
    for (const auto& field : schema) {
        output.append("S\t");
        output.append(encode_token(field.name));
        output.push_back('\t');
        output.append(type_name(field.type));
        output.push_back('\t');
        output.push_back(field.required ? '1' : '0');
        output.push_back('\n');
    }

    std::vector<const Record*> records;
    records.reserve(dataset.records.size());
    for (const auto& record : dataset.records) records.push_back(&record);
    std::sort(records.begin(), records.end(),
        [](const Record* a, const Record* b) { return a->id < b->id; });
    for (const Record* record : records) {
        row("R", record->id);
        for (const auto& [key, value] : record->fields) {
            output.append("V\t");
            output.append(encode_token(key));
            output.push_back('\t');
            output.append(encode_token(value));
            output.push_back('\n');
        }
    }
    clear_error(error);
    return output;
}

std::optional<Dataset> decode_profile(
    std::string_view profile,
    std::string* error) {
    if (profile.size() <= kMagic.size() ||
        profile.substr(0, kMagic.size()) != kMagic ||
        profile[kMagic.size()] != '\n' || profile.back() != '\n') {
        fail(error, "profile header or final newline is invalid");
        return std::nullopt;
    }

    Dataset dataset;
    int phase = 0;
    std::optional<Record> active_record;
    std::size_t position = kMagic.size() + 1;
    while (position < profile.size()) {
        const std::size_t end = profile.find('\n', position);
        if (end == std::string_view::npos || end == position) {
            fail(error, "profile contains an empty or unterminated row");
            return std::nullopt;
        }
        const auto parts = split_tabs(profile.substr(position, end - position));
        position = end + 1;
        const std::string_view tag = parts.front();

        if (tag == "D" || tag == "N" || tag == "X" || tag == "R") {
            if (parts.size() != 2) {
                fail(error, "profile row has the wrong number of columns");
                return std::nullopt;
            }
            std::string value;
            if (!read_token(parts[1], &value, error)) return std::nullopt;
            if (tag == "D" && phase == 0) {
                dataset.id = std::move(value);
                phase = 1;
            } else if (tag == "N" && phase == 1) {
                dataset.name = std::move(value);
                phase = 2;
            } else if (tag == "X" && phase == 2) {
                dataset.description = std::move(value);
                phase = 3;
            } else if (tag == "R" && phase >= 3 && phase <= 5) {
                if (active_record) {
                    dataset.records.push_back(std::move(*active_record));
                }
                active_record = Record{std::move(value), {}};
                phase = 5;
            } else {
                fail(error, "profile rows are out of order or duplicated");
                return std::nullopt;
            }
        } else if (tag == "P") {
            if (phase != 3 || parts.size() != 3) {
                fail(error, "provenance row is out of order or malformed");
                return std::nullopt;
            }
            std::string key;
            std::string value;
            if (!read_token(parts[1], &key, error) ||
                !read_token(parts[2], &value, error)) return std::nullopt;
            if (!dataset.provenance.emplace(std::move(key), std::move(value)).second) {
                fail(error, "profile contains duplicate provenance");
                return std::nullopt;
            }
        } else if (tag == "S") {
            if ((phase != 3 && phase != 4) || parts.size() != 4 ||
                (parts[3] != "0" && parts[3] != "1")) {
                fail(error, "schema row is out of order or malformed");
                return std::nullopt;
            }
            std::string name;
            if (!read_token(parts[1], &name, error)) return std::nullopt;
            const auto type = parse_type(parts[2]);
            if (!type) {
                fail(error, "schema row has an unknown field type");
                return std::nullopt;
            }
            dataset.schema.push_back(FieldDefinition{
                std::move(name), *type, parts[3] == "1"});
            phase = 4;
        } else if (tag == "V") {
            if (phase != 5 || !active_record || parts.size() != 3) {
                fail(error, "value row has no record or is malformed");
                return std::nullopt;
            }
            std::string key;
            std::string value;
            if (!read_token(parts[1], &key, error) ||
                !read_token(parts[2], &value, error)) return std::nullopt;
            if (!active_record->fields.emplace(
                    std::move(key), std::move(value)).second) {
                fail(error, "record contains a duplicate field value");
                return std::nullopt;
            }
        } else {
            fail(error, "profile contains an unknown row type");
            return std::nullopt;
        }
    }

    if (active_record) dataset.records.push_back(std::move(*active_record));
    if (phase < 3) {
        fail(error, "profile is missing required header rows");
        return std::nullopt;
    }
    if (!validate_dataset(dataset, error)) return std::nullopt;
    clear_error(error);
    return dataset;
}

bool Registry::add_dataset(Dataset dataset, std::string* error) {
    if (!validate_dataset(dataset, error)) return false;
    const std::string id = dataset.id;
    if (!datasets_.emplace(id, std::move(dataset)).second) {
        return fail(error, "dataset id is already registered");
    }
    clear_error(error);
    return true;
}

bool Registry::import_profile(std::string_view profile, std::string* error) {
    auto dataset = decode_profile(profile, error);
    return dataset && add_dataset(std::move(*dataset), error);
}

std::optional<std::string> Registry::export_profile(
    std::string_view dataset_id,
    std::string* error) const {
    const Dataset* dataset = find_dataset(dataset_id);
    if (dataset == nullptr) {
        fail(error, "dataset id is not registered");
        return std::nullopt;
    }
    return encode_profile(*dataset, error);
}

const Dataset* Registry::find_dataset(std::string_view dataset_id) const {
    const auto found = datasets_.find(dataset_id);
    return found == datasets_.end() ? nullptr : &found->second;
}

std::optional<Manifest> Registry::manifest(std::string_view dataset_id) const {
    const Dataset* dataset = find_dataset(dataset_id);
    if (dataset == nullptr) return std::nullopt;
    const auto source = dataset->provenance.find("source");
    return Manifest{dataset->id, dataset->name, "1",
                    source->second, true, dataset->records.size(),
                    dataset->provenance};
}

std::vector<Manifest> Registry::manifests() const {
    std::vector<Manifest> result;
    result.reserve(datasets_.size());
    for (const auto& [id, dataset] : datasets_) {
        (void)id;
        result.push_back(*manifest(dataset.id));
    }
    return result;
}

bool Registry::add_preset(Preset preset, std::string* error) {
    if (!validate_preset(preset, error)) return false;
    const std::string id = preset.id;
    if (!presets_.emplace(id, std::move(preset)).second) {
        return fail(error, "preset id is already registered");
    }
    clear_error(error);
    return true;
}

std::optional<Preset> Registry::find_preset(std::string_view preset_id) const {
    const auto found = presets_.find(preset_id);
    if (found == presets_.end()) return std::nullopt;
    return found->second;
}

std::vector<Preset> Registry::presets() const {
    std::vector<Preset> result;
    result.reserve(presets_.size());
    for (const auto& [id, preset] : presets_) {
        (void)id;
        result.push_back(preset);
    }
    return result;
}

}  // namespace lumen::setdata
