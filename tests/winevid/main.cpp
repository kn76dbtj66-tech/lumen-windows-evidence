#include "lumen/winevid/winevid.hpp"

#include <iostream>
#include <string>
#include <utility>

using namespace lumen::winevid;

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (!(expression)) {                                                  \
            ++failures;                                                       \
            std::cerr << "FAIL line " << __LINE__ << ": " #expression "\n";   \
        }                                                                     \
    } while (false)

Evidence good_evidence() {
    Evidence evidence;
    evidence.build_kind = BuildKind::msvc;
    evidence.platform = "windows";
    evidence.build_succeeded = true;
    evidence.build_ref = "build-1";
    evidence.run_succeeded = true;
    evidence.run_ref = "run-1";
    evidence.artifact_format = "PE";
    evidence.artifact_hash = std::string(64, 'a');
    evidence.preset = "win";
    evidence.tests_passed = 3;
    evidence.tests_total = 3;
    return evidence;
}

Feature make_feature(std::string id, std::string name,
                     Status status = Status::planned) {
    Feature feature;
    feature.id = std::move(id);
    feature.name = std::move(name);
    feature.status = status;
    return feature;
}

void test_registry_and_search() {
    Registry registry;
    Feature a = make_feature("b", "Shared", Status::implemented);
    a.platform = "windows";
    a.preset = "fast";
    a.tags.insert("beam-color");
    Feature b = make_feature("a", "Shared", Status::partial);
    b.platform = "windows";
    b.preset = "slow";
    b.tags.insert("focus");
    Feature c = make_feature("c", "Other", Status::partial);
    c.platform = "linux";
    c.tags.insert("beam-color");

    CHECK(registry.upsert_feature(a));
    CHECK(registry.upsert_feature(b));
    CHECK(registry.upsert_feature(c));
    CHECK(!registry.upsert_feature(make_feature("", "Invalid")));
    CHECK(registry.find_feature("b") != nullptr);
    CHECK(registry.find_feature("missing") == nullptr);

    Query text_query;
    text_query.text = "COLOR";
    const auto text_matches = registry.search(text_query);
    CHECK(text_matches.size() == 2);

    Query filtered;
    filtered.status = Status::partial;
    filtered.platform = "WINDOWS";
    filtered.preset = "slow";
    filtered.tag = "FOCUS";
    const auto filtered_matches = registry.search(filtered);
    CHECK(filtered_matches.size() == 1);
    CHECK(filtered_matches.front().id == "a");

    Query sorted;
    sorted.sort = SortKey::name;
    sorted.descending = true;
    const auto sorted_matches = registry.search(sorted);
    CHECK(sorted_matches.size() == 3);
    CHECK(sorted_matches[0].id == "a");
    CHECK(sorted_matches[1].id == "b");
    CHECK(sorted_matches[2].id == "c");

    CHECK(registry.erase_feature("b"));
    CHECK(!registry.erase_feature("b"));
}

void test_presets_templates_and_copy() {
    Registry registry;
    CHECK(registry.upsert_preset(
        Preset{"win", BuildKind::mingw, "windows", 3}));
    FeatureTemplate feature_template;
    feature_template.name = "starter";
    feature_template.summary = "New feature";
    feature_template.preset = "win";
    feature_template.tags.insert("lighting");
    feature_template.tags.insert("visual");
    CHECK(registry.upsert_template(feature_template));
    CHECK(registry.apply_template("new-id", "starter", "New Feature"));

    const Feature* created = registry.find_feature("new-id");
    CHECK(created != nullptr);
    CHECK(created->status == Status::planned);
    CHECK(created->tags.count("lighting") == 1);
    CHECK(!registry.apply_template("new-id", "starter"));
    CHECK(!registry.apply_template("bad-id", "missing"));

    Feature copy = *created;
    copy.name = "Edited";
    copy.tags.insert("copy-only");
    copy.evidence.push_back(good_evidence());
    CHECK(created->name == "New Feature");
    CHECK(created->tags.count("copy-only") == 0);
    CHECK(created->evidence.empty());

    CHECK(registry.upsert_preset(
        Preset{"slow", BuildKind::ci, "windows", 1}));
    CHECK(registry.apply_preset("new-id", "slow"));
    CHECK(registry.find_feature("new-id")->preset == "slow");
    CHECK(!registry.apply_preset("new-id", "absent"));
    CHECK(registry.add_evidence("new-id", good_evidence()));
    CHECK(!registry.add_evidence("new-id", good_evidence()));
}

