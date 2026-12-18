#include "lumen/testdata/testdata.hpp"

#include <iostream>
#include <string>
#include <string_view>

namespace {

int check_count = 0;
int failure_count = 0;

void check(bool passed, std::string_view expression)
{
    ++check_count;
    if (!passed) {
        ++failure_count;
        std::cerr << "FAIL: " << expression << '\n';
    }
}

#define CHECK(expression) check(static_cast<bool>(expression), #expression)

void test_profile_codec()
{
    using namespace lumen::testdata;

    Profile profile;
    CHECK(set_value(profile, "a", "plain"));
    CHECK(set_value(profile, "b", "tab\tline\n"));
    CHECK(set_value(profile, "c", "path\\file"));
    CHECK(!set_value(profile, "", "invalid"));
    CHECK(profile.size() == 3U);

    const auto value = get_value(profile, std::string_view("a"));
    CHECK(value.has_value() && *value == "plain");
    CHECK(!get_value(profile, "missing").has_value());

    const std::string expected =
        "LUMEN-PROFILE/1\n"
        "a\tplain\n"
        "b\ttab\\tline\\n\n"
        "c\tpath\\\\file\n";

    std::string error;
    const auto encoded = encode_profile(profile, &error);
    CHECK(encoded.has_value());
    CHECK(encoded.has_value() && *encoded == expected);
    CHECK(error.empty());

    const auto decoded = decode_profile(expected, &error);
    CHECK(decoded.has_value());
    CHECK(decoded.has_value() && *decoded == profile);
    CHECK(error.empty());

    const auto exported = export_profile(profile);
    CHECK(exported.has_value() && *exported == expected);
    const auto imported = import_profile(expected);
    CHECK(imported.has_value() && *imported == profile);

    Profile empty_profile;
    const auto empty_encoded = encode_profile(empty_profile);
    CHECK(empty_encoded.has_value());
    CHECK(empty_encoded.has_value() && *empty_encoded == "LUMEN-PROFILE/1\n");
    const auto empty_decoded = decode_profile("LUMEN-PROFILE/1\n");
    CHECK(empty_decoded.has_value());
    CHECK(empty_decoded.has_value() && empty_decoded->empty());

    Profile invalid_profile;
    invalid_profile.emplace("", "value");
    CHECK(!encode_profile(invalid_profile, &error).has_value());
    CHECK(!error.empty());

    CHECK(!decode_profile("wrong-header\n", &error).has_value());
    CHECK(!decode_profile("LUMEN-PROFILE/1\nb\t2\na\t1\n", &error)
               .has_value());
    CHECK(!decode_profile("LUMEN-PROFILE/1\na\t1\na\t2\n", &error)
               .has_value());
    CHECK(!decode_profile("LUMEN-PROFILE/1\nk\ta\\q\n", &error)
               .has_value());
    CHECK(!decode_profile("LUMEN-PROFILE/1\nk\tv", &error).has_value());

    CHECK(erase_value(profile, std::string_view("a")));
    CHECK(!erase_value(profile, std::string_view("missing")));
    CHECK(!get_value(profile, "a").has_value());
}

void test_templates()
{
    using namespace lumen::testdata;

    TemplateRegistry registry;
    ProfileTemplate baseline{
        "baseline", "Baseline", "Stage-safe profile",
        TemplateKind::preset, {{"color", "indigo"}, {"level", "30"}}};
    ProfileTemplate warm{
        "warm", "Warm", "Warm color profile",
        TemplateKind::profile_template, {{"color", "amber"}}};

    std::string error;
    CHECK(registry.add(baseline, &error));
    CHECK(error.empty());
    CHECK(registry.add(warm));
    CHECK(!registry.add(baseline, &error));
    CHECK(registry.size() == 2U);

    const auto* found = registry.find(std::string_view("baseline"));
    CHECK(found != nullptr);
    CHECK(found != nullptr && found->name == "Baseline");
    CHECK(registry.find("missing") == nullptr);

    TemplateQuery value_query;
    value_query.text = "30";
    auto value_matches = registry.search(value_query);
    CHECK(value_matches.size() == 1U);
    CHECK(value_matches.size() == 1U && value_matches[0].id == "baseline");

    TemplateQuery kind_query;
    kind_query.kind = TemplateKind::preset;
    auto kind_matches = registry.search(kind_query);
    CHECK(kind_matches.size() == 1U);
    CHECK(kind_matches.size() == 1U && kind_matches[0].id == "baseline");

    TemplateQuery name_query;
    name_query.sort = SortOrder::name;
    auto name_matches = registry.search(name_query);
    CHECK(name_matches.size() == 2U);
    if (name_matches.size() == 2U) {
        CHECK(name_matches[0].name == "Baseline");
        CHECK(name_matches[1].name == "Warm");
    }
    name_query.ascending = false;
    name_matches = registry.search(name_query);
    CHECK(name_matches.size() == 2U);
    if (name_matches.size() == 2U) {
        CHECK(name_matches[0].name == "Warm");
        CHECK(name_matches[1].name == "Baseline");
    }

    Profile live;
    CHECK(set_value(live, "keep", "yes"));
    CHECK(set_value(live, "level", "90"));
    CHECK(registry.apply("baseline", live, ApplyMode::merge));
    CHECK(get_value(live, "keep") == std::optional<std::string>("yes"));
    CHECK(get_value(live, "level") == std::optional<std::string>("30"));

    CHECK(registry.apply("warm", live, ApplyMode::keep_existing));
    CHECK(get_value(live, "color") == std::optional<std::string>("indigo"));
    CHECK(get_value(live, "level") == std::optional<std::string>("30"));

    CHECK(registry.apply("warm", live, ApplyMode::replace));
    CHECK(live.size() == 1U);
    CHECK(get_value(live, "color") == std::optional<std::string>("amber"));
    CHECK(!get_value(live, "keep").has_value());

    CHECK(!registry.apply("absent", live, ApplyMode::merge, &error));
    CHECK(!error.empty());
    CHECK(registry.erase(std::string_view("warm")));
    CHECK(!registry.erase(std::string_view("absent")));
    CHECK(registry.size() == 1U);
}

void test_suites()
{
    using namespace lumen::testdata;

    SuiteRegistry registry;

    TestSuite core;
    core.id = "core";
    core.name = "Core";
    core.description = "Profile codec checks";
    core.cases.push_back(
        TestCase{"encode", "Profile encoding", "codec", {"profile", "fast"},
                 true});
    core.cases.push_back(
        TestCase{"serial", "Serial fixture", "io", {"serial"}, false});

    TestSuite ui;
    ui.id = "ui";
    ui.name = "User interface";
    ui.description = "Virtual preview";
    ui.cases.push_back(
        TestCase{"preview", "Preview defaults", "visual", {"demo"}, true});

    TestSuite dormant;
    dormant.id = "dormant";
    dormant.name = "Disabled checks";
    dormant.cases.push_back(
        TestCase{"old", "Old fixture", "legacy", {"slow"}, false});

    std::string error;
    CHECK(registry.add(core, &error));
    CHECK(error.empty());
    CHECK(registry.add(ui));
    CHECK(registry.add(dormant));
    CHECK(registry.size() == 3U);

    TestSuite invalid;
    invalid.id = "invalid";
    invalid.name = "Invalid";
    invalid.cases.push_back(TestCase{"same", "First", "unit", {}, true});
    invalid.cases.push_back(TestCase{"same", "Second", "unit", {}, true});
    CHECK(!registry.add(invalid, &error));
    CHECK(registry.size() == 3U);

    CHECK(registry.find(std::string_view("core")) != nullptr);
    CHECK(registry.find("missing") == nullptr);

    SuiteQuery text_query;
    text_query.text = "SERIAL";
    auto matches = registry.search(text_query);
    CHECK(matches.size() == 1U);
    CHECK(matches.size() == 1U && matches[0].id == "core");

    text_query.enabled_only = true;
    matches = registry.search(text_query);
    CHECK(matches.empty());

    SuiteQuery suite_field_query;
    suite_field_query.text = "CORE";
    suite_field_query.enabled_only = true;
    matches = registry.search(suite_field_query);
    CHECK(matches.size() == 1U);
    CHECK(matches.size() == 1U && matches[0].id == "core");

    SuiteQuery tag_query;
    tag_query.required_tags = {"profile", "serial"};
    matches = registry.search(tag_query);
    CHECK(matches.size() == 1U);
    CHECK(matches.size() == 1U && matches[0].id == "core");
    tag_query.enabled_only = true;
    CHECK(registry.search(tag_query).empty());

    SuiteQuery all_query;
    matches = registry.search(all_query);
    CHECK(matches.size() == 3U);
    if (matches.size() == 3U) {
        CHECK(matches[0].id == "core");
        CHECK(matches[1].id == "dormant");
        CHECK(matches[2].id == "ui");
    }

    all_query.sort = SortOrder::name;
    all_query.ascending = false;
    matches = registry.search(all_query);
    CHECK(matches.size() == 3U);
    if (matches.size() == 3U) {
        CHECK(matches[0].id == "ui");
        CHECK(matches[1].id == "dormant");
        CHECK(matches[2].id == "core");
    }

    CHECK(registry.erase(std::string_view("dormant")));
    CHECK(!registry.erase(std::string_view("absent")));
    CHECK(registry.size() == 2U);
}

} // namespace

int main()
{
    test_profile_codec();
    test_templates();
    test_suites();

    if (failure_count == 0) {
        std::cout << "PASS " << check_count << '/' << check_count << '\n';
        return 0;
    }
    std::cout << "FAIL " << (check_count - failure_count) << '/' << check_count
              << '\n';
    return 1;
}
