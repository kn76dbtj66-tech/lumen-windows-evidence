#include "lumen/provgate/provgate.hpp"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

using namespace lumen::provgate;

namespace {

int checks = 0;
int failures = 0;

#define CHECK(condition)                                                   \
    do {                                                                    \
        ++checks;                                                           \
        if (!(condition)) {                                                 \
            ++failures;                                                     \
            std::cerr << "FAIL line " << __LINE__ << ": " #condition "\n"; \
        }                                                                   \
    } while (false)

Record good_record(std::string id) {
    Record record;
    record.id = std::move(id);
    record.source_url = "https://example.test/video";
    record.author = "Ada";
    record.exact_license = "CC BY 4.0";
    record.license_kind = LicenseKind::cc_by;
    record.license_verified = true;
    record.verification_date = "2026-12-18";
    record.duration_seconds = 3600.0;
    record.category = "music";
    record.download_permitted = true;
    record.download_permission_verified = true;
    record.tags = {"calm", "ambient"};
    return record;
}

bool near(double left, double right) {
    return std::abs(left - right) < 1e-9;
}

} // namespace

int main() {
    Record base = good_record("shared");

    Record beta = base;
    beta.id = "beta";
    beta.category = "visuals";
    beta.duration_seconds = 1800.0;
    beta.tags = {"beta", "calm"};

    Record alpha = base;
    alpha.id = "alpha";
    alpha.duration_seconds = 1800.0;
    alpha.tags = {"ambient", "pulse"};

    Record aardvark = alpha;
    aardvark.id = "aardvark";

    Record claimed = base;
    claimed.id = "claimed";
    claimed.license_verified = false;
    claimed.authorization_claimed = true;
    claimed.duration_seconds = 900.0;

    Record restricted = base;
    restricted.id = "restricted";
    restricted.license_kind = LicenseKind::restricted;
    restricted.duration_seconds = 900.0;

    Record denied = base;
    denied.id = "denied";
    denied.download_permitted = false;
    denied.duration_seconds = 900.0;

    std::vector<Record> fixtures;
    fixtures.push_back(base);
    fixtures.push_back(beta);
    fixtures.push_back(alpha);
    fixtures.push_back(aardvark);
    fixtures.push_back(claimed);
    fixtures.push_back(restricted);
    fixtures.push_back(denied);

    Registry source;
    for (const auto& fixture : fixtures) {
        CHECK(source.insert(fixture));
    }
    CHECK(source.size() == fixtures.size());

    CHECK(evaluate(base).ingestible);
    CHECK(!evaluate(claimed).ingestible);
    CHECK(!evaluate(restricted).ingestible);
    CHECK(!evaluate(denied).ingestible);

    Record permission_unverified = base;
    permission_unverified.download_permission_verified = false;
    permission_unverified.authorization_claimed = true;
    CHECK(!evaluate(permission_unverified).ingestible);

    Record downloaded = base;
    downloaded.ingestion_status = IngestionStatus::downloaded;
    downloaded.sha256 = std::string(64, 'a');
    CHECK(evaluate(downloaded).ingestible);
    downloaded.sha256 = "not-a-hash";
    CHECK(!evaluate(downloaded).ingestible);

    const Statistics totals = source.statistics();
    CHECK(near(totals.total_hours, 3.25));
    CHECK(near(totals.category_hours.at("music"), 2.75));
    CHECK(near(totals.category_hours.at("visuals"), 0.5));

    SearchQuery descending;
    descending.text = "ambient";
    descending.category = "music";
    descending.ingestible = true;
    descending.sort_by = SortField::duration_seconds;
    descending.descending = true;
    const auto matches = source.search(descending);
    CHECK(matches.size() == 3);
    if (matches.size() == 3) {
        CHECK(matches[0].id == "shared");
        CHECK(matches[1].id == "aardvark");
        CHECK(matches[2].id == "alpha");
    }

    SearchQuery tag_search;
    tag_search.text = "pulse";
    tag_search.category = "music";
    tag_search.ingestible = true;
    const auto tag_matches = source.search(tag_search);
    CHECK(tag_matches.size() == 2);
    if (tag_matches.size() == 2) {
        CHECK(tag_matches[0].id == "aardvark");
        CHECK(tag_matches[1].id == "alpha");
    }

    Preset music_preset;
    music_preset.name = "music-only";
    music_preset.query.category = "music";
    CHECK(source.save_preset(music_preset));
    CHECK(source.search_preset("music-only").size() == 6);
    CHECK(source.search_preset("missing").empty());

    Template starter;
    starter.name = "starter";
    starter.category = "music";
    starter.license_kind = LicenseKind::cc_by;
    starter.default_tags = {"template", "ambient", "ambient"};
    CHECK(source.save_template(starter));

    Record incomplete;
    incomplete.id = "new-video";
    incomplete.tags = {"ambient"};
    const auto templated = source.apply_template("starter", incomplete);
    CHECK(templated.has_value());
    if (templated) {
        CHECK(templated->category == "music");
        CHECK(templated->license_kind == LicenseKind::cc_by);
        CHECK(templated->tags.size() == 2);
        CHECK(!evaluate(*templated).ingestible);
    }
    CHECK(!source.apply_template("missing", incomplete).has_value());

    Record wire = good_record("x|1");
    wire.source_url = "https://a/%2F";
    wire.author = "Ada";
    wire.duration_seconds = 3600.5;
    wire.tags = {"z", "a"};

    const std::string expected =
        "LPG1|x%7C1|https%3A%2F%2Fa%2F%252F|Ada|CC%20BY%204.0|cc_by|1|"
        "2026-12-18|3600.5|music|not_started||1|1|0|2%3A1%3Aa1%3Az";
    CHECK(encode(wire) == expected);

    const auto decoded = decode(expected);
    CHECK(decoded.has_value());
    if (decoded) {
        CHECK(decoded->source_url == "https://a/%2F");
        CHECK(decoded->tags.size() == 2);
        CHECK(decoded->tags[0] == "a");
        CHECK(decoded->tags[1] == "z");
        CHECK(encode(*decoded) == expected);
    }
    CHECK(!decode("LPG1|bad").has_value());

    Registry destination;
    Record old_shared = good_record("shared");
    old_shared.author = "Old author";
    Record legacy = good_record("legacy");
    CHECK(destination.insert(old_shared));
    CHECK(destination.insert(legacy));
    CHECK(destination.merge_from(source) == fixtures.size());
    CHECK(destination.size() == fixtures.size() + 1);
    const Record* merged_shared = destination.find("shared");
    CHECK(merged_shared != nullptr);
    if (merged_shared != nullptr) {
        CHECK(merged_shared->author == "Ada");
    }
    CHECK(destination.find("legacy") != nullptr);

    const std::string exported = source.export_all();
    Registry imported;
    CHECK(imported.insert(legacy));
    std::string error;
    CHECK(imported.import_all(exported, ImportMode::replace, &error));
    CHECK(imported.size() == source.size());
    CHECK(imported.export_all() == exported);

    const std::string before_bad_import = imported.export_all();
    CHECK(!imported.import_all("LPG1|bad", ImportMode::replace, &error));
    CHECK(imported.export_all() == before_bad_import);

    const std::string duplicate_payload = encode(base) + "\n" + encode(base);
    CHECK(!imported.import_all(duplicate_payload, ImportMode::replace, &error));
    CHECK(imported.export_all() == before_bad_import);

    std::cout << "CHECK PASS " << (checks - failures) << "/" << checks << '\n';
    return failures == 0 ? 0 : 1;
}
