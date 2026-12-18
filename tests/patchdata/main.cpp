#include "lumen/patchdata/patchdata.hpp"
#include "lumen/patchdata/patchdata_c.h"

#include <cstring>
#include <iostream>
#include <string>
#include <chrono>
#include <cstdio>
#include <vector>

using namespace lumen::patchdata;

namespace {
int checks = 0;
int failures = 0;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (!(expression)) {                                                  \
            ++failures;                                                       \
            std::cerr << "FAIL line " << __LINE__ << ": " << #expression     \
                      << '\n';                                                \
        }                                                                     \
    } while (false)
} // namespace

int bench() {
    // Repeatable perf bench (S07.91): 5000 synthetic entries,
    // budget operation <16 ms @1000 fixtures (ledger perf_budget).
    EntryRegistry registry;
    for (int i = 0; i < 5000; ++i) {
        PatchEntry entry;
        entry.id = "fx-" + std::to_string(i);
        entry.fixture = (i % 3 == 0) ? "Wash fixture" : "Beam fixture";
        entry.profile = (i % 3 == 0) ? "Wash A" : "Beam A";
        entry.universe = static_cast<std::uint16_t>(i / 64 + 1);
        entry.address = static_cast<std::uint16_t>((i % 64) * 8 + 1);
        entry.footprint = 8;
        entry.tags = {"stage", (i % 2 ? "front" : "back")};
        if (!registry.add(entry)) return 2;
    }
    using Clock = std::chrono::steady_clock;
    auto ms = [](Clock::time_point a, Clock::time_point b) {
        return std::chrono::duration<double, std::milli>(b - a).count();
    };
    const int reps = 20;
    SearchQuery query;
    query.text = "wash";
    query.sort = SortKey::Address;
    auto t0 = Clock::now();
    std::size_t hits = 0;
    for (int i = 0; i < reps; ++i) hits += registry.search(query).size();
    auto t1 = Clock::now();
    std::printf("bench search-wash %.3f ms/op hits=%zu\n",
                ms(t0, t1) / reps, hits / reps);
    query.text.clear();
    query.sort = SortKey::Registry;
    t0 = Clock::now();
    for (int i = 0; i < reps; ++i) hits += registry.search(query).size();
    t1 = Clock::now();
    std::printf("bench search-registry-all %.3f ms/op\n", ms(t0, t1) / reps);
    PlacementRequest request{"Wash fixture", "Wash A", 8, 1, {"stage"}};
    t0 = Clock::now();
    int score = 0;
    for (int i = 0; i < reps; ++i) {
        score += propose_placement(registry, request).score;
    }
    t1 = Clock::now();
    std::printf("bench propose %.3f ms/op score=%d\n", ms(t0, t1) / reps,
                score / reps);
    std::vector<std::string> ids;
    for (int i = 0; i < 5000; ++i) ids.push_back("fx-" + std::to_string(i));
    EntryRegistry batch_copy = registry;
    t0 = Clock::now();
    const BatchResult batch =
        batch_copy.batch(ids, "add-tag", "bench", 0);
    t1 = Clock::now();
    std::printf("bench batch-add-tag-5000 %.3f ms changed=%zu\n",
                ms(t0, t1), batch.changed);
    t0 = Clock::now();
    const auto report = registry.report(1);
    t1 = Clock::now();
    std::printf("bench report-csv %.3f ms bytes=%zu\n", ms(t0, t1),
                report.ok ? report.value.size() : 0U);
    EntryRegistry import_target;
    t0 = Clock::now();
    const bool imported =
        report.ok && import_target.import_csv(report.value);
    t1 = Clock::now();
    std::printf("bench import-csv-5000 %.3f ms ok=%d size=%zu\n",
                ms(t0, t1), imported ? 1 : 0, import_target.size());
    return imported && batch.changed == 5000 ? 0 : 1;
}

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--bench") return bench();
    const Profile profile{
        "Wash; \"A\"",
        {{"Dimmer", 1, 255}, {"Red", 2, 0}, {"Blue", 4, 12}}};

    CHECK(profile.footprint() == 4);
    CHECK(validate_profile(profile));
    const auto encoded = encode_profile(profile);
    CHECK(encoded.ok);
    const auto decoded = decode_profile(encoded.value);
    CHECK(decoded.ok);
    CHECK(decoded.value == profile);

    const auto bad_profile = decode_profile(std::string_view("LMPF\1", 5));
    CHECK(!bad_profile.ok);
    Profile duplicate_offsets{"Bad", {{"One", 1, 0}, {"Two", 1, 0}}};
    CHECK(!validate_profile(duplicate_offsets));

    TemplateRegistry templates;
    CHECK(templates.add({"Wash", "Wash fixture", "Wash; \"A\"", 4,
                         {"stage;front", "color\\rig"}}));
    CHECK(!templates.add({"wASH", "Other", "Other", 1, {}}));
    const auto made = templates.instantiate("WASH", "wash-01", 2, 20);
    CHECK(made.ok);
    CHECK(made.value.address == 20);
    CHECK(made.value.tags.size() == 2);
    CHECK(!templates.instantiate("missing", "x", 1, 1).ok);
    CHECK(!templates.instantiate("Wash", "bad", 1, 510).ok);

    EntryRegistry registry;
    const PatchEntry first{"z-01", "Fixture,\n\"A\"", "Wash; \"A\"", 1, 10, 4,
                           {"stage;front", "color\\rig"}};
    const PatchEntry second{"a-01", "Spot", "SpotProfile", 1, 30, 1, {"beam"}};
    CHECK(registry.add(first));
    CHECK(registry.add(second));
    CHECK(registry.size() == 2);
    CHECK(registry.find("z-01") != nullptr);
    CHECK(registry.find("absent") == nullptr);
    CHECK(!registry.add(first));

    const PatchEntry overlap{"overlap", "Other", "Other", 1, 13, 2, {}};
    CHECK(!registry.add(overlap));
    const PatchEntry invalid{"bad", "Bad", "Bad", 1, 512, 2, {}};
    CHECK(!registry.add(invalid));

    SearchQuery query;
    query.text = "fixture";
    query.universe = 1;
    query.sort = SortKey::Address;
    const auto searched = registry.search(query);
    CHECK(searched.size() == 1);
    CHECK(searched.front().id == "z-01");

    query.text.clear();
    query.profile = "spotprofile";
    query.tag = "BEAM";
    CHECK(registry.search(query).size() == 1);

    SearchQuery sorted;
    sorted.sort = SortKey::Id;
    const auto ordered = registry.search(sorted);
    CHECK(ordered.size() == 2);
    CHECK(ordered[0].id == "a-01");
    sorted.descending = true;
    CHECK(registry.search(sorted)[0].id == "z-01");

    const auto csv = export_csv(registry.entries());
    CHECK(csv.ok);
    const auto imported = import_csv(csv.value);
    CHECK(imported.ok);
    CHECK(imported.value == registry.entries());
    const auto csv_again = export_csv(imported.value);
    CHECK(csv_again.ok);
    CHECK(csv_again.value == csv.value);

    EntryRegistry target;
    CHECK(target.add({"existing", "Existing", "P", 1, 30, 1, {}}));
    CHECK(!target.import_csv(csv.value));
    CHECK(target.size() == 1);
    CHECK(target.find("existing") != nullptr);

    CHECK(!import_csv("wrong,header\n").ok);
    CHECK(!import_csv(
               "id,fixture,profile,universe,address,footprint,tags\n"
               "x,F,P,1,512,2,\n")
               .ok);

    CHECK(registry.replace({"z-01", "Fixture 2", "Wash; \"A\"", 1, 40, 4,
                            {"stage"}}));
    CHECK(registry.find("z-01")->address == 40);
    CHECK(registry.erase("z-01"));
    CHECK(!registry.erase("z-01"));
    CHECK(registry.size() == 1);

    // Stateful C ABI (S07.91 UI-core bridge surface).
    lumen_patchdata* handle = lumen_patchdata_create();
    CHECK(handle != nullptr);
    char buf[65536];
    CHECK(lumen_patchdata_state_json(handle, buf, sizeof(buf)) == 1);
    CHECK(std::string(buf).find("\"entryCount\":4") != std::string::npos);
    CHECK(std::string(buf).find("\"demoSeed\":true") != std::string::npos);
    CHECK(std::string(buf).find("\"physicalOutputEnabled\":false") !=
          std::string::npos);
    CHECK(std::string(buf).find("\"codecOk\":true") != std::string::npos);
    CHECK(lumen_patchdata_add_entry(handle, "wash-03", "Wash fixture",
                                    "Wash A", 1, 29, 8, "stage, front") == 1);
    // Overlap guard + duplicate id + out-of-universe footprint.
    CHECK(lumen_patchdata_add_entry(handle, "clash", "Other", "Other", 1, 30,
                                    4, "") == 0);
    CHECK(std::strlen(lumen_patchdata_last_error(handle)) > 0);
    CHECK(lumen_patchdata_add_entry(handle, "wash-03", "Dup", "Wash A", 1,
                                    100, 8, "") == 0);
    CHECK(lumen_patchdata_add_entry(handle, "edge", "Edge", "P", 1, 510, 4,
                                    "") == 0);
    CHECK(lumen_patchdata_replace_entry(handle, "wash-03", "Wash fixture",
                                        "Wash A", 1, 40, 8, "stage") == 1);
    CHECK(lumen_patchdata_replace_entry(handle, "missing", "X", "P", 1, 200,
                                        1, "") == 0);
    CHECK(lumen_patchdata_add_template(handle, "Strobe", "Strobe fixture",
                                       "Strobe 2ch", 2, "fx") == 1);
    CHECK(lumen_patchdata_add_template(handle, "strobe", "Dup", "P", 1,
                                       "") == 0);
    CHECK(lumen_patchdata_instantiate_template(handle, "Strobe", "strobe-01",
                                               2, 10) == 1);
    CHECK(lumen_patchdata_instantiate_template(handle, "nope", "x", 1, 200) ==
          0);
    CHECK(lumen_patchdata_instantiate_template(handle, "Beam", "beam-02", 1,
                                               20) == 0); // overlaps beam-01
    CHECK(lumen_patchdata_search(handle, "wash", 1, "", 3, 0) == 1);
    CHECK(lumen_patchdata_state_json(handle, buf, sizeof(buf)) == 1);
    CHECK(std::string(buf).find("\"shownEntries\":3") != std::string::npos);
    CHECK(lumen_patchdata_search(handle, "", 0, "fx", 0, 0) == 1);
    CHECK(lumen_patchdata_state_json(handle, buf, sizeof(buf)) == 1);
    CHECK(std::string(buf).find("\"shownEntries\":1") != std::string::npos);
    CHECK(lumen_patchdata_search(handle, "", 0, "", 9, 0) == 0);
    CHECK(lumen_patchdata_search(handle, "", 0, "", 3, 0) == 1);
    // Atomic CSV import: good rows land, overlapping batch changes nothing.
    CHECK(lumen_patchdata_import_csv(
              handle,
              "id,fixture,profile,universe,address,footprint,tags\n"
              "pc-02,PC fixture,Dimmer 1ch,2,2,1,front\n") == 1);
    CHECK(lumen_patchdata_import_csv(
              handle,
              "id,fixture,profile,universe,address,footprint,tags\n"
              "pc-03,PC fixture,Dimmer 1ch,2,3,1,front\n"
              "clash,Other,Other,1,1,8,\n") == 0);
    CHECK(lumen_patchdata_state_json(handle, buf, sizeof(buf)) == 1);
    CHECK(std::string(buf).find("pc-03") == std::string::npos);
    CHECK(lumen_patchdata_import_csv(handle, "garbage") == 0);
    // Profile codec: valid swap, duplicate offset rejected, state kept.
    CHECK(lumen_patchdata_set_profile(handle, "Wash B",
                                      "Dimmer:1:255,Red:2:0,Blue:3:0") == 1);
    CHECK(lumen_patchdata_set_profile(handle, "Bad", "A:1:0,B:1:0") == 0);
    CHECK(lumen_patchdata_set_profile(handle, "Bad", "A:0:0") == 0);
    CHECK(lumen_patchdata_state_json(handle, buf, sizeof(buf)) == 1);
    CHECK(std::string(buf).find("\"name\":\"Wash B\"") != std::string::npos);
    // Snapshot encode/decode round-trip + garbage rejected atomically.
    char snap[65536];
    CHECK(lumen_patchdata_encode(handle, snap, sizeof(snap)) == 1);
    CHECK(std::string(snap).find("LUMEN-PATCHDATA/2\n") == 0);
    CHECK(lumen_patchdata_remove_entry(handle, "wash-03") == 1);
    CHECK(lumen_patchdata_remove_entry(handle, "wash-03") == 0);
    CHECK(lumen_patchdata_decode(handle, "garbage") == 0);
    CHECK(lumen_patchdata_decode(handle, snap) == 1);
    CHECK(lumen_patchdata_state_json(handle, buf, sizeof(buf)) == 1);
    CHECK(std::string(buf).find("\"entryCount\":7") != std::string::npos);
    CHECK(std::string(buf).find("\"name\":\"Wash B\"") != std::string::npos);
    CHECK(lumen_patchdata_state_json(handle, buf, 16) == 0); // too small
    lumen_patchdata_destroy(handle);
    lumen_patchdata_destroy(nullptr);
    CHECK(lumen_patchdata_add_entry(nullptr, "a", "A", "P", 1, 1, 1, "") == 0);

    // --- Depth (S07.91): locked/favorite/note/order/batch/report/
    // import policies/AI placement, core level. -------------------
    {
        EntryRegistry depth;
        CHECK(depth.add({"a", "Wash", "Wash A", 1, 1, 8, {"stage"}}));
        CHECK(depth.add({"b", "Beam", "Beam A", 1, 9, 12, {"beam"}}));
        CHECK(depth.add({"c", "PC", "Dimmer 1ch", 2, 1, 1, {"front"}}));
        CHECK(depth.set_favorite("a", true));
        CHECK(depth.set_note("a", "front truss"));
        CHECK(depth.set_locked("a", true));
        CHECK(!depth.set_favorite("a", false));  // locked-safe
        CHECK(!depth.set_note("a", "x"));
        CHECK(!depth.erase("a"));
        CHECK(!depth.replace({"a", "Wash", "Wash A", 1, 40, 8, {}}));
        CHECK(!depth.move("a", 2));
        CHECK(!depth.rename_id("a", "a2"));
        CHECK(depth.find("a")->address == 1);
        CHECK(depth.move("c", 0));
        CHECK(depth.registry_order()[0] == "c");
        SearchQuery registry_sort;
        registry_sort.sort = SortKey::Registry;
        CHECK(depth.search(registry_sort)[0].id == "c");
        SearchQuery fav_only;
        fav_only.favorites_only = true;
        CHECK(depth.search(fav_only).size() == 1);
        SearchQuery locked_only;
        locked_only.locked_only = true;
        CHECK(depth.search(locked_only).size() == 1);
        CHECK(depth.rename_id("b", "beam-01"));
        CHECK(depth.find("beam-01") != nullptr);
        const auto copy = depth.duplicate("a", "a-copy");
        CHECK(copy.ok && !copy.value.locked && copy.value.address == 21);
        CHECK(depth.add(copy.value));
        CHECK(!depth.duplicate("a", "a-copy").ok);
        // Gaps / free slot / stats / report.
        CHECK(depth.find_free(1, 8).value_or(0) == 29);
        CHECK(!depth.find_free(1, 513).has_value());
        const PatchStats stats = depth.stats();
        CHECK(stats.entries == 4 && stats.universes == 2);
        CHECK(stats.locked == 1 && stats.favorites == 2);  // copy keeps favorite
        CHECK(stats.used_slots == 29 && stats.largest_gap == 511);  // U2 tail
        const auto report_text = depth.report(0);
        CHECK(report_text.ok &&
              report_text.value.find("TX OFF") != std::string::npos);
        const auto report_md = depth.report(2);
        CHECK(report_md.ok &&
              report_md.value.find("| Universe |") != std::string::npos);
        CHECK(depth.report(1).ok);
        CHECK(!depth.report(9).ok);
        // Batch locked-safe counted, dedupe ids.
        std::string batch_error;
        const BatchResult tagged = depth.batch(
            {"a", "beam-01", "missing", "beam-01"}, "add-tag", "rig", 0,
            &batch_error);
        CHECK(tagged.valid && tagged.changed == 1 && tagged.locked == 1 &&
              tagged.missing == 1);
        const BatchResult moved = depth.batch({"c"}, "move-universe", "", 1,
                                              &batch_error);
        CHECK(moved.changed == 0 && moved.skipped == 1);  // overlaps a
        const BatchResult bad_op = depth.batch({"c"}, "explode", "", 0,
                                               &batch_error);
        CHECK(!bad_op.valid && !batch_error.empty());
        const BatchResult deleted = depth.batch({"a", "a-copy"}, "delete",
                                                "", 0, &batch_error);
        CHECK(deleted.changed == 1 && deleted.locked == 1);
        CHECK(depth.size() == 3);
        // Import policies.
        const std::string csv =
            "id,fixture,profile,universe,address,footprint,tags\n"
            "a,Wash 2,Wash A,1,100,8,stage\n"
            "new-01,Spot,Spot A,1,120,4,beam\n"
            "clash,Other,Other,1,2,4,\n";
        ImportResult import_result;
        std::string import_error;
        CHECK(depth.import_csv_policy(csv, ImportPolicy::SkipExisting,
                                      &import_result, &import_error));
        CHECK(import_result.added == 1 && import_result.skipped == 2);
        CHECK(depth.find("a")->address == 1);  // locked row untouched
        CHECK(depth.import_csv_policy(csv, ImportPolicy::ReplaceUnlocked,
                                      &import_result, &import_error));
        CHECK(import_result.replaced == 1 && import_result.skipped == 2);  // a locked+clash skipped, new-01 replaced
        CHECK(depth.set_locked("a", false));
        CHECK(depth.import_csv_policy(csv, ImportPolicy::ReplaceUnlocked,
                                      &import_result, &import_error));
        CHECK(import_result.replaced == 2);  // a + new-01
        CHECK(depth.find("a")->address == 100);
        CHECK(depth.find("a")->favorite);  // meta preserved on replace
        const std::string csv_rename =
            "id,fixture,profile,universe,address,footprint,tags\n"
            "new-01,Spot 2,Spot A,1,140,4,beam\n";
        CHECK(depth.import_csv_policy(csv_rename,
                                      ImportPolicy::RenameIncoming,
                                      &import_result, &import_error));
        CHECK(import_result.renamed == 1 &&
              depth.find("new-01-2") != nullptr);
        CHECK(!depth.import_csv_policy("garbage", ImportPolicy::SkipExisting,
                                       &import_result, &import_error));
        // AI placement: propose/preview/teach-reject/apply guard.
        PlacementRequest request{"Wash fixture", "Wash A", 8, 1, {"stage"}};
        const PlacementProposal proposal = propose_placement(depth, request);
        CHECK(proposal.valid && proposal.score > 50);
        CHECK(proposal.explain.find("TX OFF") != std::string::npos);
        PatchEntry placed = proposal.entry;
        placed.id = "ai-01";
        CHECK(preview_placement(depth, placed).find("preview ok") == 0);
        PatchEntry overlapping = placed;
        overlapping.address = 100;  // a @100 footprint 8
        CHECK(preview_placement(depth, overlapping)
                  .find("preview refused") == 0);
        TeachFeedback teach;
        teach.rejected = 1;
        teach.rejected_placements.push_back(
            placement_key(proposal.entry.universe, proposal.entry.address));
        const PlacementProposal second =
            propose_placement(depth, request, teach);
        CHECK(second.valid &&
              placement_key(second.entry.universe, second.entry.address) !=
                  teach.rejected_placements[0]);
        CHECK(depth.add(placed));  // apply = validated core add
        PlacementRequest huge{"Big", "Big A", 512, 1, {}};
        CHECK(!propose_placement(depth, huge).valid);
        PlacementRequest invalid{"", "P", 8, 1, {}};
        CHECK(!propose_placement(depth, invalid).valid);
        // Template erase/rename.
        TemplateRegistry depth_templates;
        CHECK(depth_templates.add({"Wash", "Wash fixture", "Wash A", 8, {}}));
        CHECK(depth_templates.rename("Wash", "Wash XL"));
        CHECK(depth_templates.find("wash xl") != nullptr);
        CHECK(depth_templates.erase("Wash XL"));
        CHECK(!depth_templates.erase("Wash XL"));
    }
    // Depth via C ABI: meta/batch/report/import policy/saved
    // search/AI/snapshot v2 round-trip + v1 decode.
    {
        lumen_patchdata* h = lumen_patchdata_create();
        CHECK(h != nullptr);
        char state_buf[262144];
        CHECK(lumen_patchdata_set_locked(h, "wash-01", 1) == 1);
        CHECK(lumen_patchdata_remove_entry(h, "wash-01") == 0);
        CHECK(std::string(lumen_patchdata_last_error(h))
                  .find("locked") != std::string::npos);
        CHECK(lumen_patchdata_set_favorite(h, "wash-01", 1) == 0);
        CHECK(lumen_patchdata_set_locked(h, "wash-01", 0) == 1);
        CHECK(lumen_patchdata_set_favorite(h, "wash-01", 1) == 1);
        CHECK(lumen_patchdata_set_note(h, "wash-01", "front") == 1);
        CHECK(lumen_patchdata_move_entry(h, "pc-01", 0) == 1);
        CHECK(lumen_patchdata_state_json(h, state_buf, sizeof(state_buf)) ==
              1);
        CHECK(std::string(state_buf).find("\"registryOrder\":[\"pc-01\"") !=
              std::string::npos);
        CHECK(std::string(state_buf).find("\"favoriteCount\":1") !=
              std::string::npos);
        CHECK(lumen_patchdata_duplicate_entry(h, "wash-01", "wash-09") == 1);
        CHECK(lumen_patchdata_rename_entry(h, "wash-09", "wash-10") == 1);
        CHECK(lumen_patchdata_batch(h, "add-tag", "wash-01,wash-02,missing",
                                    "rig", 0) == 1);
        CHECK(lumen_patchdata_state_json(h, state_buf, sizeof(state_buf)) ==
              1);
        CHECK(std::string(state_buf).find("\"changed\":2") !=
              std::string::npos);
        CHECK(lumen_patchdata_batch(h, "explode", "wash-01", "", 0) == 0);
        CHECK(lumen_patchdata_report(h, 2) == 1);
        CHECK(lumen_patchdata_state_json(h, state_buf, sizeof(state_buf)) ==
              1);
        CHECK(std::string(state_buf).find("Patch report") !=
              std::string::npos);
        CHECK(lumen_patchdata_report(h, 9) == 0);
        CHECK(lumen_patchdata_import_csv_policy(
                  h,
                  "id,fixture,profile,universe,address,footprint,tags\n"
                  "wash-01,Wash fixture,Wash A,1,200,8,stage\n",
                  1) == 1);  // skip existing
        CHECK(lumen_patchdata_state_json(h, state_buf, sizeof(state_buf)) ==
              1);
        CHECK(std::string(state_buf).find("\"skipped\":1") !=
              std::string::npos);
        CHECK(lumen_patchdata_search_filters(h, "", 0, "", 4, 0, 1, 0) == 1);
        CHECK(lumen_patchdata_state_json(h, state_buf, sizeof(state_buf)) ==
              1);
        CHECK(std::string(state_buf).find("\"shownEntries\":2") !=
              std::string::npos);  // wash-01 + duplicate copy favorite
        CHECK(lumen_patchdata_save_search(h, "preferiti") == 1);
        CHECK(lumen_patchdata_search(h, "", 0, "", 3, 0) == 1);
        CHECK(lumen_patchdata_apply_saved_search(h, "preferiti") == 1);
        CHECK(lumen_patchdata_delete_saved_search(h, "preferiti") == 1);
        CHECK(lumen_patchdata_apply_saved_search(h, "preferiti") == 0);
        CHECK(lumen_patchdata_propose(h, "Wash fixture", "Wash A", 8, 1,
                                      "stage") == 1);
        CHECK(lumen_patchdata_preview_proposal(h, "ai-01") == 1);
        CHECK(lumen_patchdata_state_json(h, state_buf, sizeof(state_buf)) ==
              1);
        CHECK(std::string(state_buf).find("preview ok") !=
              std::string::npos);
        CHECK(lumen_patchdata_teach(h, 1) == 1);  // reject placement
        const std::string rejected_state = state_buf;
        CHECK(lumen_patchdata_propose(h, "Wash fixture", "Wash A", 8, 1,
                                      "stage") == 1);
        CHECK(lumen_patchdata_apply_proposal(h, "ai-01") == 1);
        CHECK(lumen_patchdata_apply_proposal(h, "ai-01") == 0);  // dup id
        CHECK(lumen_patchdata_teach(h, 0) == 1);
        CHECK(lumen_patchdata_teach(h, 9) == 0);
        (void)rejected_state;
        char snap2[262144];
        CHECK(lumen_patchdata_encode(h, snap2, sizeof(snap2)) == 1);
        CHECK(std::string(snap2).find("LUMEN-PATCHDATA/2\n") == 0);
        lumen_patchdata* h2 = lumen_patchdata_create();
        CHECK(lumen_patchdata_decode(h2, snap2) == 1);
        CHECK(lumen_patchdata_state_json(h2, state_buf, sizeof(state_buf)) ==
              1);
        CHECK(std::string(state_buf).find("\"teachRejected\":1") !=
              std::string::npos);
        CHECK(std::string(state_buf).find("\"note\":\"front\"") !=
              std::string::npos);
        lumen_patchdata_destroy(h2);
        lumen_patchdata_destroy(h);
    }
    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks << '\n';
    return 1;
}
