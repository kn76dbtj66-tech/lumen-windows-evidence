#include "lumen/setdata/setdata.hpp"

#include <iostream>
#include <string>

using namespace lumen::setdata;

namespace {

int checks = 0;
int failures = 0;

#define CHECK(condition) do { \
    ++checks; \
    if (!(condition)) { \
        ++failures; \
        std::cerr << "FAIL " << __LINE__ << ": " #condition "\n"; \
    } \
} while (false)

Dataset fixture() {
    Dataset dataset;
    dataset.id = "demo";
    dataset.name = "Fixture";
    dataset.description = "synthetic";
    dataset.provenance = {
        {"created_at", "2026-01-01"},
        {"created_by", "tests"},
        {"mode", "synthetic-demo"},
        {"source", "local-synthetic"},
    };
    dataset.schema = {
        {"rank", ValueType::Integer, false},
        {"label", ValueType::Text, true},
    };
    dataset.records = {
        {"b", {{"label", "Beta"}, {"rank", "2"}}},
        {"a", {{"label", "Alpha"}, {"rank", "1"}}},
    };
    return dataset;
}

}  // namespace

int main() {
    const Dataset dataset = fixture();
    const std::string canonical =
        "LUMEN-SETDATA/1\n"
        "D\tdemo\n"
        "N\tFixture\n"
        "X\tsynthetic\n"
        "P\tcreated_at\t2026-01-01\n"
        "P\tcreated_by\ttests\n"
        "P\tmode\tsynthetic-demo\n"
        "P\tsource\tlocal-synthetic\n"
        "S\tlabel\ttext\t1\n"
        "S\trank\tinteger\t0\n"
        "R\ta\n"
        "V\tlabel\tAlpha\n"
        "V\trank\t1\n"
        "R\tb\n"
        "V\tlabel\tBeta\n"
        "V\trank\t2\n";

    std::string error;
    CHECK(validate_dataset(dataset, &error));
    const auto encoded = encode_profile(dataset, &error);
    CHECK(encoded.has_value());
    CHECK(encoded && *encoded == canonical);

    const auto decoded = decode_profile(canonical, &error);
    CHECK(decoded.has_value());
    CHECK(decoded && decoded->id == "demo");
    CHECK(decoded && decoded->records.size() == 2);
    CHECK(decoded && decoded->records.front().id == "a");
    CHECK(decoded && decoded->schema.front().name == "label");

    const auto found = search_records(dataset, "alpha");
    CHECK(found.size() == 1);
    CHECK(found.front().id == "a");

    const auto filtered = filter_records(dataset, {{"rank", "2"}});
    CHECK(filtered.size() == 1);
    CHECK(filtered.front().id == "b");

    const auto sorted = sort_records(dataset, dataset.records, "rank", false);
    CHECK(sorted.size() == 2);
    CHECK(sorted.front().id == "b");

    const auto queried = query_records(
        dataset, Query{"alpha", {}, "rank", true});
    CHECK(queried.size() == 1);
    CHECK(queried.front().id == "a");

    Registry registry;
    CHECK(registry.add_dataset(dataset, &error));
    const auto manifest = registry.manifest("demo");
    CHECK(manifest.has_value());
    CHECK(manifest && manifest->synthetic && manifest->record_count == 2);
    CHECK(manifest && manifest->source == "local-synthetic");
    const auto exported = registry.export_profile("demo", &error);
    CHECK(exported && *exported == canonical);
    CHECK(!registry.import_profile(canonical, &error));

    Registry imported;
    CHECK(imported.import_profile(canonical, &error));
    CHECK(imported.find_dataset("demo") != nullptr);
    CHECK(!imported.import_profile(canonical + "unknown\n", &error));

    Preset preset;
    preset.id = "basic";
    preset.name = "Basic";
    preset.schema = {
        {"label", ValueType::Text, true},
        {"rank", ValueType::Integer, false},
    };
    preset.defaults = {{"label", "New"}, {"rank", "3"}};
    CHECK(registry.add_preset(preset, &error));
    CHECK(registry.find_preset("basic").has_value());
    const auto record = instantiate(
        preset, "new-record", StringMap{{"label", "Edited"}}, &error);
    CHECK(record.has_value());
    CHECK(record && record->fields.at("label") == "Edited");
    CHECK(record && record->fields.at("rank") == "3");

    Dataset invalid = dataset;
    invalid.provenance["source"] = "remote";
    CHECK(!validate_dataset(invalid, &error));

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << "/" << checks << "\n";
        return 0;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks << "\n";
    return 1;
}
