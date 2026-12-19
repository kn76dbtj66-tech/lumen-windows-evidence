#include "lumen/beatdata/beatdata.hpp"

#include <chrono>
#include <iostream>
#include <string>
#include <string_view>

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                    \
    do {                                                                     \
        ++checks;                                                            \
        if (!(expression)) {                                                 \
            ++failures;                                                      \
            std::cerr << "CHECK FAIL: " << #expression << '\n';              \
        }                                                                    \
    } while (false)

}  // namespace

namespace {
int bench() {
    using namespace lumen::beatdata;
    using Clock = std::chrono::steady_clock;
    for (int n : {1000, 5000}) {
        Catalog catalog;
        std::string err;
        for (int i = 0; i < n; ++i) {
            Profile p;
            p.id = "track-" + std::to_string(i);
            p.title = "Track " + std::to_string(i);
            p.artist = "Artist " + std::to_string(i % 50);
            p.duration_ms = 180000;
            p.grids = {{"grid-main", 90.0 + (i % 60), 4, 0, 0.9,
                        {0, 500, 1000}}};
            p.tags = {"bench", "tag" + std::to_string(i % 17)};
            p.favorite = i % 10 == 0;
            catalog.upsert_profile(std::move(p), &err);
        }
        const auto run = [&](const char* name, auto fn) {
            const auto t0 = Clock::now();
            fn();
            const double ms = std::chrono::duration<double, std::milli>(
                Clock::now() - t0).count();
            std::cout << "BENCH N=" << n << ' ' << name << ' ' << ms
                      << " ms/op\n";
        };
        run("search", [&] {
            Filter f; f.text = "track-99";
            volatile std::size_t x = catalog.search(f).size(); (void)x; });
        run("registry", [&] {
            volatile std::size_t x =
                catalog.search({}, SortBy::registry).size(); (void)x; });
        run("propose", [&] {
            ProfileRequest r; r.purpose = "peak"; r.tags = {"bench"};
            volatile int x = propose_profile(catalog, r).score; (void)x; });
        run("batch", [&] {
            std::vector<std::string> ids;
            for (int i = 0; i < n; i += 10)
                ids.push_back("track-" + std::to_string(i));
            catalog.batch_profiles(ids, "add-tag", "benched", 0, &err); });
        run("report-csv", [&] {
            volatile std::size_t x = catalog.report(1, &err)->size();
            (void)x; });
        std::string exported;
        run("export", [&] { exported = catalog.export_catalog(); });
        run("import", [&] {
            Catalog other;
            ImportResult ir;
            other.import_policy(exported, ImportPolicy::Reject, &ir, &err);
        });
    }
    return 0;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::string_view(argv[1]) == "--bench") return bench();
    using namespace lumen::beatdata;

    Profile profile{
        "track|1",
        "Night ~ Beat",
        "Ada",
        180000,
        {
            {"grid-a", 127.5, 4, -10, 0.8, {20, 493}},
            {"grid-b", 128.0, 4, 0, 0.9, {0, 469, 938}},
        },
        {"house", "late"},
        std::string("bassline\n") + "\xC3\xA9"};

    CHECK(validate(profile));

    std::string encoded;
    CHECK(encode_profile(profile, encoded));
    CHECK(!encoded.empty());

    Profile decoded;
    CHECK(decode_profile(encoded, decoded));
    CHECK(decoded == profile);

    std::string reencoded;
    CHECK(encode_profile(decoded, reencoded));
    CHECK(reencoded == encoded);

    const Profile preserved = decoded;
    CHECK(!decode_profile("LUMEN_BEATDATA/1\nP|broken\n", decoded));
    CHECK(decoded == preserved);

    GridRegistry registry;
    CHECK(registry.add(profile.grids.front()));
    CHECK(registry.size() == 1U);
    CHECK(registry.find("grid-a") != nullptr);
    CHECK(!registry.add(profile.grids.front()));
    CHECK(registry.erase(std::string_view{"grid-a"}));
    CHECK(registry.find("grid-a") == nullptr);

