#include "lumen/windata/windata.hpp"

#include <iostream>
#include <string>
#include <string_view>
#include <utility>

using namespace lumen::windata;

int main() {
    int checks = 0;
    int passed = 0;
    const auto check = [&checks, &passed](bool condition, const char* label) {
        ++checks;
        if (condition) {
            ++passed;
        } else {
            std::cerr << "CHECK FAIL " << label << '\n';
        }
    };

    Profile profile;
    profile.id = "win-demo";
    profile.name = "Lumen Demo";
    profile.version = "0.1";
    profile.target = "windows-x64";
    profile.configuration = "Release";
    profile.metadata.emplace("zeta", "last");
    profile.metadata.emplace("channel", "demo");
    profile.artifacts.push_back({"z.exe", 9, "b", true});
    profile.artifacts.push_back({"a.msi", 3, "a", true});
    profile.checklist.push_back(
        {"zip", "Archive exists", true, CheckState::passed, "out/zip"});
    profile.checklist.push_back(
        {"sig", "Signature verified", true, CheckState::pending, ""});
    profile.checklist.push_back(
        {"virus", "Defender scan", false, CheckState::failed, "manual"});

    const std::string expected =
        "LUMEN_WINDATA\t1\n"
        "P\twin-demo\tLumen Demo\t0.1\twindows-x64\tRelease\n"
        "M\tchannel\tdemo\n"
        "M\tzeta\tlast\n"
        "A\ta.msi\t3\ta\t1\n"
        "A\tz.exe\t9\tb\t1\n"
        "C\tsig\tSignature verified\t1\tPENDING\t\n"
        "C\tvirus\tDefender scan\t0\tFAILED\tmanual\n"
        "C\tzip\tArchive exists\t1\tPASSED\tout/zip\n";

    const auto encoded = encode_profile(profile);
    check(encoded.has_value(), "profile encodes");
    check(encoded && *encoded == expected, "canonical fixture order");

    const auto decoded = decode_profile(expected);
    Profile canonical = profile;
    canonical.artifacts = {{"a.msi", 3, "a", true}, {"z.exe", 9, "b", true}};
    canonical.checklist = {
        {"sig", "Signature verified", true, CheckState::pending, ""},
        {"virus", "Defender scan", false, CheckState::failed, "manual"},
        {"zip", "Archive exists", true, CheckState::passed, "out/zip"}};
    check(decoded.has_value(), "profile decodes");
    check(decoded && *decoded == canonical, "decode matches canonical profile");
    check(decoded && encode_profile(*decoded) == encoded, "round trip is stable");

    const QASummary qa = summarize(profile.checklist);
    check(qa.required_checks == 2 && qa.passed_required == 1 &&
              qa.missing_required == 1 && qa.failed_required == 0 && !qa.ready,
          "required checklist summary");

    ChecklistRegistry checklist_registry;
    for (const ChecklistItem& item : profile.checklist) {
        check(checklist_registry.upsert(item), "checklist registry upsert");
    }
    check(checklist_registry.find("sig") != nullptr, "checklist registry find");
    check(checklist_registry.search("signature").size() == 1,
          "checklist registry case-insensitive search");
    check(checklist_registry.summary().missing_required == 1,
          "checklist registry summary");
    check(checklist_registry.erase(std::string_view("sig")),
          "checklist registry string-view erase");
    check(checklist_registry.find("sig") == nullptr, "checklist erased");

    PackagingRegistry registry;
    check(registry.upsert(profile), "profile registry upsert");

    SearchQuery query;
    query.text = "last";
    check(registry.search(query).empty(),
          "default search excludes metadata values");
    query.include_metadata = true;
    check(registry.search(query).size() == 1,
          "metadata search opt-in");
    query.text = "z.exe";
    query.include_metadata = false;
    check(registry.search(query).empty(),
          "default search excludes artifact paths");
    query.include_artifacts = true;
    check(registry.search(query).size() == 1,
          "artifact search opt-in");

    Profile second = profile;
    second.id = "a-profile";
    second.name = "Zebra";
    second.target = "linux-x64";
    check(registry.upsert(second), "second profile registry upsert");

    SearchQuery filtered;
    filtered.target = "windows-x64";
    filtered.sort_by = SortBy::name;
    const auto filtered_profiles = registry.search(filtered);
    check(filtered_profiles.size() == 1 && filtered_profiles[0].id == "win-demo",
          "target filter");
    SearchQuery sorted;
    sorted.sort_by = SortBy::name;
    const auto sorted_profiles = registry.search(sorted);
    check(sorted_profiles.size() == 2 &&
              sorted_profiles[0].id == "win-demo" &&
              sorted_profiles[1].id == "a-profile",
          "name sort with id tie-break");

    check(registry.add_template("Windows Release", profile), "template add");
    check(registry.template_names().size() == 1, "template listing");
    check(registry.instantiate_template("Windows Release", "win-copy"),
          "template instantiation");
    check(registry.find("win-copy") != nullptr, "template profile registered");

    const auto exported = registry.export_profile("win-demo");
    PackagingRegistry imported;
    check(exported && imported.import_profile(*exported), "profile export and import");
    check(imported.export_profile("win-demo") == encoded,
          "import export remains canonical");
    const std::string_view erase_id = "win-demo";
    check(imported.erase(erase_id), "profile string-view erase");
    check(imported.find(erase_id) == nullptr, "profile erased");

    check(!decode_profile("bad\n").has_value(), "malformed header rejected");
    std::cout << "CHECK PASS " << passed << '/' << checks << '\n';
    return passed == checks ? 0 : 1;
}