void test_merge() {
    Registry local;
    Registry incoming;
    CHECK(local.upsert_preset(
        Preset{"shared", BuildKind::mingw, "windows", 1}));
    CHECK(incoming.upsert_preset(
        Preset{"shared", BuildKind::msvc, "windows", 2}));

    Feature original = make_feature("same", "Local", Status::partial);
    original.tags.insert("old");
    original.evidence.push_back(good_evidence());
    CHECK(local.upsert_feature(original));

    Feature update = original;
    update.name = "Incoming";
    update.status = Status::implemented;
    update.tags.insert("new");
    Evidence second = good_evidence();
    second.run_ref = "run-2";
    update.evidence.push_back(second);
    CHECK(incoming.upsert_feature(update));

    local.merge(incoming);
    const Feature* merged = local.find_feature("same");
    CHECK(merged != nullptr);
    CHECK(merged->name == "Incoming");
    CHECK(merged->status == Status::implemented);
    CHECK(merged->tags.count("old") == 1);
    CHECK(merged->tags.count("new") == 1);
    CHECK(merged->evidence.size() == 2);
    CHECK(local.presets().at("shared").build_kind == BuildKind::msvc);
    local.merge(incoming);
    CHECK(local.find_feature("same")->evidence.size() == 2);
}

void test_gate() {
    Registry registry;
    Feature feature = make_feature("fixture", "Fixture", Status::implemented);
    feature.platform = "linux";
    Evidence compile_only = good_evidence();
    compile_only.run_succeeded = false;
    compile_only.run_ref.clear();
    feature.evidence.push_back(compile_only);
    CHECK(registry.upsert_feature(feature));

    GateResult denied = evaluate_windows_gate(*registry.find_feature("fixture"));
    CHECK(!denied.eligible);
    CHECK(!denied.evidence_index.has_value());

    CHECK(registry.add_evidence("fixture", good_evidence()));
    GateResult allowed = registry.convert_to_windows("fixture");
    CHECK(allowed.eligible);
    CHECK(allowed.evidence_index.has_value());
    CHECK(registry.find_feature("fixture")->status == Status::verified);
    CHECK(registry.find_feature("fixture")->platform == "windows");

    Feature linux_verified =
        make_feature("linux-verified", "Linux verified", Status::verified);
    linux_verified.platform = "linux";
    linux_verified.evidence.push_back(good_evidence());
    CHECK(registry.upsert_feature(linux_verified));
    CHECK(registry.convert_to_windows("linux-verified").eligible);

    Feature partial = make_feature("partial", "Partial", Status::partial);
    partial.evidence.push_back(good_evidence());
    CHECK(registry.upsert_feature(partial));
    CHECK(!registry.convert_to_windows("partial").eligible);
    CHECK(!registry.convert_to_windows("absent").eligible);
}

void test_encoding_and_import() {
    Registry registry;
    CHECK(registry.upsert_preset(
        Preset{"win", BuildKind::mingw, "windows", 2}));
    FeatureTemplate feature_template;
    feature_template.name = "starter";
    feature_template.summary = "Starter\nfixture";
    feature_template.preset = "win";
    feature_template.tags.insert("z");
    feature_template.tags.insert("alpha|tag");
    CHECK(registry.upsert_template(feature_template));

    Feature feature = make_feature("f|1", "A\\B", Status::implemented);
    feature.preset = "win";
    feature.summary = "Line\nbreak";
    feature.tags.insert("z");
    feature.tags.insert("alpha|tag");
    feature.evidence.push_back(good_evidence());
    CHECK(registry.upsert_feature(feature));

    const std::string expected =
        "WINEVID/1\n"
        "P|win|mingw|windows|2\n"
        "M|starter|Starter\\nfixture|win\n"
        "MT|starter|alpha\\|tag\n"
        "MT|starter|z\n"
        "F|f\\|1|A\\\\B|IMPLEMENTED||win|Line\\nbreak\n"
        "T|f\\|1|alpha\\|tag\n"
        "T|f\\|1|z\n"
        "E|f\\|1|msvc|windows|1|build-1|1|run-1|PE|"
        + std::string(64, 'a') + "|win|3|3\n";

    const std::string encoded = registry.export_text();
    CHECK(encoded == expected);

    Registry decoded;
    std::string error;
    CHECK(decode(encoded, decoded, &error));
    CHECK(error.empty());
    CHECK(decoded.export_text() == encoded);
    CHECK(decoded.find_feature("f|1") != nullptr);
    CHECK(decoded.find_feature("f|1")->name == "A\\B");
    CHECK(decoded.find_feature("f|1")->summary == "Line\nbreak");
    CHECK(decoded.find_feature("f|1")->tags.count("alpha|tag") == 1);
    CHECK(decoded.find_feature("f|1")->evidence.size() == 1);

    Registry imported;
    CHECK(imported.import_text(encoded, &error));
    CHECK(imported.export_text() == encoded);

    Feature literal = make_feature("literal", "Literal");
    literal.summary = "slash-n: \\n";
    CHECK(imported.upsert_feature(literal));
    Registry once;
    CHECK(decode(imported.export_text(), once));
    CHECK(once.find_feature("literal")->summary == "slash-n: \\n");

    const std::string before = once.export_text();
    CHECK(!decode("WINEVID/1\nX|unknown\n", once, &error));
    CHECK(!error.empty());
    CHECK(once.export_text() == before);
}

} // namespace

int main() {
    test_registry_and_search();
    test_presets_templates_and_copy();
    test_merge();
    test_gate();
    test_encoding_and_import();
    std::cout << "CHECK PASS " << checks - failures << "/" << checks << '\n';
    return failures == 0 ? 0 : 1;
}