    Catalog catalog;
    CHECK(catalog.import_profile(encoded));
    CHECK(catalog.profile_count() == 1U);

    std::string exported;
    CHECK(catalog.export_profile("track|1", exported));
    CHECK(exported == encoded);

    BeatGridPreset preset{
        "four",
        "Four count",
        120.0,
        4,
        0,
        0.75,
        {"steady"}};
    CHECK(catalog.add_preset(preset));
    CHECK(!catalog.add_preset(preset));
    CHECK(catalog.presets().size() == 1U);
    CHECK(catalog.apply_preset("track|1", "four", "preset-grid"));

    const Profile* updated = catalog.find_profile("track|1");
    CHECK(updated != nullptr);
    CHECK(updated != nullptr && updated->grids.size() == 3U);
    CHECK(updated != nullptr && updated->tags.size() == 3U);

    Filter filter;
    filter.text = "ADA";
    filter.min_duration_ms = 100000U;
    filter.max_duration_ms = 200000U;
    filter.min_bpm = 119.0;
    filter.max_bpm = 121.0;
    const auto filtered = catalog.search(filter);
    CHECK(filtered.size() == 1U);
    CHECK(filtered.front().id == "track|1");

    Profile second{"second", "Alpha", "Other", 90000, {}, {"pop"}, ""};
    CHECK(catalog.upsert_profile(second));
    const auto sorted = catalog.search({}, SortBy::title);
    CHECK(sorted.size() == 2U);
    CHECK(sorted.front().id == "second");

    CHECK(catalog.erase_profile("second"));
    CHECK(catalog.profile_count() == 1U);

