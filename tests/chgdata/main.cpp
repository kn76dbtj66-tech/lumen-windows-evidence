#include "lumen/chgdata/chgdata.hpp"

#include <iostream>
#include <string>
#include <string_view>
#include <vector>

using namespace lumen::chgdata;

int main() {
    int checks = 0;
#define CHECK(condition)                                                        \
    do {                                                                        \
        ++checks;                                                               \
        if (!(condition)) {                                                     \
            std::cerr << "CHECK FAIL " << #condition << " at line " << __LINE__ \
                      << '\n';                                                  \
            return 1;                                                           \
        }                                                                       \
    } while (false)

    ChangelogEntry first{
        "a", "1.0", "2026-01-01", ChangeKind::Added,
        "Start", "core feature", false, {"core"}, {}};
    ChangelogEntry second{
        "b", "1.0", "2026-01-02", ChangeKind::Fixed,
        "Fix\tlabel", "slash\\ path\nok", true, {"ui", "core"}, {"https://x"}};

    Registry registry;
    std::string error;
    CHECK(registry.upsert(first, &error));
    CHECK(error.empty());
    CHECK(registry.upsert(second));
    CHECK(registry.all().size() == 2);
    CHECK(registry.find(std::string_view{"b"}) != nullptr);
    CHECK(registry.find("missing") == nullptr);

    const std::string expected =
        "LUMEN-CHGDATA/1\n"
        "E\ta\t1.0\t2026-01-01\tadded\tStart\tcore feature\t0\t1\tcore\t0\n"
        "E\tb\t1.0\t2026-01-02\tfixed\tFix\\tlabel\tslash\\\\ path\\nok\t1\t2"
        "\tcore\tui\t1\thttps://x\n";
    CHECK(registry.export_data() == expected);

    Registry round_trip;
    CHECK(round_trip.import_data(expected, ImportMode::Replace, &error));
    CHECK(round_trip.all() == registry.all());
    ChangelogEntry copied = *registry.find("b");
    copied.title = "Changed copy";
    CHECK(registry.find("b")->title == "Fix\tlabel");
    CHECK(copied.tags == registry.find("b")->tags);

    SearchOptions query;
    query.query = "slash";
    auto results = registry.search(query);
    CHECK(results.size() == 1 && results.front().id == "b");
    query.query = "b";
    query.search_title = false;
    query.search_body = false;
    query.search_tags = false;
    CHECK(registry.search(query).empty());
    query.search_id = true;
    CHECK(registry.search(query).size() == 1);
    query = {};
    query.required_tags = {"core"};
    query.sort = SortField::Title;
    results = registry.search(query);
    CHECK(results.size() == 2);
    CHECK(results.front().id == "b" && results.back().id == "a");

    ChangelogEntry updated = second;
    updated.title = "Fix codec";
    Registry incoming;
    CHECK(incoming.upsert(updated));
    ChangelogEntry third{
        "c", "1.0", "2026-01-03", ChangeKind::Added,
        "New panel", "local demo", false, {"ui"}, {}};
    CHECK(incoming.upsert(third));
    CHECK(registry.upsert(ChangelogEntry{
        "local", "0.9", "2025-12-01", ChangeKind::Note,
        "Local note", "keep me", false, {}, {}}));
    CHECK(registry.import_data(incoming.export_data(), ImportMode::Merge));
    CHECK(registry.all().size() == 4);
    CHECK(registry.find("a") != nullptr && registry.find("local") != nullptr);
    CHECK(registry.find("b")->title == "Fix codec");
    const std::string before_bad_import = registry.export_data();
    CHECK(!registry.import_data("bad", ImportMode::Replace, &error));
    CHECK(registry.export_data() == before_bad_import);

    Registry replaced;
    CHECK(replaced.upsert(first));
    CHECK(replaced.import_data(incoming.export_data(), ImportMode::Replace));
    CHECK(replaced.all().size() == 2);
    CHECK(replaced.find("a") == nullptr && replaced.find("c") != nullptr);

    Profile profile;
    profile.name = "base";
    profile.search.query = "A\tB";
    const std::string encoded_profile =
        "LUMEN-CHGPROFILE/1\n"
        "P\tbase\tA\\tB\t0\t1\t1\t1\t0\tdate\t0\t\t\t0\t0\t0\n";
    CHECK(encode_profile(profile) == encoded_profile);
    Profile decoded_profile;
    CHECK(decode_profile(encoded_profile, decoded_profile, &error));
    CHECK(decoded_profile.name == "base");
    CHECK(decoded_profile.search.query == "A\tB");
    CHECK(decoded_profile.search.search_title);
    CHECK(decoded_profile.search.search_body);
    CHECK(decoded_profile.search.search_tags);
    CHECK(!decoded_profile.search.search_id);
    CHECK(encode_profile(decoded_profile) == encoded_profile);

    PresetLibrary presets;
    CHECK(presets.put(decoded_profile));
    CHECK(presets.find("base") != nullptr);
    CHECK(presets.names().size() == 1);
    CHECK(presets.erase("base"));
    CHECK(presets.find("base") == nullptr);

    TemplateLibrary templates;
    ChangelogEntry prototype{
        "prototype", "0.0.0", "", ChangeKind::Note,
        "Template title", "Template body", false, {"z", "a"}, {}};
    CHECK(templates.put("note", prototype));
    const auto instance = templates.instantiate(
        "note", "new-id", "2.0", "2026-01-04");
    CHECK(instance.has_value());
    CHECK(instance->id == "new-id" && instance->version == "2.0");
    CHECK(instance->date == "2026-01-04");
    CHECK(instance->tags == std::vector<std::string>({"a", "z"}));
    CHECK(templates.instantiate("missing", "new-id") == std::nullopt);
    CHECK(prototype.id == "prototype" && prototype.tags.front() == "z");

    const std::string notes = render_release_notes(incoming.all(), "1.0");
    CHECK(notes.find("## Added") != std::string::npos);
    CHECK(notes.find("## Fixed") != std::string::npos);
    CHECK(notes.find("Fix codec") != std::string::npos);
    CHECK(notes.find("<br>") != std::string::npos);
    CHECK(render_release_notes(incoming.all(), "9.9") ==
          "# Release notes — 9\\.9\n\n_No changes._\n");

    CHECK(registry.erase(std::string_view{"local"}));
    CHECK(registry.find("local") == nullptr);

    std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
    return 0;
}
