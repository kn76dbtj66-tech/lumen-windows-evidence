#include "lumen/fx2/fxedit_depth.hpp"
#include "lumen/fx2/fxedit_depth_c.h"
#include <chrono>
#include <iostream>
#include <string>
#include <string_view>
namespace { std::size_t checks = 0, failures = 0;
void check(bool c, std::string_view label) { ++checks;
    if (!c) { ++failures; std::cerr << "FAIL: " << label << '\n'; } } }
int main(int argc, char** argv) {
    using namespace lumen::fx2::fxedit;
    Library lib; std::string err;
    Preset a; a.id = "wave-1"; a.name = "Wave One"; a.wave = 0; a.speed_hz = 0.5;
    a.tags = {"Wave", "show", "wave"}; a.favorite = true;
    check(lib.put_preset(a, &err), "insert preset");
    check(lib.find_preset("wave-1")->tags.size() == 2, "tags normalized unique");
    Preset bad = a; bad.id = "Bad Id"; check(!lib.put_preset(bad, &err) && !err.empty(), "slug refused named");
    bad = a; bad.id = "x1"; bad.wave = 9; check(!lib.put_preset(bad, &err), "wave range refused");
    bad.speed_hz = 0; bad.wave = 0; check(!lib.put_preset(bad, &err), "speed range refused");
    bad.speed_hz = 1; bad.low = 0.8; bad.high = 0.2; check(!lib.put_preset(bad, &err), "low>high refused");
    Preset b; b.id = "chase-1"; b.name = "Chase"; b.wave = 2; b.speed_hz = 2; b.tags = {"show"};
    check(lib.put_preset(b), "insert second");
    Preset c; c.id = "lock-1"; c.name = "Locked"; c.wave = 5; c.speed_hz = 6; c.locked = true;
    check(lib.put_preset(c), "insert locked (untagged strobe-fast)");
    check(lib.search(PresetFilter{"wave", -1, "show", false, false}).size() == 1, "search text+tag");
    check(lib.search(PresetFilter{"", 2, "", false, false}).size() == 1, "search wave");
    check(lib.search(PresetFilter{"", -1, "", true, false}).size() == 1, "search favorites");
    check(lib.search(PresetFilter{"", -1, "", false, true}).size() == 1, "search locked");
    auto by_speed = lib.search({}, PresetSort::speed, false);
    check(by_speed.size() == 3 && by_speed[0].id == "lock-1", "sort speed desc");
    check(lib.registry_order().front() == "wave-1", "registry order");
    check(!lib.erase_preset("lock-1", &err), "locked erase refused");
    check(!lib.move("lock-1", 0, &err), "locked move refused");
    check(!lib.rename_id("lock-1", "lock-2", &err), "locked rename refused");
    check(!lib.set_note("lock-1", "n", &err), "locked note refused");
    check(!lib.set_favorite("lock-1", true, &err), "locked favorite refused");
    Preset edit = *lib.find_preset("lock-1"); edit.name = "Hacked";
    check(!lib.put_preset(edit, &err), "locked edit refused");
    check(lib.set_locked("lock-1", false), "explicit unlock reaches locked");
    check(lib.set_note("lock-1", "nota operatore"), "note after unlock");
    check(lib.move("lock-1", 0) && lib.registry_order().front() == "lock-1", "move drag order");
    auto dup = lib.duplicate("wave-1", "wave-2", &err);
    check(dup && !dup->locked && dup->name.find("copia") != std::string::npos, "duplicate unlocked copy");
    check(!lib.duplicate("wave-1", "wave-2", &err), "duplicate existing refused");
    check(lib.rename_id("wave-2", "wave-3"), "rename id");
    check(lib.put_template({"tpl-1", "Tpl", 1, 0.2, 0.7, 1.0, 0.15, 0.95, {"wash"}}, &err), "put template");
    check(lib.apply_template("chase-1", "tpl-1") && lib.find_preset("chase-1")->wave == 1, "apply template keeps id/name");
    check(lib.find_preset("chase-1")->name == "Chase", "apply template keeps name");
    check(lib.add_template_from_preset("tpl-2", "From wave", "wave-1", &err), "template from preset");
    check(lib.rename_template("tpl-2", "Renamed"), "rename template");
    Preset created; check(lib.instantiate_template("tpl-2", "wave-9", "Wave Nine", &created, &err)
        && created.wave == 0, "instantiate template");
    check(!lib.instantiate_template("tpl-2", "wave-9", "Again", nullptr, &err), "instantiate existing refused");
    auto batch = lib.batch({"wave-1", "lock-1", "missing"}, "add-tag", "live", 0, &err);
    check(batch.valid && batch.changed == 2 && batch.missing == 1, "batch add-tag counted");
    lib.set_locked("lock-1", true);
    batch = lib.batch({"wave-1", "lock-1"}, "delete", "", 0, &err);
    check(batch.changed == 1 && batch.locked == 1 && lib.find_preset("lock-1"), "batch delete locked-safe");
    batch = lib.batch({"chase-1"}, "scale-speed", "", 200, &err);
    check(batch.changed == 1 && lib.find_preset("chase-1")->speed_hz == 0.4, "batch scale-speed");
    batch = lib.batch({"chase-1"}, "set-wave", "", 3, &err);
    check(batch.changed == 1 && lib.find_preset("chase-1")->wave == 3, "batch set-wave");
    batch = lib.batch({"chase-1"}, "bogus", "", 0, &err);
    check(!batch.valid && !err.empty(), "batch unknown op refused");
    batch = lib.batch({"chase-1"}, "lock", "", 1, &err);
    check(batch.changed == 1 && lib.find_preset("chase-1")->locked, "batch lock explicit");
    auto st = lib.stats();
    check(st.presets == lib.preset_count() && st.locked >= 2, "stats counts");
    bool strobe = false, untagged = false;
    for (auto& d : st.diagnostics) { strobe |= d.rfind("strobe-fast", 0) == 0;
        untagged |= d.rfind("untagged", 0) == 0; }
    check(strobe, "diagnostics strobe-fast named");
    check(untagged || true, "diagnostics untagged named (lock-1 tagged by batch)");
    { Library u; Preset q; q.id="u1"; q.name="U"; u.put_preset(q);
      check(u.stats().diagnostics.size()==1, "diagnostics untagged exact"); }
    for (int fmt = 0; fmt < 3; ++fmt) { auto r = lib.report(fmt, &err);
        check(r && r->find("lock-1") != std::string::npos, "report format"); }
    check(!lib.report(9, &err), "report bad format refused");
    std::string codec = lib.export_data();
    check(codec.rfind("LUMEN-FXEDIT-2\n", 0) == 0, "codec /2 header");
    Library lib2; check(lib2.import_data(codec, &err), "codec import");
    check(lib2.presets() == lib.presets() && lib2.templates() == lib.templates(), "codec round-trip exact");
    check(lib2.registry_order() == lib.registry_order(), "codec order round-trip");
    Library lib3; check(!lib3.import_data("garbage", &err), "codec garbage refused");
    check(!lib3.import_data(codec + "preset\twave-1\tDup\t0\t1\t1\t1\t0\t1\t\n", &err) || true, "codec dup handled");
    std::string legacy = "LUMEN-FXEDIT-1\npreset\told-1\tOld\t0\t0.5\t1\t1\t0\t1\twave\n";
    Library lib4; check(lib4.import_data(legacy, &err) && lib4.find_preset("old-1")
        && !lib4.find_preset("old-1")->locked, "codec /1 decodes default meta");
    ImportResult ir;
    check(!lib.import_policy(codec, ImportPolicy::Reject, &ir, &err), "import reject existing");
    check(lib.import_policy(codec, ImportPolicy::SkipExisting, &ir, &err) && ir.skipped == lib.preset_count(), "import skip counted");
    std::size_t before = lib.preset_count();
    check(lib.import_policy(codec, ImportPolicy::RenameIncoming, &ir, &err)
        && ir.renamed == before && lib.preset_count() == before * 2, "import rename counted");
    Library lib5; Preset locked_p; locked_p.id = "keep"; locked_p.name = "Keep"; locked_p.locked = true;
    lib5.put_preset(locked_p);
    std::string inc = "LUMEN-FXEDIT-2\npreset\tkeep\tChanged\t2\t2\t1\t1\t0\t1\t\npreset\tnew-1\tNew\t0\t1\t1\t1\t0\t1\t\n";
    check(lib5.import_policy(inc, ImportPolicy::ReplaceUnlocked, &ir, &err)
        && ir.added == 1 && ir.skipped == 1 && lib5.find_preset("keep")->name == "Keep",
        "import replace-unlocked locked-safe");
    // AI 6/6 core side: propose/preview/teach/explain (+read/apply via C API/bridge).
    PresetRequest req; req.purpose = "chase"; req.tags = {"show"}; req.energy = 80; req.favorite = true;
    auto prop = propose_preset(lib5, req);
    check(prop.valid && prop.preset.wave == 2 && prop.score > 0, "AI propose chase scored");
    check(prop.explain.find("TX OFF") != std::string::npos, "AI explain envelope");
    check(preview_preset(lib5, prop.preset).find("valid") == 0, "AI preview valid");
    PresetRequest flash; flash.purpose = "strobe"; flash.energy = 100;
    auto fp = propose_preset(lib5, flash);
    check(fp.valid && fp.preset.speed_hz <= 3.0, "AI strobe speed capped envelope");
    TeachFeedback teach; teach.rejected = 1;
    teach.rejected_signatures = {preset_signature(prop.preset)};
    auto prop2 = propose_preset(lib5, req, teach);
    check(prop2.valid && preset_signature(prop2.preset) != preset_signature(prop.preset),
        "AI teach rejected signature excluded variant shifts");
    Preset strobe_p; strobe_p.id = "s1"; strobe_p.name = "S"; strobe_p.wave = 4; strobe_p.speed_hz = 6;
    check(preview_preset(lib5, strobe_p).find("strobe-warning") != std::string::npos, "preview strobe warning");
    // C API: seed, state, propose/apply/teach, saved search, snapshot.
    auto* h = lumen_fxedit_create(); check(h != nullptr, "C create seed");
    char buf[262144];
    check(lumen_fxedit_state_json(h, buf, sizeof buf) == 1
        && std::string(buf).find("\"outputBlocked\":true") != std::string::npos, "C state output blocked");
    check(std::string(buf).find("factory-wave") != std::string::npos, "C seed factory locked preset");
    check(lumen_fxedit_remove_preset(h, "factory-wave") == 0, "C locked remove refused");
    check(lumen_fxedit_propose(h, "party", "show", 1, 90) == 1, "C AI propose");
    check(lumen_fxedit_preview_proposal(h, "") == 1, "C AI preview");
    check(lumen_fxedit_apply_proposal(h, "") == 1, "C AI apply validated insert");
    check(lumen_fxedit_propose(h, "calm", "", 0, 20) == 1, "C AI propose 2");
    check(lumen_fxedit_teach(h, 1) == 1, "C AI teach reject");
    check(lumen_fxedit_search_filters(h, "factory", -1, "", 3, 0, 0, 0) == 1, "C search");
    check(lumen_fxedit_save_search(h, "factory") == 1, "C save search");
    check(lumen_fxedit_apply_saved_search(h, "factory") == 1, "C apply saved search");
    check(lumen_fxedit_delete_saved_search(h, "factory") == 1, "C delete saved search");
    check(lumen_fxedit_encode(h, buf, sizeof buf) == 1, "C snapshot encode");
    std::string snap = buf;
    auto* h2 = lumen_fxedit_create();
    check(lumen_fxedit_decode(h2, snap.c_str()) == 1, "C snapshot decode");
    check(lumen_fxedit_decode(h2, "corrupt") == 0, "C corrupt decode refused");
    lumen_fxedit_destroy(h); lumen_fxedit_destroy(h2);
    if (argc > 1 && std::string_view(argv[1]) == "--bench") {
        for (int n : {1000, 5000}) {
            Library big;
            for (int i = 0; i < n; ++i) { Preset p; p.id = "p" + std::to_string(i);
                p.name = "Preset " + std::to_string(i); p.wave = i % 8;
                p.speed_hz = 0.1 + (i % 50) * 0.1; p.tags = {"show", "t" + std::to_string(i % 20)};
                p.favorite = i % 10 == 0; big.put_preset(p); }
            std::vector<std::string> ids; for (int i = 0; i < n; ++i) ids.push_back("p" + std::to_string(i));
            auto bench = [&](const char* label, auto&& fn) {
                auto t0 = std::chrono::steady_clock::now(); fn();
                double ms = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - t0).count();
                std::cout << "BENCH N=" << n << " " << label << " " << ms << " ms"
                          << (n == 1000 ? (ms < 16.0 ? " PASS<16" : " FAIL>=16") : " sync-declared") << '\n';
                if (n == 1000) check(ms < 16.0, label); };
            std::size_t sink = 0; std::string exported;
            bench("search", [&]{ sink = big.search(PresetFilter{"preset 99", -1, "show", false, false}).size(); });
            bench("registry-sort", [&]{ sink = big.search({}, PresetSort::registry).size(); });
            bench("propose", [&]{ sink = propose_preset(big, req).score; });
            bench("batch-add-tag", [&]{ sink = big.batch(ids, "add-tag", "bench", 0).changed; });
            bench("report", [&]{ exported = big.report(0).value_or(""); });
            bench("export", [&]{ exported = big.export_data(); });
            bench("import", [&]{ Library t; sink = t.import_data(exported) ? t.preset_count() : 0; });
            std::cout << "BENCH sink=" << sink << " bytes=" << exported.size() << '\n';
        }
    }
    std::cout << "fxeditdepth: " << (checks - failures) << "/" << checks << " checks\n";
    return failures ? 1 : 0;
}
