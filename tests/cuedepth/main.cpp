// S12.01 cuedepth depth tests (CP417): part cues & per-attribute
// timing registry, locked-safe ops, batch/report/import-policy,
// user templates, AI propose/preview/teach, codec /2 + /1 decode,
// diagnostics, perf bench (--bench). Registry data only, TX OFF.
#include "lumen/cuedata/cuedepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::cuedepth;
static int checks = 0, fails = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++fails; \
    std::printf("FAIL %d: %s\n", __LINE__, #c); } } while (0)
static CueTiming mk(const char* id, int cue = 100, int part = 0) {
    CueTiming a; a.id = id; a.name = std::string("Cue ") + id;
    a.list_no = 1; a.cue_x100 = cue; a.part = part;
    a.fade_in_ms = 3000; a.fade_out_ms = 3000; a.tags = {"show"};
    return a;
}
int main(int argc, char** argv) {
    bool bench = argc > 1 && std::strcmp(argv[1], "--bench") == 0;
    std::string e;
    Registry r;
    CHECK(r.put(mk("q1", 100), &e));
    auto part = mk("q1p1", 100, 1); part.attr_class = 3;
    part.delay_ms = 1000; part.attr_delay_ms = 1000; part.attr_fade_ms = 1500;
    CHECK(r.put(part, &e));
    CHECK(r.put(mk("q2", 200), &e));
    CHECK(r.count() == 3);
    // validation edge cases
    auto bad = mk("Bad Id"); CHECK(!r.put(bad, &e) && !e.empty());
    bad = mk("x"); bad.part = 64; CHECK(!r.put(bad, &e));
    bad = mk("x"); bad.cue_x100 = -100; CHECK(!r.put(bad, &e));
    bad = mk("x"); bad.fade_in_ms = 600001; CHECK(!r.put(bad, &e));
    bad = mk("x"); bad.follow_ms = -2; CHECK(!r.put(bad, &e));
    bad = mk("x"); bad.attr_class = 8; CHECK(!r.put(bad, &e));
    bad = mk("x"); bad.tracking = 3; CHECK(!r.put(bad, &e));
    bad = mk("x"); bad.trigger = 5; CHECK(!r.put(bad, &e));
    bad = mk("x"); bad.tags = {"a,b"}; CHECK(!r.put(bad, &e));
    // locked-safe
    CHECK(r.set_locked("q1", true, &e));
    CHECK(!r.erase("q1", &e));
    CHECK(!r.set_favorite("q1", true, &e));
    CHECK(!r.set_note("q1", "n", &e));
    CHECK(!r.move("q1", 2, &e));
    CHECK(!r.rename_id("q1", "q1x", &e));
    auto edit = mk("q1", 100); edit.fade_in_ms = 1;
    CHECK(!r.put(edit, &e));
    CHECK(r.set_locked("q1", false, &e));
    CHECK(r.set_favorite("q1", true, &e));
    CHECK(r.set_note("q1", "apertura", &e));
    // duplicate -> next free part
    auto dup = r.duplicate("q1", "q1-copy", &e);
    CHECK(dup && dup->part == 2 && dup->cue_x100 == 100 && !dup->locked);
    CHECK(!r.duplicate("q1", "q1-copy", &e));
    // move / rename / registry order
    CHECK(r.move("q2", 0, &e));
    CHECK(r.registry_order().front() == "q2");
    CHECK(r.rename_id("q2", "q2-renamed", &e));
    CHECK(r.find("q2-renamed").has_value());
    // search/filter/sort
    Filter f; f.text = "q1"; CHECK(r.search(f).size() == 3);
    f = {}; f.list_no = 2; CHECK(r.search(f).empty());
    f = {}; f.tag = "show"; CHECK(r.search(f, Sort::cue).size() == 4);
    f = {}; f.favorites_only = true; CHECK(r.search(f).size() == 2); // q1 + duplicate
    auto by_cue = r.search({}, Sort::cue);
    CHECK(by_cue.front().cue_x100 <= by_cue.back().cue_x100);
    // templates: factory-style + user template lifecycle
    TimingTemplate t; t.id = "tpl-bo"; t.name = "Blackout";
    t.fade_in_ms = 500; t.fade_out_ms = 500; t.attr_class = 1;
    t.tracking = 2; t.block_cue = true; t.tags = {"blackout"};
    CHECK(r.put_template(t, &e));
    CHECK(r.apply_template("q2-renamed", "tpl-bo", &e));
    CHECK(r.find("q2-renamed")->fade_in_ms == 500);
    CHECK(r.find("q2-renamed")->block_cue);
    CHECK(r.add_template_from("tpl-user", "User tpl", "q1p1", &e));
    CHECK(!r.add_template_from("tpl-user", "dup", "q1p1", &e));
    CHECK(r.rename_template("tpl-user", "User tpl 2", &e));
    CueTiming created;
    CHECK(r.instantiate_template("tpl-user", "q5", "Cue 5", 1, 500, 0, &created, &e));
    CHECK(created.attr_class == 3 && created.delay_ms == 1000);
    CHECK(!r.instantiate_template("tpl-user", "q5", "dup", 1, 600, 0, nullptr, &e));
    CHECK(r.erase_template("tpl-user", &e));
    CHECK(!r.erase_template("tpl-user", &e));
    // batch counted locked/missing/skipped
    CHECK(r.set_locked("q5", true, &e));
    auto br = r.batch({"q1", "q5", "ghost"}, "add-tag", "live", 0, &e);
    CHECK(br.valid && br.changed == 1 && br.locked == 1 && br.missing == 1);
    br = r.batch({"q1", "q1p1"}, "set-fade-in", "", 2500, &e);
    CHECK(br.changed == 2 && r.find("q1")->fade_in_ms == 2500);
    br = r.batch({"q1"}, "set-tracking", "", 2, &e);
    CHECK(br.changed == 1 && r.find("q1")->tracking == 2);
    br = r.batch({"q1"}, "shift-list", "", 1, &e);
    CHECK(br.changed == 1 && r.find("q1")->list_no == 2);
    br = r.batch({"q1"}, "bogus", "", 0, &e);
    CHECK(!br.valid);
    br = r.batch({"q1"}, "prefix-name", "A ", 0, &e);
    CHECK(br.changed == 1);
    // diagnostics
    Registry d;
    auto orphan = mk("orphan", 900, 3); orphan.tags = {};
    CHECK(d.put(orphan, &e));
    auto snap = mk("snap", 1000); snap.fade_in_ms = 0; CHECK(d.put(snap, &e));
    auto fol = mk("fol", 1100); fol.trigger = 1; CHECK(d.put(fol, &e));
    auto col = mk("col", 1100); CHECK(d.put(col, &e));
    auto st = d.stats();
    CHECK(st.entries == 4 && st.issue_count >= 4);
    bool has_orphan = false, has_col = false;
    for (auto& s : st.diagnostics) {
        if (s.rfind("part-without-base", 0) == 0) has_orphan = true;
        if (s.rfind("cue-part-collision", 0) == 0) has_col = true;
    }
    CHECK(has_orphan && has_col);
    // report 3 formats
    CHECK(r.report(0, &e)->find("TX OFF") != std::string::npos);
    CHECK(r.report(1, &e)->find("cue_x100") != std::string::npos);
    CHECK(r.report(2, &e)->find("S12.01") != std::string::npos);
    CHECK(!r.report(3, &e).has_value());
    // codec round-trip + import policies
    std::string data = r.export_data();
    CHECK(data.rfind("LUMEN-CUEDEPTH-2\n", 0) == 0);
    Registry r2; CHECK(r2.import_data(data, &e));
    CHECK(r2.count() == r.count() && r2.template_count() == r.template_count());
    CHECK(r2.find("q5")->locked);
    CHECK(r2.registry_order() == r.registry_order());
    ImportResult ir;
    CHECK(!r2.import_policy(data, ImportPolicy::Reject, &ir, &e));
    CHECK(r2.import_policy(data, ImportPolicy::SkipExisting, &ir, &e) && ir.skipped >= 1);
    std::size_t before = r2.count();
    CHECK(r2.import_policy(data, ImportPolicy::RenameIncoming, &ir, &e) && ir.renamed >= 1);
    CHECK(r2.count() > before);
    CHECK(!r2.import_data("LUMEN-CUEDEPTH-9\n", &e));
    CHECK(!r2.import_data("garbage", &e));
    // legacy /1 decode (no meta fields)
    std::string legacy = "LUMEN-CUEDEPTH-1\ncue\told\tOld Cue\t1\t0\t100\t3000\t3000\t0\t-1\t0\t0\t0\t0\t0\t0\t0\tshow\n";
    Registry r3; CHECK(r3.import_data(legacy, &e));
    CHECK(r3.find("old") && !r3.find("old")->locked);
    // AI propose/preview/teach/explain
    Request req; req.purpose = "blackout"; req.tags = {"show"};
    req.energy = 80; req.favorite = true;
    auto prop = propose(r, req);
    CHECK(prop.valid && prop.score > 0);
    CHECK(prop.entry.block_cue && prop.entry.tracking == 2);
    CHECK(prop.explain.find("TX OFF") != std::string::npos);
    CHECK(preview(r, prop.entry).find("valid") == 0);
    CHECK(r.put(prop.entry, &e));  // validated undoable insert at bridge
    TeachFeedback teach; teach.rejected = 1;
    teach.rejected_signatures = {signature(prop.entry)};
    auto prop2 = propose(r, req, teach);
    CHECK(prop2.valid && signature(prop2.entry) != signature(prop.entry));
    Request part_req; part_req.purpose = "part"; part_req.energy = 50;
    auto prop3 = propose(r, part_req);
    CHECK(prop3.valid && prop3.entry.part > 0);
    Request mib_req; mib_req.purpose = "mib";
    auto prop4 = propose(r, mib_req);
    CHECK(prop4.valid && prop4.entry.mib && prop4.entry.fade_in_ms == 0);
    if (bench) {
        for (int n : {1000, 5000}) {
            Registry big;
            for (int i = 0; i < n; ++i) {
                auto a = mk(("cue-" + std::to_string(i)).c_str(),
                            100 + (i % 900) * 100, i % 4);
                a.name = "Cue " + std::to_string(i);
                a.list_no = 1 + (i % 8);
                big.put(a, &e);
            }
            auto t0 = std::chrono::steady_clock::now();
            auto hits = big.search({}, Sort::cue);
            auto t1 = std::chrono::steady_clock::now();
            auto entries = big.entries();
            auto t2 = std::chrono::steady_clock::now();
            auto p = propose(big, req);
            auto t3 = std::chrono::steady_clock::now();
            std::vector<std::string> ids;
            for (int i = 0; i < 100; ++i) ids.push_back("cue-" + std::to_string(i));
            auto bres = big.batch(ids, "add-tag", "bench", 0, &e);
            auto t4 = std::chrono::steady_clock::now();
            auto rep = big.report(1, &e);
            auto t5 = std::chrono::steady_clock::now();
            auto exp = big.export_data();
            auto t6 = std::chrono::steady_clock::now();
            Registry imp; bool imp_ok = imp.import_data(exp, &e);
            auto t7 = std::chrono::steady_clock::now();
            auto ms = [](auto a, auto b) {
                return std::chrono::duration<double, std::milli>(b - a).count(); };
            std::printf("bench N=%d search %.2f registry %.2f propose %.2f "
                        "batch100 %.2f report-csv %.2f export %.2f import %.2f ms/op "
                        "(hits %zu entries %zu valid %d changed %zu rep %zu imp %d)\n",
                        n, ms(t0, t1), ms(t1, t2), ms(t2, t3), ms(t3, t4),
                        ms(t4, t5), ms(t5, t6), ms(t6, t7), hits.size(),
                        entries.size(), int(p.valid), bres.changed,
                        rep ? rep->size() : 0, int(imp_ok));
            CHECK(imp_ok && imp.count() == big.count());
        }
    }
    std::printf("cuedepth: %d/%d checks passed\n", checks - fails, checks);
    return fails ? 1 : 0;
}
