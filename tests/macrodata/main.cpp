#include "lumen/macrodata/macrodata.hpp"
#include "lumen/macrodata/macrodata_c.h"

#include <chrono>
#include <cstring>

#include <iostream>
#include <string>
#include <string_view>

using namespace lumen::macrodata;

namespace {

int checks = 0;
int passed = 0;

#define CHECK(condition)                                                     \
    do {                                                                     \
        ++checks;                                                            \
        if (condition) {                                                     \
            ++passed;                                                        \
        } else {                                                             \
            std::cerr << "CHECK FAIL " << __LINE__ << ": " #condition "\n"; \
        }                                                                    \
    } while (false)

Profile sample_profile() {
    Trigger beat{"beat-01", "beat", "bar", true};
    Trigger key{"key-02", "key", "space", false};
    Macro alpha{"alpha", "Alpha", "Lead\tline\nnext",
                {"audio", "lead"}, true, {beat, key}};
    Macro zeta{"zeta", "Zeta", "Ambient layer",
               {"ambient", "slow"}, false, {}};
    return {"show-1", "Demo", {alpha, zeta}};
}

} // namespace

int bench(int n) {
    using Clock = std::chrono::steady_clock;
    Registry reg;
    for (int i = 0; i < n; ++i) {
        Macro m;
        m.id = "macro-" + std::to_string(100000 + i);
        m.name = (i % 3 == 0 ? "Flash " : i % 3 == 1 ? "House " : "Fade ") +
                 std::to_string(i);
        m.description = "bench virtual macro";
        m.tags = {i % 2 ? "fx" : "house", "show"};
        m.enabled = i % 4 != 0;
        m.favorite = i % 10 == 0;
        m.triggers = {{"t1", "button", "go", true},
                      {"t2", "beat", "bar", true}};
        reg.add(m);
    }
    auto ms = [](Clock::time_point a, Clock::time_point b) {
        return std::chrono::duration<double, std::milli>(b - a).count();
    };
    const int reps = 20;
    Query warm; warm.text = "flash"; warm.sort_by = SortField::name;
    Query registry_q; registry_q.sort_by = SortField::registry;
    auto t0 = Clock::now();
    std::size_t hits = 0;
    for (int r = 0; r < reps; ++r) hits += reg.query(warm).size();
    auto t1 = Clock::now();
    for (int r = 0; r < reps; ++r) hits += reg.query(registry_q).size();
    auto t2 = Clock::now();
    MacroRequest req; req.purpose = "flash"; req.tags = {"fx"};
    int score = 0;
    for (int r = 0; r < reps; ++r) score += propose_macro(reg, req).score;
    auto t3 = Clock::now();
    std::vector<std::string> ids = reg.registry_order();
    auto batch = reg.batch(ids, "add-tag", "bench", 0);
    auto t4 = Clock::now();
    auto report = reg.report(1);
    auto t5 = Clock::now();
    std::string exported;
    bool enc = encode_profile(reg.export_profile("bench", "Bench"),
                              exported).ok;
    auto t6 = Clock::now();
    Profile decoded;
    Registry restored;
    ImportResult ir;
    bool imported = enc && decode_profile(exported, decoded).ok &&
        restored.import_profile_policy(decoded, ImportPolicy::Reject, &ir);
    auto t7 = Clock::now();
    std::cout << "BENCH macrodata N=" << n << " hits=" << hits
              << " score=" << score << " batchChanged=" << batch.changed
              << " reportBytes=" << (report ? report->size() : 0)
              << " imported=" << imported << "\n"
              << " search-flash " << ms(t0, t1) / reps << " ms/op\n"
              << " search-registry " << ms(t1, t2) / reps << " ms/op\n"
              << " propose " << ms(t2, t3) / reps << " ms/op\n"
              << " batch-add-tag " << ms(t3, t4) << " ms sync\n"
              << " report-csv " << ms(t4, t5) << " ms sync\n"
              << " export " << ms(t5, t6) << " ms sync\n"
              << " import " << ms(t6, t7) << " ms sync\n";
    return imported && batch.changed == static_cast<std::size_t>(n) ? 0 : 1;
}