    // ---- Depth S22.91 ----
    {
        Catalog depth;
        Profile a{"a", "Alpha", "Ada", 180000,
                  {{"g1", 128.0, 4, 0, 0.9, {0, 469}}},
                  {"house"}, "note a"};
        Profile b{"b", "Beta", "Bo", 200000,
                  {{"g1", 92.0, 4, 10, 0.4, {}}}, {}, ""};
        Profile c{"c", "Alpha", "Ada", 100000, {}, {"house"}, ""};
        CHECK(depth.upsert_profile(a));
        CHECK(depth.upsert_profile(b));
        CHECK(depth.upsert_profile(c));
        CHECK(depth.registry_order().size() == 3U);
        CHECK(depth.move_profile("c", 0));
        CHECK(depth.registry_order().front() == "c");
        CHECK(!depth.move_profile("c", 9));
        CHECK(depth.set_favorite("a", true));
        CHECK(depth.set_note("a", "operator note"));
        CHECK(depth.find_profile("a")->notes == "operator note");
        CHECK(depth.set_tags("b", {"downtempo"}));
        CHECK(!depth.set_tags("b", {"x", "x"}));
        Filter fav; fav.favorites_only = true;
        CHECK(depth.search(fav).size() == 1U);
        Filter any; any.tags_any = {"downtempo", "nope"};
        CHECK(depth.search(any).size() == 1U);
        CHECK(depth.search({}, SortBy::registry).front().id == "c");
        CHECK(depth.search({}, SortBy::favorite).front().id == "a");
        CHECK(depth.duplicate_profile("a", "a-copy"));
        CHECK(!depth.find_profile("a-copy")->locked);
        CHECK(depth.rename_profile("a-copy", "a2"));
        CHECK(!depth.rename_profile("a2", "a"));
        // locked-safe
        CHECK(depth.set_locked("a", true));
        Profile changed = *depth.find_profile("a");
        changed.title = "Changed";
        CHECK(!depth.upsert_profile(changed));
        CHECK(!depth.erase_profile("a"));
        CHECK(!depth.move_profile("a", 0));
        CHECK(!depth.rename_profile("a", "a-new"));
        CHECK(!depth.duplicate_profile("a", "a3"));
        CHECK(!depth.set_favorite("a", false));
        CHECK(!depth.set_note("a", "no"));
        Filter locked; locked.locked_only = true;
        CHECK(depth.search(locked).size() == 1U);
        CHECK(depth.set_locked("a", false));  // explicit unlock
        CHECK(depth.set_locked("a", true));
        // preset/template depth
        CHECK(depth.add_preset({"p1", "Preset One", 120.0, 4, 0, 0.8,
                                {"steady"}}));
        CHECK(depth.add_preset_from_grid("tpl", "From Alpha", "a", "g1"));
        CHECK(depth.find_preset("tpl")->bpm == 128.0);
        CHECK(!depth.add_preset_from_grid("tpl", "Dup", "a", "g1"));
        CHECK(!depth.add_preset_from_grid("tpl2", "No", "a", "missing"));
        CHECK(depth.rename_preset("p1", "Preset Uno"));
        CHECK(depth.duplicate_preset("p1", "p2"));
        CHECK(depth.move_preset("p2", 0));
        CHECK(depth.preset_order().front() == "p2");
        CHECK(depth.set_preset_favorite("p1", true));
        CHECK(depth.set_preset_note("p1", "tpl note"));
        CHECK(depth.set_preset_locked("p1", true));
        BeatGridPreset pchanged = *depth.find_preset("p1");
        pchanged.bpm = 121.0;
        CHECK(!depth.upsert_preset(pchanged));
        CHECK(!depth.erase_preset("p1"));
        CHECK(!depth.rename_preset("p1", "No"));
        CHECK(depth.set_preset_locked("p1", false));
        CHECK(depth.erase_preset("p2"));
        // apply preset to locked profile refused
        CHECK(!depth.apply_preset("a", "p1", "g-new"));
        CHECK(depth.apply_preset("b", "p1", "g-new"));
        // batch counted locked/missing/skipped/dedupe
        auto batch = depth.batch_profiles(
            {"b", "a", "missing", "b"}, "add-tag", "live", 0);
        CHECK(batch.valid && batch.changed == 1U && batch.locked == 1U &&
              batch.missing == 1U && batch.skipped == 1U);
        batch = depth.batch_profiles({"b"}, "add-tag", "live", 0);
        CHECK(batch.skipped == 1U);
        batch = depth.batch_profiles({"b", "c"}, "shift-offset-ms", "", 5);
        CHECK(batch.changed == 1U && batch.skipped == 1U);  // c: no grids
        CHECK(depth.find_profile("b")->grids.front().offset_ms == 15);
        batch = depth.batch_profiles({"b"}, "prefix-title", "[x] ", 0);
        CHECK(batch.changed == 1U);
        batch = depth.batch_profiles({"b"}, "favorite", "", 0);
        CHECK(batch.changed == 1U);
        batch = depth.batch_profiles({"b"}, "lock", "", 0);
        CHECK(batch.changed == 1U && depth.find_profile("b")->locked);
        batch = depth.batch_profiles({"b"}, "lock", "", 0);
        CHECK(batch.skipped == 1U);
        CHECK(depth.set_locked("b", false));
        batch = depth.batch_profiles({"c"}, "remove-tag", "house", 0);
        CHECK(batch.changed == 1U);
        batch = depth.batch_profiles({"c"}, "bogus", "", 0);
        CHECK(!batch.valid);
        batch = depth.batch_profiles({"c"}, "delete", "", 0);
        CHECK(batch.changed == 1U && !depth.find_profile("c"));
        // stats/diagnostics/report
        const BeatStats stats = depth.stats();
        CHECK(stats.profiles == depth.profile_count());
        CHECK(stats.locked == 1U);
        CHECK(stats.issue_count == stats.diagnostics.size());
        CHECK(stats.issue_count > 0U);  // low-confidence/no-markers b grid
        CHECK(depth.favorite_tag_hits({"house"}) == 2U);  // a + a2 copy
        for (int format = 0; format < 3; ++format) {
            const auto report = depth.report(format);
            CHECK(report.has_value() && !report->empty());
            CHECK(report->find("TX OFF") != std::string::npos ||
                  format == 1);
        }
        CHECK(!depth.report(9).has_value());
        CHECK(depth.report(1)->find("id,title,artist") == 0U);
        // catalog codec v2 round-trip meta+order+presets+safety
        const std::string exported = depth.export_catalog();
        CHECK(exported.rfind("LUMEN_BEATDATA/2\nS|noAudioDevice=1|txOff=1\n",
                             0) == 0U);
        Catalog restored;
        CHECK(restored.import_catalog(exported));
        CHECK(restored.export_catalog() == exported);
        CHECK(restored.find_profile("a")->locked);
        CHECK(restored.find_profile("a")->favorite);
        CHECK(restored.registry_order() == depth.registry_order());
        std::string tampered = exported;
        const auto at = tampered.find("txOff=1");
        tampered.replace(at, 7, "txOff=0");
        Catalog guard = depth;
        CHECK(!guard.import_catalog(tampered));
        CHECK(guard.export_catalog() == exported);  // atomic
        CHECK(!guard.import_catalog("garbage"));
        // import policies
        Catalog incoming;
        Profile a_changed = a;
        a_changed.title = "Alpha Imported";
        a_changed.locked = false;
        CHECK(incoming.upsert_profile(a_changed));
        Profile fresh{"fresh", "Fresh", "Cy", 120000,
                      {{"g", 130.0, 4, 0, 0.9, {0}}}, {"new"}, ""};
        CHECK(incoming.upsert_profile(fresh));
        const std::string payload = incoming.export_catalog();
        ImportResult ir;
        Catalog target = depth;
        CHECK(!target.import_policy(payload, ImportPolicy::Reject, &ir));
        CHECK(target.export_catalog() == exported);  // atomic reject
        CHECK(target.import_policy(payload, ImportPolicy::SkipExisting,
                                   &ir));
        CHECK(ir.added == 1U && ir.skipped == 1U);
        CHECK(target.find_profile("a")->title == "Alpha");
        Catalog target2 = depth;
        CHECK(target2.import_policy(payload,
                                    ImportPolicy::ReplaceUnlocked, &ir));
        CHECK(ir.skipped == 1U);  // a locked, never replaced
        CHECK(target2.find_profile("a")->title == "Alpha");
        CHECK(target2.set_locked("a", false));
        CHECK(target2.import_policy(payload,
                                    ImportPolicy::ReplaceUnlocked, &ir));
        CHECK(ir.replaced == 1U);
        CHECK(target2.find_profile("a")->title == "Alpha Imported");
        Catalog target3 = depth;
        CHECK(target3.import_policy(payload, ImportPolicy::RenameIncoming,
                                    &ir));
        CHECK(ir.renamed == 1U && target3.find_profile("a-copy"));
        // v1 single-profile payload through import_policy
        std::string single;
        CHECK(encode_profile(fresh, single));
        Catalog target4;
        CHECK(target4.import_policy(single, ImportPolicy::Reject, &ir));
        CHECK(ir.added == 1U && target4.find_profile("fresh"));
        // AI 6/6 core: propose/preview/teach variant
        ProfileRequest request;
        request.purpose = "peak";
        request.tags = {"house"};
        request.favorite = true;
        const auto proposal = propose_profile(depth, request);
        CHECK(proposal.valid && proposal.score > 0);
        CHECK(proposal.profile.grids.front().bpm == 140.0);
        CHECK(!proposal.profile.grids.front().beat_markers_ms.empty());
        CHECK(proposal.explain.find("output blocked") !=
              std::string::npos);
        CHECK(proposal.explain.find("no audio device") !=
              std::string::npos);
        CHECK(preview_profile(depth, proposal.profile)
                  .find("preview: ok") == 0U);
        CHECK(preview_profile(depth, a).find("duplicate") !=
              std::string::npos);
        TeachFeedback teach;
        teach.rejected = 1;
        teach.rejected_signatures.push_back(
            profile_signature(proposal.profile));
        const auto variant = propose_profile(depth, request, teach);
        CHECK(variant.valid);
        CHECK(variant.profile.grids.front().bpm == 142.0);
        ProfileRequest mystery;
        mystery.purpose = "mystery";
        CHECK(propose_profile(depth, mystery).valid);
    }

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << '/' << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << '/' << checks << '\n';
    return 1;
}
