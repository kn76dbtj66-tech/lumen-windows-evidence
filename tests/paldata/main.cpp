#include "lumen/paldata/paldata.hpp"
#include "lumen/paldata/paldata_c.h"

#include <chrono>
#include <cstring>
#include <iostream>
#include <string>

using namespace lumen::paldata;

namespace {

int checks = 0;
int passed = 0;

#define CHECK(expression)                                                      \
    do {                                                                       \
        ++checks;                                                              \
        if (expression) {                                                      \
            ++passed;                                                          \
        } else {                                                               \
            std::cerr << "CHECK FAIL " << __LINE__ << ": " #expression "\n";  \
        }                                                                      \
    } while (false)

Palette sample_palette() {
    return Palette{
        "amber",
        "Amber Glow",
        {"evening", "warm"},
        {{0, 0x241020FFu}, {5000, 0xD95242FFu}, {10000, 0xFFE080FFu}},
        {Interpolation::Linear, ColorSpace::SRgb, false}};
}

} // namespace

int bench(int n) {
    using Clock = std::chrono::steady_clock;
    Registry reg;
    for (int i = 0; i < n; ++i) {
        Palette p;
        p.id = "pal-" + std::to_string(100000 + i);
        p.name = (i % 3 == 0 ? "Warm " : i % 3 == 1 ? "Cool " : "Neon ") +
                 std::to_string(i);
        p.tags = {i % 2 ? "warm" : "cool", "show"};
        p.stops = {{0, 0x111318FFu}, {2500, 0x6366F1FFu},
                   {5000, 0xD95242FFu}, {7500, 0x22D3EEFFu},
                   {10000, 0xFFD36BFFu}};
        p.favorite = i % 10 == 0;
        reg.insert(p);
    }
    auto ms = [](Clock::time_point a, Clock::time_point b) {
        return std::chrono::duration<double, std::milli>(b - a).count();
    };
    const int reps = 20;
    auto t0 = Clock::now();
    std::size_t hits = 0;
    for (int r = 0; r < reps; ++r)
        hits += reg.search(Filter{"warm", {}, SortBy::Name, false}).size();
    auto t1 = Clock::now();
    for (int r = 0; r < reps; ++r)
        hits += reg.search(Filter{"", {}, SortBy::Registry, false}).size();
    auto t2 = Clock::now();
    PaletteRequest req; req.mood = "warm"; req.tags = {"warm"};
    int score = 0;
    for (int r = 0; r < reps; ++r)
        score += propose_palette(reg, req).score;
    auto t3 = Clock::now();
    std::vector<std::string> ids;
    for (const Palette& p : reg.all()) ids.push_back(p.id);
    auto batch = reg.batch(ids, "add-tag", "bench", 0);
    auto t4 = Clock::now();
    auto report = reg.report(1);
    auto t5 = Clock::now();
    auto exported = reg.export_data();
    auto t6 = Clock::now();
    Registry restored;
    ImportResult ir;
    bool imported = exported && restored.import_data_policy(
        *exported, ImportPolicy::Reject, &ir);
    auto t7 = Clock::now();
    std::cout << "BENCH paldata N=" << n << " hits=" << hits
              << " score=" << score << " batchChanged=" << batch.changed
              << " reportBytes=" << (report ? report->size() : 0)
              << " imported=" << imported << "\n"
              << " search-warm " << ms(t0, t1) / reps << " ms/op\n"
              << " search-registry " << ms(t1, t2) / reps << " ms/op\n"
              << " propose " << ms(t2, t3) / reps << " ms/op\n"
              << " batch-add-tag " << ms(t3, t4) << " ms sync\n"
              << " report-csv " << ms(t4, t5) << " ms sync\n"
              << " export " << ms(t5, t6) << " ms sync\n"
              << " import " << ms(t6, t7) << " ms sync\n";
    return imported && batch.changed == static_cast<std::size_t>(n)
               ? 0 : 1;
}