int main(int argc, char** argv) {
    if (argc > 2 && std::string(argv[1]) == "--bench")
        return bench(std::stoi(argv[2]));
    Profile profile = sample_profile();
    std::string encoded;

    const Result encoded_result = encode_profile(profile, encoded);
    CHECK(encoded_result.ok);
    CHECK(encoded.find("Lead%09line%0Anext") != std::string::npos);

    std::string encoded_again;
    CHECK(encode_profile(profile, encoded_again).ok);
    CHECK(encoded == encoded_again);

    Profile decoded;
    CHECK(decode_profile(encoded, decoded).ok);
    CHECK(decoded == profile);

    std::string roundtrip;
    CHECK(encode_profile(decoded, roundtrip).ok && roundtrip == encoded);

    const Profile preserved = decoded;
    const Result malformed = decode_profile("BAD\t1\n", decoded);
    CHECK(!malformed.ok);
    CHECK(decoded == preserved);

    Registry registry;
    std::string error;
    CHECK(registry.import_profile(profile, true, &error));
    CHECK(registry.size() == 2);
    CHECK(registry.find("alpha") != nullptr);

    const auto search_results = registry.search("LEAD");
    CHECK(search_results.size() == 1);
    CHECK(search_results[0].id == "alpha");

    Query criteria;
    criteria.text = "lead";
    criteria.tag = "AUDIO";
    criteria.enabled = true;
    criteria.sort_by = SortField::name;
    const auto filtered = registry.query(criteria);
    CHECK(filtered.size() == 1);
    CHECK(filtered[0].id == "alpha");

    auto sorted = registry.all();
    Registry::sort(sorted, SortField::name, false);
    CHECK(sorted.front().id == "zeta");

    Profile conflict = profile;
    conflict.macros[0].name = "Changed";
    CHECK(!registry.import_profile(conflict, false, &error));
    CHECK(registry.find("alpha")->name == "Alpha");

    MacroTemplate macro_template{"flash-template", "Flash",
                                 profile.macros[0]};
    CHECK(registry.add_template(macro_template, &error));

    Macro created;
    CHECK(registry.instantiate_template("flash-template", "flash",
                                        &created, &error));
    CHECK(created.id == "flash");
    const Macro* flash = registry.find("flash");
    CHECK(flash != nullptr && flash->triggers == profile.macros[0].triggers);

    Macro invalid = profile.macros[0];
    invalid.id.clear();
    CHECK(!registry.add(invalid, &error));
    CHECK(registry.size() == 3);

    Profile alpha_profile{"alpha-only", "Alpha only", {profile.macros[0]}};
    Profile zeta_profile{"zeta-only", "Zeta only", {profile.macros[1]}};
    Preset alpha_preset{"alpha-preset", "Alpha", alpha_profile};
    Preset zeta_preset{"zeta-preset", "Zeta", zeta_profile};
    CHECK(registry.add_preset(alpha_preset, &error));
    CHECK(registry.add_preset(zeta_preset, &error));

    CHECK(registry.apply_preset("alpha-preset", true, &error));
    CHECK(registry.size() == 1);
    CHECK(registry.find("alpha") != nullptr);
    CHECK(registry.find("zeta") == nullptr);

    CHECK(registry.apply_preset("zeta-preset", false, &error));
    CHECK(registry.size() == 2);
    CHECK(!registry.apply_preset("alpha-preset", false, &error));
    CHECK(registry.size() == 2);

    const Profile exported = registry.export_profile("export-1", "Export");
    CHECK(exported.id == "export-1" && exported.macros.size() == 2);
    CHECK(exported.macros[0].id == "alpha" &&
          exported.macros[1].id == "zeta");

    const std::string_view erase_id{"alpha"};
    CHECK(registry.erase(erase_id));
    CHECK(registry.find(erase_id) == nullptr);
    CHECK(registry.size() == 1);

    // C ABI handle behind the MacrodataPanel bridge (Nova UI-core).
    {
        lumen_macrodata* h = lumen_macrodata_create();
        CHECK(h != nullptr);
        char buf[65536];
        CHECK(lumen_macrodata_state_json(h, buf, sizeof(buf)) == 1);
        CHECK(std::string(buf).find("\"macroCount\":2") !=
              std::string::npos);
        CHECK(std::string(buf).find("\"txOff\":true") !=
              std::string::npos);
        CHECK(lumen_macrodata_add_macro(h, "flash-1", "Flash 1", "",
                                        "fx, live", 1, "button",
                                        "flash") == 1);
        CHECK(lumen_macrodata_add_macro(h, "flash-1", "Dup", "", "",
                                        1, "", "") == 0);
        CHECK(std::strlen(lumen_macrodata_last_error(h)) > 0);
        CHECK(lumen_macrodata_search(h, "", "fx", 1, 2, 1) == 1);
        CHECK(lumen_macrodata_state_json(h, buf, sizeof(buf)) == 1);
        CHECK(std::string(buf).find("\"shownMacros\":1") !=
              std::string::npos);
        CHECK(lumen_macrodata_search(h, "", "", -1, 0, 0) == 1);
        CHECK(lumen_macrodata_set_enabled(h, "house-half", 1) == 1);
        CHECK(lumen_macrodata_set_enabled(h, "missing", 1) == 0);
        CHECK(lumen_macrodata_instantiate_template(
                  h, "strobe-template", "strobe-1") == 1);
        char snap[65536];
        CHECK(lumen_macrodata_encode(h, snap, sizeof(snap)) == 1);
        CHECK(lumen_macrodata_apply_preset(h, "live-preset", 1) == 1);
        CHECK(lumen_macrodata_state_json(h, buf, sizeof(buf)) == 1);
        CHECK(std::string(buf).find("\"macroCount\":1") !=
              std::string::npos);
        CHECK(lumen_macrodata_decode(h, snap) == 1);
        CHECK(lumen_macrodata_state_json(h, buf, sizeof(buf)) == 1);
        CHECK(std::string(buf).find("\"macroCount\":4") !=
              std::string::npos);
        CHECK(lumen_macrodata_decode(h, "BAD") == 0);
        CHECK(lumen_macrodata_erase_macro(h, "flash-1") == 1);
        CHECK(lumen_macrodata_erase_macro(h, "flash-1") == 0);
        CHECK(lumen_macrodata_add_macro(nullptr, "x", "X", "", "",
                                        1, "", "") == 0);
        lumen_macrodata_destroy(h);
        lumen_macrodata_destroy(nullptr);
    }


    // --- Depth S26.91: locked/favorite/note/order/batch/report/
    // import-policy/user-template/AI (virtual macros, TX OFF) ---
    {
        Registry depth;
        std::string derr;
        Macro one{"one", "One", "first", {"fx"}, true,
                  {{"t1", "button", "go", true}}};
        Macro two{"two", "Two", "", {}, false, {}};
        Macro three{"three", "One", "", {"house"}, true,
                    {{"t1", "key", "", false}}};
        CHECK(depth.add(one, &derr));
        CHECK(depth.add(two, &derr));
        CHECK(depth.add(three, &derr));
        CHECK(depth.registry_order().size() == 3);
        CHECK(depth.move("three", 0, &derr));
        CHECK(depth.all()[0].id == "three");
        CHECK(!depth.move("three", 9, &derr));
        CHECK(depth.set_favorite("one", true, &derr));
        CHECK(depth.set_note("one", "nota\toperatore", &derr));
        CHECK(depth.set_locked("one", true, &derr));
        CHECK(!depth.erase("one", &derr));
        CHECK(!depth.set_enabled("one", false, &derr));
        CHECK(!depth.set_favorite("one", false, &derr));
        CHECK(!depth.set_note("one", "x", &derr));
        CHECK(!depth.move("one", 0, &derr));
        CHECK(!depth.rename_id("one", "uno", &derr));
        Macro edited = one; edited.name = "Edited";
        CHECK(!depth.replace(edited, &derr));
        auto dup = depth.duplicate("one", "one-copy", &derr);
        CHECK(dup.has_value() && !dup->locked && dup->favorite);
        CHECK(!depth.duplicate("one", "two", &derr));
        CHECK(depth.set_locked("one", false, &derr));
        CHECK(depth.replace(edited, &derr));
        CHECK(depth.find("one")->name == "Edited");
        CHECK(depth.find("one")->favorite);  // meta preserved
        CHECK(depth.rename_id("one-copy", "copy-1", &derr));
        CHECK(depth.find("copy-1") != nullptr);
        // search favorites/locked/sort registry+favorite
        Query fav; fav.favorites_only = true;
        CHECK(depth.query(fav).size() == 2);
        CHECK(depth.set_locked("two", true, &derr));
        Query locked_q; locked_q.locked_only = true;
        CHECK(depth.query(locked_q).size() == 1);
        Query reg_q; reg_q.sort_by = SortField::registry;
        CHECK(depth.query(reg_q)[0].id == "three");
        reg_q.ascending = false;
        CHECK(depth.query(reg_q)[0].id == "copy-1");
        Query fav_sort; fav_sort.sort_by = SortField::favorite;
        CHECK(depth.query(fav_sort)[0].id == "copy-1" ||
              depth.query(fav_sort)[0].id == "one");
        Query note_q; note_q.text = "operatore";
        CHECK(depth.query(note_q).size() == 2);  // one + duplicate
        // batch counted locked/missing/skipped/dedupe
        auto batch = depth.batch({"one", "two", "missing", "one"},
                                 "add-tag", "show", 0, &derr);
        CHECK(batch.valid && batch.changed == 1 && batch.locked == 1 &&
              batch.missing == 1);
        batch = depth.batch({"one"}, "add-tag", "show", 0, &derr);
        CHECK(batch.skipped == 1 && batch.changed == 0);
        batch = depth.batch({"two"}, "lock", "", 0, &derr);
        CHECK(batch.changed == 1 && !depth.find("two")->locked);
        batch = depth.batch({"two", "three"}, "enable", "", 1, &derr);
        CHECK(batch.changed == 1 && batch.skipped == 1);
        batch = depth.batch({"three"}, "prefix-name", "X ", 0, &derr);
        CHECK(batch.changed == 1 && depth.find("three")->name == "X One");
        batch = depth.batch({"three"}, "remove-tag", "house", 0, &derr);
        CHECK(batch.changed == 1 && depth.find("three")->tags.empty());
        CHECK(!depth.batch({"one"}, "bogus", "", 0, &derr).valid);
        CHECK(!depth.batch({"one"}, "add-tag", "", 0, &derr).valid);
        // stats/diagnostics: untagged, no-trigger, disabled trigger,
        // duplicate name
        MacroStats stats = depth.stats();
        CHECK(stats.macros == 4 && stats.favorites == 2);
        CHECK(stats.issue_count >= 3);
        // report formats + escaping
        auto report_text = depth.report(0, &derr);
        CHECK(report_text && report_text->find("TX OFF") != std::string::npos);
        auto report_csv = depth.report(1, &derr);
        CHECK(report_csv && report_csv->find("\"one\"") != std::string::npos);
        auto report_md = depth.report(2, &derr);
        CHECK(report_md && report_md->find("| one |") != std::string::npos);
        CHECK(!depth.report(9, &derr).has_value());
        // codec /2 meta+order, /1 legacy decode
        Profile exported_depth = depth.export_profile("d", "Depth");
        std::string codec2;
        CHECK(encode_profile(exported_depth, codec2).ok);
        CHECK(codec2.find("LUMEN-MACRO-PROFILE\t2\n") == 0);
        Profile decoded2;
        CHECK(decode_profile(codec2, decoded2).ok);
        CHECK(decoded2 == exported_depth);
        CHECK(decoded2.macros[0].id == "three");  // registry order kept
        const std::string legacy =
            "LUMEN-MACRO-PROFILE\t1\nP\told\tOld\n"
            "M\tlegacy\tLegacy\t\t1\nG\tlegacy\tfx\n"
            "T\tlegacy\tt1\tbutton\tgo\t1\n";
        Profile decoded1;
        CHECK(decode_profile(legacy, decoded1).ok);
        CHECK(decoded1.macros.size() == 1 && !decoded1.macros[0].locked);
        // import policies atomic counted
        Profile incoming{"in", "In", {}};
        Macro in_one = *depth.find("one"); in_one.name = "Incoming";
        Macro in_new{"new", "New", "", {}, true, {}};
        incoming.macros = {in_one, in_new};
        ImportResult ir;
        CHECK(!depth.import_profile_policy(incoming, ImportPolicy::Reject,
                                           &ir, &derr));
        CHECK(depth.find("new") == nullptr);  // atomic
        CHECK(depth.import_profile_policy(incoming,
                                          ImportPolicy::SkipExisting,
                                          &ir, &derr));
        CHECK(ir.added == 1 && ir.skipped == 1);
        CHECK(depth.set_locked("one", true, &derr));
        incoming.macros = {in_one};
        CHECK(depth.import_profile_policy(
            incoming, ImportPolicy::ReplaceUnlocked, &ir, &derr));
        CHECK(ir.skipped == 1 && depth.find("one")->name == "Edited");
        CHECK(depth.set_locked("one", false, &derr));
        CHECK(depth.import_profile_policy(
            incoming, ImportPolicy::ReplaceUnlocked, &ir, &derr));
        CHECK(ir.replaced == 1 && depth.find("one")->name == "Incoming");
        CHECK(depth.import_profile_policy(
            incoming, ImportPolicy::RenameIncoming, &ir, &derr));
        CHECK(ir.renamed == 1 && depth.find("one-2") != nullptr);
        // user templates add/instantiate/remove/rename
        CHECK(depth.add_template_from_macro("tpl-one", "One Tpl", "one",
                                            &derr));
        CHECK(!depth.add_template_from_macro("tpl-one", "Dup", "one",
                                             &derr));
        CHECK(depth.rename_template("tpl-one", "One Template", &derr));
        CHECK(depth.instantiate_template("tpl-one", "from-tpl", nullptr,
                                         &derr));
        CHECK(depth.find("from-tpl") != nullptr);
        CHECK(depth.erase_template("tpl-one", &derr));
        CHECK(!depth.erase_template("tpl-one", &derr));
        // AI propose/preview/teach/explain, output blocked
        MacroRequest request;
        request.purpose = "flash";
        request.tags = {"fx"};
        request.trigger_count = 2;
        MacroProposal proposal = propose_macro(depth, request);
        CHECK(proposal.valid && proposal.score > 50);
        CHECK(proposal.macro.triggers.size() == 2);
        CHECK(proposal.explain.find("TX OFF") != std::string::npos);
        CHECK(preview_macro(depth, proposal.macro)
                  .find("never executed") != std::string::npos);
        Macro clash = proposal.macro; clash.id = "one";
        CHECK(preview_macro(depth, clash).find("already exists") !=
              std::string::npos);
        TeachFeedback teach;
        teach.rejected = 1;
        teach.rejected_signatures.push_back(
            macro_signature(proposal.macro));
        MacroProposal variant = propose_macro(depth, request, teach);
        CHECK(variant.valid &&
              macro_signature(variant.macro) !=
                  macro_signature(proposal.macro));
        MacroRequest bad = request; bad.trigger_count = 9;
        CHECK(!propose_macro(depth, bad).valid);
        MacroRequest unknown;
        unknown.purpose = "qualcosa";
        CHECK(propose_macro(depth, unknown).valid);  // fallback
        CHECK(depth.favorite_tag_hits({"fx"}) >= 1);
    }
    // C ABI depth + snapshot /2 round-trip
    {
        lumen_macrodata* h = lumen_macrodata_create();
        char buf[262144];
        CHECK(lumen_macrodata_set_locked(h, "blackout", 1) == 1);
        CHECK(lumen_macrodata_erase_macro(h, "blackout") == 0);
        CHECK(lumen_macrodata_set_enabled(h, "blackout", 0) == 0);
        CHECK(lumen_macrodata_set_locked(h, "blackout", 0) == 1);
        CHECK(lumen_macrodata_set_note(h, "blackout", "nota") == 1);
        CHECK(lumen_macrodata_move_macro(h, "house-half", 0) == 1);
        CHECK(lumen_macrodata_duplicate_macro(h, "blackout",
                                              "blackout-2") == 1);
        CHECK(lumen_macrodata_batch(h, "add-tag",
                                    "blackout,house-half,missing",
                                    "show", 0) == 1);
        CHECK(lumen_macrodata_report(h, 1) == 1);
        CHECK(lumen_macrodata_propose(h, "strobe", "fx", 2, 1) == 1);
        CHECK(lumen_macrodata_preview_proposal(h, "ai-strobe-1") == 1);
        CHECK(lumen_macrodata_apply_proposal(h, "ai-strobe-1") == 1);
        CHECK(lumen_macrodata_teach(h, 1) == 1);
        CHECK(lumen_macrodata_search_filters(h, "", "", -1, 3, 0, 1, 0)
              == 1);
        CHECK(lumen_macrodata_save_search(h, "preferite") == 1);
        CHECK(lumen_macrodata_state_json(h, buf, sizeof(buf)) == 1);
        CHECK(std::string(buf).find("\"registryOrder\"") !=
              std::string::npos);
        CHECK(std::string(buf).find("\"proposal\"") != std::string::npos);
        char snap[262144];
        CHECK(lumen_macrodata_encode(h, snap, sizeof(snap)) == 1);
        CHECK(std::string(snap).find("LUMEN-MACRODATA-SNAPSHOT/2\n") == 0);
        char exported[262144];
        CHECK(lumen_macrodata_export_data(h, exported, sizeof(exported))
              == 1);
        CHECK(std::string(exported).find("LUMEN-MACRO-PROFILE\t2\n") == 0);
        CHECK(lumen_macrodata_erase_macro(h, "ai-strobe-1") == 1);
        CHECK(lumen_macrodata_decode(h, snap) == 1);
        CHECK(lumen_macrodata_state_json(h, buf, sizeof(buf)) == 1);
        CHECK(std::string(buf).find("ai-strobe-1") != std::string::npos);
        CHECK(std::string(buf).find("preferite") != std::string::npos);
        CHECK(lumen_macrodata_apply_saved_search(h, "preferite") == 1);
        CHECK(lumen_macrodata_delete_saved_search(h, "preferite") == 1);
        CHECK(lumen_macrodata_import_policy(h, exported, 1) == 1);
        CHECK(lumen_macrodata_add_template(h, "tpl-b", "Blackout Tpl",
                                           "blackout") == 1);
        CHECK(lumen_macrodata_rename_template(h, "tpl-b", "B Tpl") == 1);
        CHECK(lumen_macrodata_remove_template(h, "tpl-b") == 1);
        CHECK(lumen_macrodata_replace_macro(h, "house-half", "House",
                                            "", "house", 1, "", "") == 1);
        lumen_macrodata_destroy(h);
    }

    if (passed == checks) {
        std::cout << "CHECK PASS " << passed << "/" << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << passed << "/" << checks << '\n';
    return 1;
}
