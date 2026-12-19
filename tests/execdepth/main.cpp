#include "lumen/engine/execdepth.hpp"
#include "lumen/engine/execdepth_c.h"
#include <chrono>
#include <iostream>
#include <string>
#include <string_view>
namespace { std::size_t checks = 0, failures = 0;
void check(bool c, std::string_view label) { ++checks;
    if (!c) { ++failures; std::cerr << "FAIL: " << label << '\n'; } } }
int main(int argc, char** argv) {
    using namespace lumen::engine::execdepth;
    Registry reg; std::string err;
    Assignment a; a.id = "main-1"; a.name = "Main One"; a.page = 1; a.slot = 1;
    a.sequence_id = 1; a.priority = 20; a.fixed = true; a.kill_protect = true;
    a.tags = {"Show", "main", "show"}; a.favorite = true;
    check(reg.put(a, &err), "insert assignment");
    check(reg.find("main-1")->tags.size() == 2, "tags normalized unique");
    Assignment bad = a; bad.id = "Bad Id"; check(!reg.put(bad, &err) && !err.empty(), "slug refused named");
    bad = a; bad.id = "x1"; bad.page = 0; check(!reg.put(bad, &err), "page range refused");
    bad.page = 1; bad.slot = 65; check(!reg.put(bad, &err), "slot range refused");
    bad.slot = 2; bad.priority = 101; check(!reg.put(bad, &err), "priority range refused");
    bad.priority = 0; bad.fader_mode = 8; check(!reg.put(bad, &err), "fader range refused");
    bad.fader_mode = 0; bad.button_mode = 10; check(!reg.put(bad, &err), "button range refused");
    Assignment b; b.id = "wash-1"; b.name = "Wash"; b.page = 1; b.slot = 2;
    b.sequence_id = 2; b.tags = {"show"};
    check(reg.put(b), "insert second");
    Assignment c; c.id = "lock-1"; c.name = "Locked"; c.page = 2; c.slot = 1;
    c.sequence_id = 0; c.priority = 90; c.locked = true;
    check(reg.put(c), "insert locked (untagged super-pri unassigned)");
    check(reg.search(Filter{"main", -1, "show", false, false}).size() == 1, "search text+tag");
    check(reg.search(Filter{"", 2, "", false, false}).size() == 1, "search page");
    check(reg.search(Filter{"", -1, "", true, false}).size() == 1, "search favorites");
    check(reg.search(Filter{"", -1, "", false, true}).size() == 1, "search locked");
    auto by_pri = reg.search({}, Sort::priority, false);
    check(by_pri.size() == 3 && by_pri[0].id == "lock-1", "sort priority desc");
    auto by_cell = reg.search({}, Sort::page_slot, true);
    check(by_cell[0].id == "main-1" && by_cell[2].id == "lock-1", "sort page/slot");
    check(reg.registry_order().front() == "main-1", "registry order");
    check(!reg.erase("lock-1", &err), "locked erase refused");
    check(!reg.move("lock-1", 0, &err), "locked move refused");
    check(!reg.rename_id("lock-1", "lock-2", &err), "locked rename refused");
    check(!reg.set_note("lock-1", "n", &err), "locked note refused");
    check(!reg.set_favorite("lock-1", true, &err), "locked favorite refused");
    Assignment edit = *reg.find("lock-1"); edit.name = "Hacked";
    check(!reg.put(edit, &err), "locked edit refused");
    check(reg.set_locked("lock-1", false), "explicit unlock reaches locked");
    check(reg.set_note("lock-1", "nota operatore"), "note after unlock");
    check(reg.move("lock-1", 0) && reg.registry_order().front() == "lock-1", "move drag order");
    auto dup = reg.duplicate("main-1", "main-2", &err);
    check(dup && !dup->locked && dup->slot == 3 && dup->page == 1, "duplicate next free slot unlocked");
    check(!reg.duplicate("main-1", "main-2", &err), "duplicate existing refused");
    check(reg.rename_id("main-2", "main-3"), "rename id");
    check(reg.put_template({"tpl-1", "Tpl", 7, 0, 2, 1, false, false, 2, {"fx"}}, &err), "put template");
    check(reg.apply_template("wash-1", "tpl-1") && reg.find("wash-1")->sequence_id == 7, "apply template keeps cell");
    check(reg.find("wash-1")->name == "Wash" && reg.find("wash-1")->slot == 2, "apply template keeps name/cell");
    check(reg.add_template_from("tpl-2", "From main", "main-1", &err), "template from assignment");
    check(reg.rename_template("tpl-2", "Renamed"), "rename template");
    Assignment created;
    check(reg.instantiate_template("tpl-2", "main-9", "Main Nine", 3, 1, &created, &err)
        && created.page == 3 && created.priority == 20, "instantiate template on page/slot");
    check(!reg.instantiate_template("tpl-2", "main-9", "Again", 3, 2, nullptr, &err), "instantiate existing refused");
    check(!reg.instantiate_template("tpl-2", "main-10", "Bad", 0, 1, nullptr, &err), "instantiate bad page refused");
    auto batch = reg.batch({"main-1", "lock-1", "missing"}, "add-tag", "live", 0, &err);
    check(batch.valid && batch.changed == 2 && batch.missing == 1, "batch add-tag counted");
    reg.set_locked("lock-1", true);
    batch = reg.batch({"main-1", "lock-1"}, "delete", "", 0, &err);
    check(batch.changed == 1 && batch.locked == 1 && reg.find("lock-1"), "batch delete locked-safe");
    batch = reg.batch({"wash-1"}, "set-priority", "", 20, &err);
    check(batch.changed == 1 && reg.find("wash-1")->priority == 20, "batch set-priority");
    batch = reg.batch({"wash-1"}, "shift-page", "", 1, &err);
    check(batch.changed == 1 && reg.find("wash-1")->page == 2, "batch shift-page");
    batch = reg.batch({"wash-1"}, "shift-page", "", 99, &err);
    check(!batch.valid, "batch shift-page range refused");
    batch = reg.batch({"wash-1"}, "bogus", "", 0, &err);
    check(!batch.valid && !err.empty(), "batch unknown op refused");
    batch = reg.batch({"wash-1"}, "lock", "", 1, &err);
    check(batch.changed == 1 && reg.find("wash-1")->locked, "batch lock explicit");
    // Collision diagnostic: same page/slot different id.
    Assignment col; col.id = "col-1"; col.name = "Collision"; col.page = 2; col.slot = 1;
    col.sequence_id = 9; col.tags = {"x"}; reg.put(col);
    auto st = reg.stats();
    check(st.assignments == reg.count() && st.locked >= 2 && st.pages >= 2, "stats counts");
    bool super = false, collision = false, unassigned = false;
    for (auto& d : st.diagnostics) { super |= d.rfind("super-priority", 0) == 0;
        collision |= d.rfind("page-slot-collision", 0) == 0;
        unassigned |= d.rfind("unassigned-sequence", 0) == 0; }
    check(super, "diagnostics super-priority named");
    check(collision, "diagnostics page-slot collision named");
    check(unassigned, "diagnostics unassigned-sequence named");
    { Registry u; Assignment q; q.id = "u1"; q.name = "U"; q.sequence_id = 1; u.put(q);
      check(u.stats().diagnostics.size() == 1, "diagnostics untagged exact"); }
    for (int fmt = 0; fmt < 3; ++fmt) { auto r = reg.report(fmt, &err);
        check(r && r->find("lock-1") != std::string::npos, "report format"); }
    check(!reg.report(9, &err), "report bad format refused");
    std::string codec = reg.export_data();
    check(codec.rfind("LUMEN-EXECDEPTH-2\n", 0) == 0, "codec /2 header");
    Registry reg2; check(reg2.import_data(codec, &err), "codec import");
    check(reg2.assignments() == reg.assignments() && reg2.templates() == reg.templates(), "codec round-trip exact");
    check(reg2.registry_order() == reg.registry_order(), "codec order round-trip");
    Registry reg3; check(!reg3.import_data("garbage", &err), "codec garbage refused");
    std::string legacy = "LUMEN-EXECDEPTH-1\nassignment\told-1\tOld\t1\t1\t1\t0\t0\t0\t0\t0\t0\tmain\n";
    Registry reg4; check(reg4.import_data(legacy, &err) && reg4.find("old-1")
        && !reg4.find("old-1")->locked, "codec /1 decodes default meta");
    ImportResult ir;
    check(!reg.import_policy(codec, ImportPolicy::Reject, &ir, &err), "import reject existing");
    check(reg.import_policy(codec, ImportPolicy::SkipExisting, &ir, &err) && ir.skipped == reg.count(), "import skip counted");
    std::size_t before = reg.count();
    check(reg.import_policy(codec, ImportPolicy::RenameIncoming, &ir, &err)
        && ir.renamed == before && reg.count() == before * 2, "import rename counted");
    Registry reg5; Assignment keep; keep.id = "keep"; keep.name = "Keep"; keep.locked = true;
    keep.sequence_id = 1; reg5.put(keep);
    std::string inc = "LUMEN-EXECDEPTH-2\nassignment\tkeep\tChanged\t1\t1\t2\t0\t0\t0\t0\t0\t0\t\n"
                      "assignment\tnew-1\tNew\t1\t2\t3\t0\t0\t0\t0\t0\t0\t\n";
    check(reg5.import_policy(inc, ImportPolicy::ReplaceUnlocked, &ir, &err)
        && ir.added == 1 && ir.skipped == 1 && reg5.find("keep")->name == "Keep",
        "import replace-unlocked locked-safe");
    // AI 6/6 core: propose/preview/teach/explain (+read/apply C/bridge).
    Request req; req.purpose = "main"; req.tags = {"show"}; req.energy = 80; req.favorite = true;
    auto prop = propose(reg5, req);
    check(prop.valid && prop.assignment.fixed && prop.assignment.priority <= 20 && prop.score > 0,
          "AI propose main capped scored");
    check(prop.assignment.slot == 3, "AI propose first free slot");
    check(prop.explain.find("TX OFF") != std::string::npos, "AI explain envelope");
    check(preview(reg5, prop.assignment).find("valid") == 0, "AI preview valid");
    Request inh; inh.purpose = "inhibit"; inh.energy = 100;
    auto ip = propose(reg5, inh);
    check(ip.valid && ip.assignment.fader_mode == 5 && ip.assignment.sequence_id == 0,
          "AI inhibit seq0 envelope");
    TeachFeedback teach; teach.rejected = 1;
    teach.rejected_signatures = {signature(prop.assignment)};
    auto prop2 = propose(reg5, req, teach);
    check(prop2.valid && signature(prop2.assignment) != signature(prop.assignment),
          "AI teach rejected signature excluded variant shifts");
    Assignment super_p; super_p.id = "s1"; super_p.name = "S"; super_p.priority = 90;
    super_p.sequence_id = 1;
    check(preview(reg5, super_p).find("super-priority-warning") != std::string::npos,
          "preview super-priority warning");
    check(preview(reg5, keep).find("duplicate-id") != std::string::npos, "preview duplicate-id");
    // C API: seed, state, propose/apply/teach, saved search, snapshot.
    auto* h = lumen_execdepth_create(); check(h != nullptr, "C create seed");
    char buf[262144];
    check(lumen_execdepth_state_json(h, buf, sizeof buf) == 1
        && std::string(buf).find("\"outputBlocked\":true") != std::string::npos, "C state output blocked");
    check(std::string(buf).find("factory-main") != std::string::npos, "C seed factory locked");
    check(lumen_execdepth_remove_assignment(h, "factory-main") == 0, "C locked remove refused");
    check(lumen_execdepth_propose(h, "party", "show", 1, 90) == 1, "C AI propose");
    check(lumen_execdepth_preview_proposal(h, "") == 1, "C AI preview");
    check(lumen_execdepth_apply_proposal(h, "") == 1, "C AI apply validated insert");
    check(lumen_execdepth_propose(h, "wash", "", 0, 20) == 1, "C AI propose 2");
    check(lumen_execdepth_teach(h, 1) == 1, "C AI teach reject");
    check(lumen_execdepth_search_filters(h, "factory", -1, "", 3, 0, 0, 0) == 1, "C search");
    check(lumen_execdepth_save_search(h, "factory") == 1, "C save search");
    check(lumen_execdepth_apply_saved_search(h, "factory") == 1, "C apply saved search");
    check(lumen_execdepth_delete_saved_search(h, "factory") == 1, "C delete saved search");
    check(lumen_execdepth_encode(h, buf, sizeof buf) == 1, "C snapshot encode");
    std::string snap = buf;
    auto* h2 = lumen_execdepth_create();
    check(lumen_execdepth_decode(h2, snap.c_str()) == 1, "C snapshot decode");
    check(lumen_execdepth_decode(h2, "corrupt") == 0, "C corrupt decode refused");
    lumen_execdepth_destroy(h); lumen_execdepth_destroy(h2);
    if (argc > 1 && std::string_view(argv[1]) == "--bench") {
        for (int n : {1000, 5000}) {
            Registry big;
            for (int i = 0; i < n; ++i) { Assignment p; p.id = "p" + std::to_string(i);
                p.name = "Assignment " + std::to_string(i);
                p.page = 1 + (i / 64) % 64; p.slot = 1 + i % 64;
                p.sequence_id = 1 + i % 999; p.priority = (i % 41) - 20;
                p.tags = {"show", "t" + std::to_string(i % 20)};
                p.favorite = i % 10 == 0; big.put(p); }
            std::vector<std::string> ids;
            for (int i = 0; i < n; ++i) ids.push_back("p" + std::to_string(i));
            auto bench = [&](const char* label, auto&& fn) {
                auto t0 = std::chrono::steady_clock::now(); fn();
                double ms = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - t0).count();
                std::cout << "BENCH N=" << n << " " << label << " " << ms << " ms"
                          << (n == 1000 ? (ms < 16.0 ? " PASS<16" : " FAIL>=16")
                                        : " sync-declared") << '\n';
                if (n == 1000) check(ms < 16.0, label); };
            std::size_t sink = 0; std::string exported;
            bench("search", [&]{ sink = big.search(Filter{"assignment 99", -1, "show", false, false}).size(); });
            bench("registry-sort", [&]{ sink = big.search({}, Sort::registry).size(); });
            bench("propose", [&]{ sink = std::size_t(propose(big, req).score); });
            bench("batch-add-tag", [&]{ sink = big.batch(ids, "add-tag", "bench", 0).changed; });
            bench("report", [&]{ exported = big.report(0).value_or(""); });
            bench("export", [&]{ exported = big.export_data(); });
            bench("import", [&]{ Registry t; sink = t.import_data(exported) ? t.count() : 0; });
            std::cout << "BENCH sink=" << sink << " bytes=" << exported.size() << '\n';
        }
    }
    std::cout << "execdepth: " << (checks - failures) << "/" << checks << " checks\n";
    return failures ? 1 : 0;
}
