// S08.01 seldepth depth tests (CP420): selection order transform
// registry (original/fan/wing/shuffle/...), locked-safe ops,
// batch/report/import-policy, user templates, AI
// propose/preview/teach, codec /2 + /1 decode, diagnostics,
// perf bench (--bench). Registry data only, TX OFF.
#include "lumen/selsync/seldepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::seldepth;
static int checks = 0, fails = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++fails; \
    std::printf("FAIL %d: %s\n", __LINE__, #c); } } while (0)
static SelTransform mk(const char* id, int mode = 1, int seed = 0) {
    SelTransform a; a.id = id; a.name = std::string("Sel ") + id;
    a.mode = mode; a.seed = seed; a.wings = 2; a.mirror = true;
    a.tags = {"show"};
    return a;
}
int main(int argc, char** argv) {
    bool bench = argc > 1 && std::strcmp(argv[1], "--bench") == 0;
    std::string e;
    Registry r;
    CHECK(r.put(mk("orig", 0), &e));
    auto wing = mk("wing", 2); wing.blocks = 2; wing.groups = 2;
    CHECK(r.put(wing, &e));
    CHECK(r.put(mk("shuf", 3, 42), &e));
    CHECK(r.count() == 3);
    // validation edge cases
    auto bad = mk("Bad Id"); CHECK(!r.put(bad, &e) && !e.empty());
    bad = mk("x"); bad.mode = 10; CHECK(!r.put(bad, &e));
    bad = mk("x"); bad.filter = 3; CHECK(!r.put(bad, &e));
    bad = mk("x"); bad.seed = 1000000; CHECK(!r.put(bad, &e));
    bad = mk("x"); bad.step = 0; CHECK(!r.put(bad, &e));
    bad = mk("x"); bad.step = 33; CHECK(!r.put(bad, &e));
    bad = mk("x"); bad.blocks = 65; CHECK(!r.put(bad, &e));
    bad = mk("x"); bad.wings = 9; CHECK(!r.put(bad, &e));
    bad = mk("x"); bad.groups = 65; CHECK(!r.put(bad, &e));
    bad = mk("x"); bad.centre = 4; CHECK(!r.put(bad, &e));
    bad = mk("x"); bad.scope = 3; CHECK(!r.put(bad, &e));
    bad = mk("x"); bad.source = 5; CHECK(!r.put(bad, &e));
    bad = mk("x"); bad.tags = {"a,b"}; CHECK(!r.put(bad, &e));
    // locked-safe
    CHECK(r.set_locked("orig", true, &e));
    CHECK(!r.erase("orig", &e));
    CHECK(!r.set_favorite("orig", true, &e));
    CHECK(!r.set_note("orig", "n", &e));
    CHECK(!r.move("orig", 2, &e));
    CHECK(!r.rename_id("orig", "origx", &e));
    auto edit = mk("orig", 0); edit.step = 2;
    CHECK(!r.put(edit, &e));
    CHECK(r.set_locked("orig", false, &e));
    CHECK(r.set_favorite("orig", true, &e));
    CHECK(r.set_note("orig", "ordine catturato", &e));
    // duplicate shuffle -> next free seed, unlocked copy
    auto dup = r.duplicate("shuf", "shuf-copy", &e);
    CHECK(dup && dup->seed == 43 && !dup->locked);
    CHECK(!r.duplicate("shuf", "shuf-copy", &e));
    auto dup2 = r.duplicate("wing", "wing-copy", &e);
    CHECK(dup2 && dup2->seed == 0);
    // move / rename / registry order
    CHECK(r.move("wing", 0, &e));
    CHECK(r.registry_order().front() == "wing");
    CHECK(r.rename_id("wing", "wing-renamed", &e));
    CHECK(r.find("wing-renamed").has_value());
    // search/filter/sort
    Filter f; f.text = "shuf"; CHECK(r.search(f).size() == 2);
    f = {}; f.mode = 7; CHECK(r.search(f).empty());
    f = {}; f.mode = 3; CHECK(r.search(f, Sort::mode).size() == 2);
    f = {}; f.tag = "show"; CHECK(r.search(f).size() == 5);
    f = {}; f.favorites_only = true; CHECK(r.search(f).size() == 1);
    auto by_mode = r.search({}, Sort::mode);
    CHECK(by_mode.front().mode <= by_mode.back().mode);
    auto by_step = r.search({}, Sort::step, false);
    CHECK(by_step.front().step >= by_step.back().step);
    // templates: factory-style + user template lifecycle
    TransformTemplate t; t.id = "tpl-fan"; t.name = "Fan";
    t.mode = 1; t.wings = 2; t.mirror = true; t.tags = {"fan"};
    CHECK(r.put_template(t, &e));
    CHECK(r.apply_template("wing-renamed", "tpl-fan", &e));
    CHECK(r.find("wing-renamed")->mode == 1);
    CHECK(r.find("wing-renamed")->mirror);
    CHECK(r.add_template_from("tpl-user", "User tpl", "shuf", &e));
    CHECK(!r.add_template_from("tpl-user", "dup", "shuf", &e));
    CHECK(r.rename_template("tpl-user", "User tpl 2", &e));
    SelTransform created;
    CHECK(r.instantiate_template("tpl-user", "shuf2", "Shuffle 2",
                                 3, 99, 0, &created, &e));
    CHECK(created.mode == 3 && created.seed == 99);
    CHECK(!r.instantiate_template("tpl-user", "shuf2", "dup",
                                  3, 100, 0, nullptr, &e));
    CHECK(r.erase_template("tpl-user", &e));
    CHECK(!r.erase_template("tpl-user", &e));
    // batch counted locked/missing/skipped
    CHECK(r.set_locked("shuf2", true, &e));
    auto br = r.batch({"orig", "shuf2", "ghost"}, "add-tag", "live", 0, &e);
    CHECK(br.valid && br.changed == 1 && br.locked == 1 && br.missing == 1);
    br = r.batch({"orig", "wing-renamed"}, "set-step", "", 2, &e);
    CHECK(br.changed == 2 && r.find("orig")->step == 2);
    br = r.batch({"orig"}, "set-mode", "", 6, &e);
    CHECK(br.changed == 1 && r.find("orig")->mode == 6);
    br = r.batch({"orig"}, "set-scope", "", 2, &e);
    CHECK(br.changed == 1 && r.find("orig")->scope == 2);
    br = r.batch({"orig"}, "set-wings", "", 4, &e);
    CHECK(br.changed == 1 && r.find("orig")->wings == 4);
    br = r.batch({"shuf"}, "shift-seed", "", 8, &e);
    CHECK(br.changed == 1 && r.find("shuf")->seed == 50);
    br = r.batch({"orig"}, "bogus", "", 0, &e);
    CHECK(!br.valid);
    br = r.batch({"orig"}, "prefix-name", "A ", 0, &e);
    CHECK(br.changed == 1);
    br = r.batch({"orig"}, "lock", "", 1, &e);
    CHECK(br.changed == 1 && r.find("orig")->locked);
    br = r.batch({"orig"}, "lock", "", 0, &e);
    CHECK(br.changed == 1 && !r.find("orig")->locked);
    // diagnostics
    Registry d;
    auto noseed = mk("noseed", 3, 0); noseed.tags = {};
    CHECK(d.put(noseed, &e));
    auto origp = mk("origp", 0); origp.filter = 1; CHECK(d.put(origp, &e));
    auto col1 = mk("col1", 2); col1.mirror = false; CHECK(d.put(col1, &e));
    auto col2 = mk("col2", 2); col2.mirror = false; CHECK(d.put(col2, &e));
    auto st = d.stats();
    CHECK(st.entries == 4 && st.issue_count >= 4);
    bool has_seed = false, has_col = false, has_wing = false;
    for (auto& s : st.diagnostics) {
        if (s.rfind("shuffle-without-seed", 0) == 0) has_seed = true;
        if (s.rfind("signature-collision", 0) == 0) has_col = true;
        if (s.rfind("wing-without-mirror", 0) == 0) has_wing = true;
    }
    CHECK(has_seed && has_col && has_wing);
    // report 3 formats
    CHECK(r.report(0, &e)->find("TX OFF") != std::string::npos);
    CHECK(r.report(1, &e)->find("mode,filter,seed") != std::string::npos);
    CHECK(r.report(2, &e)->find("S08.01") != std::string::npos);
    CHECK(!r.report(3, &e).has_value());
    // codec round-trip + import policies
    std::string data = r.export_data();
    CHECK(data.rfind("LUMEN-SELDEPTH-2\n", 0) == 0);
    Registry r2; CHECK(r2.import_data(data, &e));
    CHECK(r2.count() == r.count() && r2.template_count() == r.template_count());
    CHECK(r2.find("shuf2")->locked);
    CHECK(r2.registry_order() == r.registry_order());
    ImportResult ir;
    CHECK(!r2.import_policy(data, ImportPolicy::Reject, &ir, &e));
    CHECK(r2.import_policy(data, ImportPolicy::SkipExisting, &ir, &e) && ir.skipped >= 1);
    std::size_t before = r2.count();
    CHECK(r2.import_policy(data, ImportPolicy::RenameIncoming, &ir, &e) && ir.renamed >= 1);
    CHECK(r2.count() > before);
    Registry r2b; CHECK(r2b.import_data(data, &e));
    CHECK(r2b.import_policy(data, ImportPolicy::ReplaceUnlocked, &ir, &e));
    CHECK(ir.skipped >= 1);  // locked shuf2 never replaced
    CHECK(!r2.import_data("LUMEN-SELDEPTH-9\n", &e));
    CHECK(!r2.import_data("garbage", &e));
    // legacy /1 decode (no meta fields)
    std::string legacy = "LUMEN-SELDEPTH-1\nsel\told\tOld Fan\t1\t0\t0\t1\t1\t2\t0\t1\t0\t1\t0\t0\t0\t1\tshow\n";
    Registry r3; CHECK(r3.import_data(legacy, &e));
    CHECK(r3.find("old") && !r3.find("old")->locked && r3.find("old")->mirror);
    // AI propose/preview/teach/explain
    Request req; req.purpose = "shuffle"; req.tags = {"show"};
    req.energy = 80; req.favorite = true;
    auto prop = propose(r, req);
    CHECK(prop.valid && prop.score > 0);
    CHECK(prop.entry.mode == 3 && prop.entry.seed == 42);
    CHECK(prop.explain.find("TX OFF") != std::string::npos);
    CHECK(preview(r, prop.entry).find("valid") == 0);
    CHECK(r.put(prop.entry, &e));  // validated undoable insert at bridge
    TeachFeedback teach; teach.rejected = 1;
    teach.rejected_signatures = {signature(prop.entry)};
    auto prop2 = propose(r, req, teach);
    CHECK(prop2.valid && signature(prop2.entry) != signature(prop.entry));
    Request fan_req; fan_req.purpose = "fan"; fan_req.energy = 50;
    auto prop3 = propose(r, fan_req);
    CHECK(prop3.valid && prop3.entry.mode == 1 && prop3.entry.mirror);
    Request orig_req; orig_req.purpose = "original";
    auto prop4 = propose(r, orig_req);
    CHECK(prop4.valid && prop4.entry.mode == 0 && prop4.entry.seed == 0);
    Request wing_req; wing_req.purpose = "wing simmetrico";
    auto prop5 = propose(r, wing_req);
    CHECK(prop5.valid && prop5.entry.mode == 2 && prop5.entry.wings == 2);
    if (bench) {
        for (int n : {1000, 5000}) {
            Registry big;
            for (int i = 0; i < n; ++i) {
                auto a = mk(("sel-" + std::to_string(i)).c_str(),
                            i % 10, (i % 10 == 3) ? i + 1 : 0);
                a.name = "Sel " + std::to_string(i);
                a.step = 1 + (i % 8);
                big.put(a, &e);
            }
            auto t0 = std::chrono::steady_clock::now();
            auto hits = big.search({}, Sort::mode);
            auto t1 = std::chrono::steady_clock::now();
            auto entries = big.entries();
            auto t2 = std::chrono::steady_clock::now();
            auto p = propose(big, req);
            auto t3 = std::chrono::steady_clock::now();
            std::vector<std::string> ids;
            for (int i = 0; i < 100; ++i) ids.push_back("sel-" + std::to_string(i));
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
    std::printf("seldepth: %d/%d checks passed\n", checks - fails, checks);
    return fails ? 1 : 0;
}