int main(int argc, char** argv) {
    if (argc > 2 && std::string(argv[1]) == "--bench")
        return bench(std::stoi(argv[2]));
    const Profile profile{Interpolation::Step, ColorSpace::Linear, true};
    const auto encoded_profile = encode_profile(profile);
    CHECK(encoded_profile.has_value());
    CHECK(decode_profile(*encoded_profile) == profile);
    CHECK(!decode_profile("LPF1-FF-00000000").has_value());
    CHECK(!encode_profile(
               Profile{static_cast<Interpolation>(9), ColorSpace::SRgb, false})
               .has_value());

    const Palette amber = sample_palette();
    const auto exported = export_palette(amber);
    CHECK(exported.has_value());
    CHECK(exported->find("LUMEN-PALDATA/2\n") == 0);
    const auto imported = import_palette(*exported);
    CHECK(imported.has_value());
    CHECK(*imported == amber);
    CHECK(export_palette(*imported) == exported);
    CHECK(!import_palette("not palette data").has_value());

    Registry registry;
    CHECK(registry.insert(amber));
    CHECK(!registry.insert(amber));
    CHECK(registry.get("amber") == amber);
    CHECK(!registry.get("missing").has_value());

    const auto ocean = instantiate_preset("ocean", "ocean-blue");
    CHECK(ocean.has_value());
    CHECK(registry.insert(*ocean));
    CHECK(!instantiate_preset("unknown", "new-id").has_value());

    const auto by_text =
        registry.search(Filter{"GLOW", {}, SortBy::Name, false});
    CHECK(by_text.size() == 1 && by_text.front().id == "amber");
    const auto by_tag =
        registry.search(Filter{"", {"WARM"}, SortBy::Id, false});
    CHECK(by_tag.size() == 1 && by_tag.front().id == "amber");
    const auto descending =
        registry.search(Filter{"", {}, SortBy::Id, true});
    CHECK(descending.size() == 2 && descending.front().id == "ocean-blue");

    const auto batch = export_palettes({*ocean, amber});
    CHECK(batch.has_value());
    const auto batch_import = import_palettes(*batch);
    CHECK(batch_import.has_value() && batch_import->size() == 2);
    CHECK(batch_import->front().id == "amber");
    CHECK(!import_palettes(*exported + *exported).has_value());

    Registry restored;
    CHECK(restored.import_data(*batch));
    CHECK(restored.all().size() == 2);
    CHECK(restored.export_data() == batch);
    CHECK(!restored.import_data(*exported));
    CHECK(restored.all().size() == 2);

    Palette replacement = amber;
    replacement.name = "Amber Revised";
    CHECK(registry.replace(replacement));
    CHECK(registry.get("amber")->name == "Amber Revised");
    CHECK(registry.erase("amber"));
    CHECK(!registry.erase("amber"));

    const auto presets = built_in_presets();
    CHECK(presets.size() == 3);
    CHECK(validate(presets.front().palette));

    // Nova UI-core: stateful C ABI over the same Registry (TX OFF).
    lumen_paldata* handle = lumen_paldata_create();
    CHECK(handle != nullptr);
    char buf[262144];
    CHECK(lumen_paldata_state_json(handle, buf, sizeof(buf)) == 1);
    std::string state = buf;
    CHECK(state.find("\"paletteCount\":3") != std::string::npos);
    CHECK(state.find("\"demoSeed\":true") != std::string::npos);
    CHECK(state.find("\"physicalOutputEnabled\":false") !=
          std::string::npos);
    CHECK(state.find("\"codecOk\":true") != std::string::npos);
    CHECK(state.find("\"id\":\"amber\"") != std::string::npos);
    CHECK(state.find("\"key\":\"ember\"") != std::string::npos);
    CHECK(lumen_paldata_add_palette(
              handle, "tramonto", "Tramonto", "warm, sera",
              "0:#1A0B2E,5000:#E54444,10000:#FFD36B", 0, 0, 0) == 1);
    CHECK(lumen_paldata_add_palette(
              handle, "tramonto", "Dup", "",
              "0:#000000,10000:#FFFFFF", 0, 0, 0) == 0);
    CHECK(std::strlen(lumen_paldata_last_error(handle)) > 0);
    // Core rules: stops must span 0..10000 strictly increasing.
    CHECK(lumen_paldata_add_palette(
              handle, "rotta", "Rotta", "",
              "100:#000000,10000:#FFFFFF", 0, 0, 0) == 0);
    CHECK(lumen_paldata_add_palette(
              handle, "rotta", "Rotta", "",
              "0:#000000,5000:#888888,5000:#FFFFFF", 0, 0, 0) == 0);
    CHECK(lumen_paldata_add_palette(
              handle, "rotta", "Rotta", "", "0:nero,10000:#FFFFFF",
              0, 0, 0) == 0);
    CHECK(lumen_paldata_add_palette(
              handle, "rotta", "Rotta", "",
              "0:#000000,10000:#FFFFFF", 9, 0, 0) == 0);
    CHECK(lumen_paldata_replace_palette(
              handle, "tramonto", "Tramonto V2", "warm",
              "0:#1A0B2E,10000:#FFD36B", 1, 1, 1) == 1);
    CHECK(lumen_paldata_replace_palette(
              handle, "missing", "X", "", "0:#000000,10000:#FFFFFF",
              0, 0, 0) == 0);
    CHECK(lumen_paldata_instantiate_preset(handle, "ember",
                                           "ember-1") == 1);
    CHECK(lumen_paldata_instantiate_preset(handle, "nope", "x") == 0);
    CHECK(lumen_paldata_search(handle, "tramonto", "", 1, 0) == 1);
    CHECK(lumen_paldata_state_json(handle, buf, sizeof(buf)) == 1);
    state = buf;
    CHECK(state.find("\"shownPalettes\":1") != std::string::npos);
    CHECK(state.find("Tramonto V2") != std::string::npos);
    CHECK(lumen_paldata_search(handle, "", "warm,evening", 0, 0) == 1);
    CHECK(lumen_paldata_state_json(handle, buf, sizeof(buf)) == 1);
    CHECK(std::string(buf).find("\"shownPalettes\":1") !=
          std::string::npos); // only amber keeps both tags
    CHECK(lumen_paldata_search(handle, "", "", 9, 0) == 0);
    CHECK(lumen_paldata_search(handle, "", "", 2, 1) == 1);
    // Codec snapshot round-trip = undo substrate; garbage refused.
    char snap[262144];
    CHECK(lumen_paldata_encode(handle, snap, sizeof(snap)) == 1);
    CHECK(std::string(snap).find("LUMEN-PALDATA-SNAPSHOT/2\n") == 0);
    CHECK(lumen_paldata_remove_palette(handle, "tramonto") == 1);
    CHECK(lumen_paldata_remove_palette(handle, "tramonto") == 0);
    CHECK(lumen_paldata_decode(handle, "garbage") == 0);
    CHECK(lumen_paldata_decode(handle, snap) == 1);
    CHECK(lumen_paldata_state_json(handle, buf, sizeof(buf)) == 1);
    CHECK(std::string(buf).find("\"paletteCount\":5") !=
          std::string::npos);
    // Import merges atomically; duplicate ids refused whole.
    const auto extra = export_palette(Palette{
        "extra", "Extra", {}, {{0, 0u}, {10000, 0xFFFFFFFFu}}, {}});
    CHECK(extra.has_value());
    CHECK(lumen_paldata_import_data(handle, extra->c_str()) == 1);
    CHECK(lumen_paldata_import_data(handle, extra->c_str()) == 0);
    CHECK(lumen_paldata_state_json(handle, buf, 16) == 0); // too small
    lumen_paldata_destroy(handle);
    lumen_paldata_destroy(nullptr);
    CHECK(lumen_paldata_add_palette(nullptr, "a", "A", "",
                                    "0:#000000,10000:#FFFFFF",
                                    0, 0, 0) == 0);


    // --- Depth S11.91 (Nova): locked/favorite/note/order/batch/
    // templates/report/import-policy/AI/teach, codec /2 + /1 decode.
    {
        Registry reg;
        Palette a = sample_palette();
        a.favorite = true;
        a.note = "nota prova";
        CHECK(reg.insert(a));
        Palette b{"blu", "Blu", {"cool"},
                  {{0, 0x061B3AFFu}, {10000, 0x9AE8D2FFu}}, {}};
        CHECK(reg.insert(b));
        const auto exp2 = reg.export_data();
        CHECK(exp2 && exp2->find("LUMEN-PALDATA/2\n") == 0);
        Registry reg2;
        CHECK(reg2.import_data(*exp2));
        CHECK(reg2.get("amber")->favorite);
        CHECK(reg2.get("amber")->note == "nota prova");
        CHECK(reg2.registry_order() ==
              std::vector<std::string>({"amber", "blu"}));
        // Legacy /1: strip meta records, defaults on decode.
        std::string v1 = "LUMEN-PALDATA/1\n";
        {
            std::size_t pos = exp2->find('\n') + 1;
            while (pos < exp2->size()) {
                const std::size_t eol = exp2->find('\n', pos);
                const std::string line = exp2->substr(
                    pos, eol == std::string::npos ? std::string::npos
                                                  : eol - pos);
                if (line.rfind("M\t", 0) != 0) v1 += line + "\n";
                if (eol == std::string::npos) break;
                pos = eol + 1;
            }
        }
        Registry regv1;
        CHECK(regv1.import_data(v1));
        CHECK(!regv1.get("amber")->favorite);
        CHECK(regv1.get("amber")->note.empty());
        // Locked guards.
        CHECK(reg.set_locked("amber", true));
        Palette edited = a;
        edited.name = "Changed";
        CHECK(!reg.replace(edited));
        CHECK(!reg.erase("amber"));
        CHECK(!reg.move("amber", 1));
        CHECK(!reg.rename_id("amber", "amber2"));
        CHECK(!reg.set_note("amber", "x"));
        CHECK(reg.set_favorite("amber", true));  // non-destructive
        auto copy = reg.duplicate("amber", "amber-copy");
        CHECK(copy && !copy->locked);
        CHECK(reg.insert(*copy));
        CHECK(reg.move("amber-copy", 0));
        CHECK(reg.registry_order().front() == "amber-copy");
        CHECK(reg.rename_id("amber-copy", "copia"));
        CHECK(!reg.rename_id("copia", "blu"));
        // Search filters/sorts.
        CHECK(reg.search(Filter{"", {}, SortBy::Registry, false, true,
                                false}).size() == 2);
        CHECK(reg.search(Filter{"", {}, SortBy::Registry, false, false,
                                true}).size() == 1);
        CHECK(reg.search(Filter{"nota", {}, SortBy::Id, false}).size() == 2);
        const auto fav_sort =
            reg.search(Filter{"", {}, SortBy::Favorite, false});
        CHECK(fav_sort.front().favorite);
        // Batch locked/missing/skipped counted.
        auto batch = reg.batch({"amber", "blu", "ghost"}, "add-tag",
                               "show", 0);
        CHECK(batch.valid && batch.changed == 1 && batch.locked == 1 &&
              batch.missing == 1);
        batch = reg.batch({"blu"}, "add-tag", "show", 0);
        CHECK(batch.skipped == 1);
        batch = reg.batch({"blu"}, "prefix-name", "X ", 0);
        CHECK(batch.changed == 1 &&
              reg.get("blu")->name.rfind("X ", 0) == 0);
        batch = reg.batch({"blu"}, "remove-tag", "show", 0);
        CHECK(batch.changed == 1);
        batch = reg.batch({"amber"}, "lock", "", 0);  // explicit unlock
        CHECK(batch.changed == 1 && !reg.get("amber")->locked);
        batch = reg.batch({"blu"}, "bogus", "", 0);
        CHECK(!batch.valid);
        // Import policies.
        const auto incoming = export_palettes({a, Palette{
            "verde", "Verde", {}, {{0, 0u}, {10000, 0xFFFFFFFFu}}, {}}});
        CHECK(incoming.has_value());
        ImportResult ir;
        CHECK(reg.import_data_policy(*incoming, ImportPolicy::SkipExisting,
                                     &ir));
        CHECK(ir.added == 1 && ir.skipped == 1);
        CHECK(reg.set_locked("verde", true));
        CHECK(reg.import_data_policy(*incoming,
                                     ImportPolicy::ReplaceUnlocked, &ir));
        CHECK(ir.replaced == 1 && ir.skipped == 1);
        CHECK(reg.import_data_policy(*incoming,
                                     ImportPolicy::RenameIncoming, &ir));
        CHECK(ir.renamed == 2 && reg.get("amber-2").has_value());
        CHECK(!reg.import_data_policy(*incoming, ImportPolicy::Reject,
                                      &ir));
        // Report + stats.
        CHECK(reg.report(0)->find("TX OFF") != std::string::npos);
        CHECK(reg.report(1)->find("id,name,tags") == 0);
        CHECK(reg.report(2)->find("| id |") != std::string::npos);
        CHECK(!reg.report(9).has_value());
        const auto stats = reg.stats();
        CHECK(stats.palettes == reg.size() && stats.locked >= 1);
        CHECK(stats.issue_count == stats.diagnostics.size());
        // Templates.
        TemplateRegistry templates;
        Palette proto = b;
        proto.id = "base-blu";
        proto.name = "Base blu";
        CHECK(templates.add(Template{"Base blu", proto}));
        CHECK(!templates.add(Template{"Base blu", proto}));
        auto inst = templates.instantiate("Base blu", "blu-2");
        CHECK(inst && inst->id == "blu-2" && !inst->locked);
        CHECK(templates.rename("Base blu", "Blu base"));
        CHECK(templates.find("Blu base") != nullptr);
        CHECK(templates.erase("Blu base"));
        CHECK(!templates.instantiate("Blu base", "x").has_value());
        // AI propose/preview/teach/apply (model only, TX OFF).
        PaletteRequest request;
        request.mood = "warm sunset";
        request.tags = {"warm"};
        request.stop_count = 5;
        TeachFeedback teach;
        auto proposal = propose_palette(reg, request, teach);
        CHECK(proposal.valid && proposal.score >= 60);
        CHECK(proposal.palette.stops.size() == 5);
        CHECK(proposal.explain.find("TX OFF") != std::string::npos);
        CHECK(preview_palette(reg, proposal.palette)
                  .find("TX OFF") != std::string::npos);
        Palette dup = proposal.palette;
        dup.id = "amber";
        CHECK(preview_palette(reg, dup).find("gia presente") !=
              std::string::npos);
        teach.rejected = 1;
        teach.rejected_signatures.push_back(
            palette_signature(proposal.palette));
        auto proposal2 = propose_palette(reg, request, teach);
        CHECK(proposal2.valid &&
              palette_signature(proposal2.palette) !=
                  palette_signature(proposal.palette));
        Palette applied = proposal2.palette;
        applied.id = "ai-warm-1";
        CHECK(reg.insert(applied));
        request.cyclic = true;
        auto cyc = propose_palette(reg, request, TeachFeedback{});
        CHECK(cyc.valid && cyc.palette.stops.front().rgba ==
                               cyc.palette.stops.back().rgba);
    }
    // C ABI depth surface.
    {
        lumen_paldata* h = lumen_paldata_create();
        CHECK(h != nullptr);
        char buf2[262144];
        CHECK(lumen_paldata_state_json(h, buf2, sizeof(buf2)) == 1);
        std::string st = buf2;
        CHECK(st.find("\"lockedCount\":1") != std::string::npos);
        CHECK(st.find("\"favoriteCount\":1") != std::string::npos);
        CHECK(st.find("Tramonto base") != std::string::npos);
        CHECK(lumen_paldata_remove_palette(h, "signal-step") == 0);
        CHECK(lumen_paldata_set_locked(h, "signal-step", 0) == 1);
        CHECK(lumen_paldata_remove_palette(h, "signal-step") == 1);
        CHECK(lumen_paldata_duplicate_palette(h, "amber",
                                              "amber-copy") == 1);
        CHECK(lumen_paldata_move_palette(h, "amber-copy", 0) == 1);
        CHECK(lumen_paldata_rename_palette(h, "amber-copy",
                                           "copia") == 1);
        CHECK(lumen_paldata_set_note(h, "copia", "nota C") == 1);
        CHECK(lumen_paldata_set_favorite(h, "copia", 1) == 1);
        CHECK(lumen_paldata_add_template(h, "Mio template",
                                         "copia") == 1);
        CHECK(lumen_paldata_instantiate_template(h, "Mio template",
                                                 "da-template") == 1);
        CHECK(lumen_paldata_rename_template(h, "Mio template",
                                            "Template rinominato") == 1);
        CHECK(lumen_paldata_remove_template(
                  h, "Template rinominato") == 1);
        CHECK(lumen_paldata_batch(h, "add-tag", "amber,copia,ghost",
                                  "show", 0) == 1);
        CHECK(lumen_paldata_report(h, 1) == 1);
        CHECK(lumen_paldata_search_filters(h, "", "", 3, 0, 1, 0) == 1);
        CHECK(lumen_paldata_save_search(h, "preferite") == 1);
        CHECK(lumen_paldata_search_filters(h, "", "", 1, 0, 0, 0) == 1);
        CHECK(lumen_paldata_apply_saved_search(h, "preferite") == 1);
        CHECK(lumen_paldata_delete_saved_search(h, "preferite") == 1);
        CHECK(lumen_paldata_propose(h, "ocean", "cool", 5, 0, 0) == 1);
        CHECK(lumen_paldata_preview_proposal(h, "ai-ocean-1") == 1);
        CHECK(lumen_paldata_apply_proposal(h, "ai-ocean-1") == 1);
        CHECK(lumen_paldata_apply_proposal(h, "ai-ocean-1") == 0);
        CHECK(lumen_paldata_teach(h, 0) == 1);
        CHECK(lumen_paldata_teach(h, 1) == 1);
        CHECK(lumen_paldata_teach(h, 2) == 1);
        CHECK(lumen_paldata_teach(h, 9) == 0);
        char snap2[262144];
        CHECK(lumen_paldata_encode(h, snap2, sizeof(snap2)) == 1);
        CHECK(std::string(snap2).find("LUMEN-PALDATA-SNAPSHOT/2\n") == 0);
        lumen_paldata* h2 = lumen_paldata_create();
        CHECK(lumen_paldata_decode(h2, snap2) == 1);
        char snap3[262144];
        CHECK(lumen_paldata_encode(h2, snap3, sizeof(snap3)) == 1);
        CHECK(std::string(snap2) == std::string(snap3));
        // Legacy registry codec still decodes as snapshot.
        const auto legacy = export_palette(sample_palette());
        CHECK(lumen_paldata_decode(h2, legacy->c_str()) == 1);
        CHECK(lumen_paldata_state_json(h2, buf2, sizeof(buf2)) == 1);
        CHECK(std::string(buf2).find("\"paletteCount\":1") !=
              std::string::npos);
        lumen_paldata_destroy(h);
        lumen_paldata_destroy(h2);
    }

    std::cout << "CHECK PASS " << passed << "/" << checks << '\n';
    return passed == checks ? 0 : 1;
}
