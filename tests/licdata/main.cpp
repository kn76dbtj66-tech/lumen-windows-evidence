#include "lumen/licdata/licdata.hpp"

#include <array>
#include <iostream>
#include <string>
#include <utility>

using namespace lumen::licdata;

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression) do { \
    ++checks; \
    if (!(expression)) { \
        ++failures; \
        std::cerr << "FAIL line " << __LINE__ << ": " #expression "\n"; \
    } \
} while (false)

LicenseRecord make_record(
    std::string id, std::string component, std::string license) {
    LicenseRecord record;
    record.id = std::move(id);
    record.component = std::move(component);
    record.version = "1";
    record.license = std::move(license);
    return record;
}

} // namespace

int main() {
    Inventory inventory;
    LicenseRecord a = make_record("a", "Alpha", "MIT-local");
    a.notes = "alpha";
    LicenseRecord z = make_record("z", "Fixture", "Local");
    z.notes = "first\tsecond\npath\\tail";
    CHECK(inventory.upsert(z));
    CHECK(inventory.upsert(a));

    const std::string expected_inventory =
        "LUMEN-LICDATA/1\n"
        "R\ta\tAlpha\t1\tMIT-local\t\t\t\talpha\t1\t1\t1\t0\t0\n"
        "R\tz\tFixture\t1\tLocal\t\t\t\tfirst\\tsecond\\npath\\\\tail\t1\t1\t1\t0\t0\n";
    CHECK(export_inventory(inventory) == expected_inventory);

    Inventory round_trip;
    const ImportResult loaded = import_inventory(expected_inventory, round_trip);
    CHECK(loaded.ok && loaded.imported == 2);
    CHECK(round_trip.records() == inventory.records());

    Inventory protected_inventory;
    protected_inventory.upsert(make_record("keep", "Kept", "Local"));
    const ImportResult rejected = import_inventory(
        "LUMEN-LICDATA/1\nR\tbroken\n", protected_inventory);
    CHECK(!rejected.ok);
    CHECK(protected_inventory.find("keep") != nullptr);

    TemplateRegistry templates;
    RecordTemplate empty_template;
    empty_template.id = "local-empty";
    empty_template.name = "Local metadata";
    empty_template.defaults.license = "Local";
    empty_template.defaults.version = "2";
    CHECK(templates.add(empty_template));
    const auto first = templates.instantiate("local-empty", "one");
    const auto second = templates.instantiate("local-empty", "two");
    CHECK(first.has_value() && second.has_value());
    CHECK(first->license == second->license && first->version == second->version);
    CHECK(first->id == "one" && second->id == "two");

    SearchRequest request;
    request.query = "path";
    const auto default_scope = search(inventory, request);
    CHECK(default_scope.size() == 1);
    CHECK(default_scope.front().id == "z");
    request.fields = {SearchField::component};
    CHECK(search(inventory, request).empty());

    Inventory sortable;
    sortable.upsert(make_record("a", "Alpha", "MIT-local"));
    sortable.upsert(make_record("b", "Zulu", "MIT-local"));
    sortable.upsert(make_record("c", "Other", "Local"));
    request = {};
    request.license_filter = "MIT-local";
    request.sort_by = SearchField::component;
    const auto ascending = search(sortable, request);
    CHECK(ascending.size() == 2);
    CHECK(ascending[0].id == "a" && ascending[1].id == "b");
    request.descending = true;
    const auto descending = search(sortable, request);
    CHECK(descending.size() == 2);
    CHECK(descending[0].id == "b" && descending[1].id == "a");

    Inventory target;
    target.upsert(make_record("a", "Old", "MIT-local"));
    target.upsert(make_record("keep", "Keep", "Local"));
    Inventory incoming;
    incoming.upsert(make_record("a", "Updated", "MIT-local"));
    incoming.upsert(make_record("b", "Added", "Local"));
    const ImportResult merged = import_inventory(
        export_inventory(incoming), target, ImportMode::merge);
    CHECK(merged.ok && merged.imported == 2);
    CHECK(target.find("a") != nullptr && target.find("a")->component == "Updated");
    CHECK(target.find("keep") != nullptr);
    CHECK(target.find("b") != nullptr);

    ComplianceProfile profile;
    profile.name = "team\tlocal";
    profile.require_source_url = true;
    profile.require_commercial_use = true;
    profile.allow_unknown_license = false;
    const std::string expected_profile =
        "LUMEN-LICPROFILE/1\n"
        "name=team\\tlocal\n"
        "require_component=1\n"
        "require_license_identifier=1\n"
        "require_source_url=1\n"
        "require_commercial_use=1\n"
        "require_modification=0\n"
        "require_redistribution=0\n"
        "require_attribution_text=1\n"
        "require_notice_text=1\n"
        "allow_unknown_license=0\n";
    const std::string encoded_profile = encode_profile(profile);
    CHECK(encoded_profile == expected_profile);
    std::string decode_error;
    const auto decoded_profile = decode_profile(encoded_profile, &decode_error);
    CHECK(decoded_profile.has_value() && *decoded_profile == profile);
    CHECK(decode_error.empty());
    CHECK(!decode_profile(
        "LUMEN-LICPROFILE/1\nname=x\n", &decode_error).has_value());

    LicenseRecord compliant = make_record("good", "Lamp", "Local metadata");
    compliant.source_url = "local:source";
    compliant.attribution_required = true;
    compliant.attribution = "Original attribution metadata";
    compliant.notice_required = true;
    compliant.copyright = "Original copyright metadata";
    Inventory compliance_inventory;
    compliance_inventory.upsert(compliant);
    profile.require_modification = true;
    profile.require_redistribution = true;
    CHECK(check_compliance(compliance_inventory, profile).empty());

    LicenseRecord incomplete = compliant;
    incomplete.id = "bad";
    incomplete.component.clear();
    incomplete.license.clear();
    incomplete.source_url.clear();
    incomplete.commercial_use = false;
    incomplete.modification = false;
    incomplete.redistribution = false;
    incomplete.attribution.clear();
    incomplete.copyright.clear();
    compliance_inventory.upsert(incomplete);
    const auto issues = check_compliance(compliance_inventory, profile);
    const std::array<std::string, 8> issue_codes{
        "missing_component", "missing_license", "missing_source",
        "commercial_use_required", "modification_required",
        "redistribution_required", "missing_attribution",
        "missing_copyright_notice"};
    CHECK(issues.size() == issue_codes.size());
    if (issues.size() == issue_codes.size()) {
        for (std::size_t i = 0; i < issue_codes.size(); ++i) {
            CHECK(issues[i].code == issue_codes[i]);
        }
    }

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << "/" << checks << "\n";
        return 0;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks << "\n";
    return 1;
}
