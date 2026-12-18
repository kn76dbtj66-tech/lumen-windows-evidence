#include "lumen/relgate/relgate.hpp"

#include <algorithm>
#include <iostream>
#include <string>
#include <vector>

using namespace lumen::relgate;

namespace {

int checks = 0;
int failures = 0;

#define CHECK(condition)                                                        \
    do {                                                                        \
        ++checks;                                                               \
        if (!(condition)) {                                                     \
            ++failures;                                                         \
            std::cerr << "CHECK failed at line " << __LINE__ << ": "            \
                      << #condition << '\n';                                    \
        }                                                                       \
    } while (false)

void mark_complete(ReleaseRecord& record) {
    for (auto& item : record.criteria) {
        item.passed = true;
        item.evidence = std::string(criterion_name(item.criterion)) + " evidence";
    }
}

bool contains(const std::vector<Criterion>& values, Criterion criterion) {
    return std::find(values.begin(), values.end(), criterion) != values.end();
}

void test_gate() {
    auto record = make_template("candidate", "Candidate", "1.0.0");
    const auto initial = evaluate(record);
    CHECK(!initial.ready);
    CHECK(initial.failed.size() == required_criteria().size());
    CHECK(initial.passed == 0);

    mark_complete(record);
    const auto complete = evaluate(record);
    CHECK(complete.ready);
    CHECK(complete.passed == required_criteria().size());

    record.criteria.front().evidence = " \t ";
    const auto no_evidence = evaluate(record);
    CHECK(!no_evidence.ready);
    CHECK(contains(no_evidence.missing_evidence, Criterion::Build));

    record.criteria.front().evidence = "build log";
    record.criteria.front().passed = false;
    const auto failed = evaluate(record);
    CHECK(!failed.ready);
    CHECK(contains(failed.failed, Criterion::Build));

    record.criteria.front().passed = true;
    record.criteria.push_back(record.criteria.front());
    const auto duplicate = evaluate(record);
    CHECK(!duplicate.ready);
    CHECK(contains(duplicate.duplicate, Criterion::Build));

    const auto preset = make_preset("windows1");
    CHECK(preset.has_value());
    CHECK(preset && !evaluate(*preset).ready);
    CHECK((preset_names() ==
           std::vector<std::string>{"windows1", "windows1-demo"}));
    CHECK(make_preset("unknown") == std::nullopt);
}

void test_encoding() {
    auto record = make_template("r1", "Candidate\tOne", "1.0");
    record.notes = "line1\nline2";
    record.tags = {"zeta", "alpha"};
    record.criteria = {
        {Criterion::Documentation, true, "docs\nok"},
        {Criterion::Build, true, "build pass"}
    };

    const std::string expected =
        "LUMEN-RELGATE/1\n"
        "R\tr1\tCandidate\\tOne\t1.0\tline1\\nline2\t2\talpha\tzeta\t2"
        "\tbuild\t1\tbuild pass\tdocumentation\t1\tdocs\\nok\n";
    const std::string encoded = encode(record);
    CHECK(encoded == expected);

    std::string error;
    const auto decoded = decode(encoded, &error);
    CHECK(decoded.has_value());
    CHECK(error.empty());
    CHECK(decoded && decoded->id == "r1");
    CHECK(decoded && decoded->name == "Candidate\tOne");
    CHECK(decoded && decoded->notes == "line1\nline2");
    CHECK((decoded && decoded->tags ==
                          std::vector<std::string>{"alpha", "zeta"}));
    CHECK((decoded && decoded->criteria ==
                          std::vector<CriterionRecord>{
                              {Criterion::Build, true, "build pass"},
                              {Criterion::Documentation, true, "docs\nok"}}));

    CHECK(!decode("wrong-header\n", &error).has_value());
    CHECK(!error.empty());
}

void test_registry_search() {
    Registry registry;
    auto first = make_template("a", "Twin", "1.0");
    first.tags = {"shared-tag"};
    mark_complete(first);

    auto second = first;
    second.id = "b";

    auto third = make_template("c", "Zulu", "1.0");
    third.tags = {"shared-tag"};

    CHECK(registry.add(first));
    CHECK(registry.add(second));
    CHECK(registry.add(third));
    CHECK(!registry.add(first));
    CHECK(registry.size() == 3);

    SearchFilter filter;
    filter.text = "SHARED-TAG";
    filter.ready = true;
    filter.sort_by = SortField::Name;
    filter.descending = true;
    const auto ready_matches = registry.search(filter);
    CHECK(ready_matches.size() == 2);
    CHECK(ready_matches[0].id == "a");
    CHECK(ready_matches[1].id == "b");

    filter.ready.reset();
    const auto all_matches = registry.search(filter);
    CHECK(all_matches.size() == 3);
    CHECK(all_matches[0].id == "c");
    CHECK(all_matches[1].id == "a");
    CHECK(all_matches[2].id == "b");

    filter.criterion = Criterion::Documentation;
    filter.tag = "shared-tag";
    const auto filtered = registry.search(filter);
    CHECK(filtered.size() == 3);

    CHECK(registry.evaluate("missing").missing.size() ==
          required_criteria().size());
    CHECK(registry.erase(std::string_view("c")));
    CHECK(!registry.erase("c"));
    CHECK(registry.find("a") != nullptr);
}

void test_merge_and_import() {
    Registry destination;
    Registry source;

    auto original = make_template("same", "Original", "1.0");
    auto replacement = original;
    replacement.name = "Updated";
    auto extra = make_template("extra", "Extra", "2.0");

    CHECK(destination.add(original));
    CHECK(source.add(replacement));
    CHECK(source.add(extra));
    CHECK(destination.merge_from(source));
    CHECK(destination.size() == 2);
    CHECK(destination.find("same") != nullptr);
    CHECK(destination.find("same")->name == "Updated");
    CHECK(destination.find("extra") != nullptr);

    const std::string exported = source.export_text();
    Registry round_trip;
    CHECK(round_trip.import_text(exported));
    CHECK(round_trip.size() == 2);
    CHECK(round_trip.find("same") != nullptr);
    CHECK(round_trip.find("same")->name == "Updated");
    CHECK(round_trip.find("extra") != nullptr);

    auto keep = make_template("keep", "Keep", "0.1");
    CHECK(round_trip.add(keep));
    CHECK(round_trip.import_text(exported, ImportMode::Merge));
    CHECK(round_trip.size() == 3);
    CHECK(round_trip.find("keep") != nullptr);

    CHECK(round_trip.import_text(exported, ImportMode::Replace));
    CHECK(round_trip.size() == 2);
    CHECK(round_trip.find("keep") == nullptr);

    const std::size_t before = round_trip.size();
    std::string error;
    CHECK(!round_trip.import_text("LUMEN-RELGATE/1\nR\tbroken\n",
                                  ImportMode::Merge, &error));
    CHECK(!error.empty());
    CHECK(round_trip.size() == before);
}

} // namespace

int main() {
    test_gate();
    test_encoding();
    test_registry_search();
    test_merge_and_import();

    if (failures == 0) {
        std::cout << "PASS " << checks << '/' << checks << '\n';
        return 0;
    }
    std::cout << "FAIL " << (checks - failures) << '/' << checks << '\n';
    return 1;
}
