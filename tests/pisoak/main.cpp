#include "lumen/pisoak/pisoak.hpp"

#include <cmath>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>

using namespace lumen::pisoak;

int main() {
    int checks = 0;
    int failures = 0;
#define CHECK(expression)                                                        \
    do {                                                                         \
        ++checks;                                                                \
        if (!(expression)) {                                                     \
            ++failures;                                                          \
            std::cerr << "FAIL line " << __LINE__ << ": " #expression "\n";     \
        }                                                                        \
    } while (false)

    const auto available_presets = presets();
    CHECK(available_presets.size() == 3);
    const Profile profile = available_presets.front();
    CHECK(valid_profile(profile));
    CHECK(!valid_profile(Profile{"bad", 1, 1, 25.0, 82.0, {85.0, 60.0, 75.0}}));

    const std::string encoded = encode_profile(profile);
    CHECK(encoded ==
          "ambient_c=25;duration_minutes=120;interval_minutes=5;name=Grand%20Chief;"
          "target_c=82;threshold_max_rise_c=60;threshold_max_temp_c=85;"
          "threshold_warning_c=75");
    const auto decoded = decode_profile(encoded);
    CHECK(decoded.has_value());
    CHECK(decoded && *decoded == profile);
    CHECK(!decode_profile(encoded + ";name=duplicate").has_value());

    Profile escaped = profile;
    escaped.name = "Pi; % lab";
    CHECK(encode_profile(escaped).find("name=Pi%3B%20%25%20lab;") !=
          std::string::npos);
    const auto escaped_roundtrip = decode_profile(encode_profile(escaped));
    CHECK(escaped_roundtrip && *escaped_roundtrip == escaped);

    const auto series = make_thermal_series(profile);
    CHECK(series.size() == 25);
    CHECK((series.front() == ThermalSample{0, 25.0}));
    CHECK((series.back() == ThermalSample{120, 25.0}));
    CHECK(make_thermal_series(profile) == series);

    const auto thermal = check_thermal(series, profile.thresholds);
    CHECK(thermal.valid);
    CHECK(thermal.passed);
    CHECK(thermal.sample_count == 25);
    CHECK(std::abs(thermal.peak_c - 82.0) < 1e-9);
    CHECK(thermal.peak_minute == 30);
    CHECK(std::abs(thermal.rise_c - 57.0) < 1e-9);
    CHECK(thermal.warnings.size() == 1);
    CHECK(thermal.violations.empty());

    const auto strict = check_thermal(series, Thresholds{81.0, 50.0, 75.0});
    CHECK(strict.valid);
    CHECK(!strict.passed);
    CHECK(strict.violations.size() == 2);
    CHECK(!check_thermal({}, profile.thresholds).valid);
    auto unordered = series;
    std::swap(unordered[0], unordered[1]);
    CHECK(!check_thermal(unordered, profile.thresholds).valid);

    const auto template_list = templates();
    CHECK(template_list.size() == 3);
    CHECK(!create_campaign_from_template("x", "missing").has_value());
    auto created = create_campaign_from_template("gc-a", "grand-chief-pi5");
    CHECK(created.has_value());
    Campaign first = *created;
    CHECK(first.profile == profile);
    CHECK(valid_campaign(first));

    Campaign copied = first;
    copied.id = "gc-b";
    copied.name = "Grand Chief Spare";
    CHECK(copied.profile == first.profile);
    CHECK(copied.notes == first.notes);
    Campaign custom = copied;
    custom.id = "custom";
    custom.name = "Target bench";
    Campaign quick = *create_campaign_from_template("quick", "quick-check");

    CampaignRegistry registry;
    CHECK(registry.upsert(first));
    CHECK(registry.upsert(copied));
    CHECK(registry.upsert(custom));
    CHECK(registry.upsert(quick));
    CHECK(registry.size() == 4);
    CHECK(registry.find("gc-a").has_value());
    CHECK(!registry.find("absent").has_value());

    SearchFilter all_scope;
    all_scope.query = "grand chief";
    CHECK(registry.search(all_scope).size() == 3);
    SearchFilter name_scope = all_scope;
    name_scope.scope = SearchScope::Name;
    CHECK(registry.search(name_scope).size() == 2);
    name_scope.scope = SearchScope::Profile;
    CHECK(registry.search(name_scope).size() == 3);

    SearchFilter by_duration;
    by_duration.sort = SortKey::Duration;
    const auto sorted = registry.search(by_duration);
    CHECK(sorted.size() == 4);
    CHECK(sorted.front().id == "quick");
    CHECK(sorted.back().id == "gc-b");

    SearchFilter constrained;
    constrained.minimum_duration_minutes = 50;
    constrained.maximum_duration_minutes = 100;
    constrained.maximum_target_c = 80.0;
    constrained.sort = SortKey::Id;
    const auto filtered = registry.search(constrained);
    CHECK(filtered.size() == 1);
    CHECK(filtered.front().id == "quick");

    const auto rendered = render_report(first, thermal);
    CHECK(rendered.find("Status: PASS") != std::string::npos);
    CHECK(rendered.find("Peak: 82.00 C @ 30 min") != std::string::npos);
    CHECK(rendered.find("Warnings:\n - Warning temperature threshold exceeded.") !=
          std::string::npos);

    Campaign canonical = first;
    canonical.id = "a";
    canonical.name = "A";
    canonical.notes.clear();
    CampaignRegistry canonical_registry;
    CHECK(canonical_registry.upsert(canonical));
    const std::string expected_export =
        "campaign\ta\tA\t\tambient_c=25;duration_minutes=120;interval_minutes=5;"
        "name=Grand%20Chief;target_c=82;threshold_max_rise_c=60;"
        "threshold_max_temp_c=85;threshold_warning_c=75\n";
    CHECK(canonical_registry.export_text() == expected_export);

    CampaignRegistry source;
    CHECK(source.upsert(first));
    CHECK(source.upsert(copied));
    CHECK(source.upsert(custom));
    CHECK(source.upsert(quick));
    const std::string exported = source.export_text();

    CampaignRegistry merged;
    Campaign keep = first;
    keep.id = "keep";
    keep.name = "Keep";
    Campaign old = first;
    old.name = "Old name";
    CHECK(merged.upsert(keep));
    CHECK(merged.upsert(old));
    std::string error;
    CHECK(merged.import_text(exported, ImportMode::Merge, &error));
    CHECK(error.empty());
    CHECK(merged.size() == 5);
    CHECK(merged.find("gc-a")->name == first.name);
    CHECK(merged.find("keep").has_value());
    CHECK(merged.import_text(exported, ImportMode::Replace, &error));
    CHECK(merged.size() == 4);
    CHECK(!merged.find("keep").has_value());
    const std::string before_bad_import = merged.export_text();
    CHECK(!merged.import_text("bad\n", ImportMode::Replace, &error));
    CHECK(!error.empty());
    CHECK(merged.export_text() == before_bad_import);

    const std::string_view erase_id = "gc-b";
    CHECK(merged.erase(erase_id));
    CHECK(!merged.find("gc-b").has_value());

#undef CHECK
    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks << '\n';
    return 1;
}
