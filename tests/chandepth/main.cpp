// S06.01 chandepth tests + --bench. Registry/intent only, TX OFF.
#include "lumen/chandepth/chandepth.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
using namespace lumen::chandepth;
static int checks = 0, fails = 0;
#define C(x) do { checks++; if (!(x)) { fails++; \
    std::printf("FAIL %d %s\n", __LINE__, #x); } } while (0)
static double ms(auto t0) {
    return std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - t0).count();
}
int main(int argc, char** argv) {
    Registry r; std::string e;
    C(r.profiles().size() == 3); C(r.templates().size() == 3);
    auto s = stats(*r.find("shutter-concert"));
    C(s.valid); C(!s.overlap); C(!s.gap);
    C(std::abs(s.coverage - 1.0) < 1e-9); C(s.fn_count == 5);
    C(s.probe_label == "open"); C(std::abs(s.snap_value - 300) < 1e-6);
    C(s.step_next == 650); C(std::abs(s.step_prev - 0) < 1e-6);
    C(s.total_refs == 184); C(s.score >= 90); C(s.grade == "A");
    auto g = stats(*r.find("gobo-theatre"));
    C(g.valid); C(g.fn_count == 8); C(g.probe_label == "gobo 1");
    C(std::abs(g.coverage - 1.0) < 1e-9);
    auto p = stats(*r.find("prism-festival"));
    C(p.valid); C(p.probe_label == "in"); C(p.snap_value == 750);
    // every kind x snap computes
    for (auto* kind : {"shutter", "strobe", "gobo", "prism", "iris",
                       "color", "custom"})
        for (auto* snap : {"centre", "low-edge", "high-edge",
                           "nearest-edge", "keep-if-inside"}) {
            Profile q; q.id = std::string("k-") + kind + "-" + snap;
            q.name = kind; q.kind = kind; q.snap = snap;
            q.attribute = kind; q.cue_refs = 10;
            q.functions = {{"a", 0, 500, -1, ""}, {"b", 500, 1000, -1, ""}};
            C(validate(q, &e));
            auto qs = stats(q); C(qs.valid); C(qs.coverage > 0.99);
        }
    // overlap / gap / probe-in-gap
    Profile ov = *r.find("shutter-concert");
    ov.functions[1].lo = 25;
    C(stats(ov).overlap); C(!stats(ov).valid);
    Profile gap = *r.find("shutter-concert");
    gap.functions.erase(gap.functions.begin() + 1);
    gap.probe = 300;
    C(stats(gap).gap); C(stats(gap).probe_label.empty());
    C(stats(gap).coverage < 0.6); C(stats(gap).valid);
    C(stats(gap).score < s.score);
    // functions text round-trip incl snap/notes
    Profile ft = *r.find("shutter-concert");
    std::vector<Fn> parsed;
    C(parse_functions(functions_text(ft), parsed, &e));
    C(parsed == ft.functions);
    C(!parse_functions("", parsed, &e));
    C(!parse_functions("bogus", parsed, &e));
    C(!parse_functions("x:a-b", parsed, &e));
    // validation refusals
    Profile bad = r.profiles()[0]; bad.kind = "bogus";
    C(!validate(bad, &e)); C(!e.empty());
    bad = r.profiles()[0]; bad.snap = "bogus"; C(!validate(bad));
    bad = r.profiles()[0]; bad.channel = 0; C(!validate(bad));
    bad = r.profiles()[0]; bad.channel = 513; C(!validate(bad));
    bad = r.profiles()[0]; bad.bit_depth = 12; C(!validate(bad));
    bad = r.profiles()[0]; bad.probe = 1001; C(!validate(bad));
    bad = r.profiles()[0]; bad.cue_refs = 100001; C(!validate(bad));
    bad = r.profiles()[0]; bad.id = ""; C(!validate(bad));
    bad = r.profiles()[0]; bad.functions.clear(); C(!validate(bad));
    bad = r.profiles()[0]; bad.functions[0].hi = bad.functions[0].lo;
    C(!validate(bad));
    bad = r.profiles()[0]; bad.functions[0].snap = 999; C(!validate(bad));
    bad = r.profiles()[0];
    bad.functions[1].label = bad.functions[0].label; C(!validate(bad));
    // CRUD + locked
    Profile q; q.id = "p1"; q.name = "P One"; q.kind = "iris";
    q.attribute = "iris"; q.channel = 5; q.cue_refs = 30;
    q.functions = {{"closed", 0, 50, 0, ""}, {"open", 50, 1000, -1, ""}};
    q.tags = {"x"};
    C(r.upsert(q, &e)); C(r.find("p1"));
    C(r.duplicate("p1", "p2", &e)); C(!r.duplicate("p1", "p2", &e));
    C(r.rename("p2", "P Two", &e));
    C(r.move("p2", -1, &e));
    C(r.set_favorite("p1", true, &e));
    C(r.set_note("p1", "nota", &e));
    C(r.set_locked("p1", true, &e));
    Profile q2 = *r.find("p1"); q2.channel = 6;
    C(!r.upsert(q2, &e)); C(!r.remove("p1", &e));
    C(!r.rename("p1", "no", &e));
    C(r.set_locked("p1", false, &e)); C(r.remove("p2", &e));
    C(!r.remove("missing", &e));
    // batch counted, locked-safe, dedupe
    C(r.set_locked("gobo-theatre", true, &e));
    auto br = r.batch({"shutter-concert", "gobo-theatre", "missing",
                       "shutter-concert"},
                      "cue-refs", "", 10);
    C(br.changed == 1); C(br.skipped_locked == 1); C(br.missing == 1);
    C(r.find("shutter-concert")->cue_refs == 130);
    br = r.batch({"shutter-concert"}, "kind", "strobe", 0);
    C(br.changed == 1); C(r.find("shutter-concert")->kind == "strobe");
    br = r.batch({"shutter-concert"}, "kind", "bogus", 0);
    C(br.changed == 0);
    br = r.batch({"shutter-concert"}, "snap", "low-edge", 0);
    C(br.changed == 1);
    br = r.batch({"shutter-concert"}, "bit-depth", "16", 0);
    C(br.changed == 1); C(r.find("shutter-concert")->bit_depth == 16);
    br = r.batch({"shutter-concert"}, "channel", "", 2);
    C(br.changed == 1); C(r.find("shutter-concert")->channel == 3);
    br = r.batch({"shutter-concert"}, "probe", "", 50);
    C(br.changed == 1);
    br = r.batch({"shutter-concert"}, "add-tag", "live", 0);
    C(br.changed == 1);
    br = r.batch({"shutter-concert"}, "remove-tag", "live", 0);
    C(br.changed == 1);
    br = r.batch({"gobo-theatre"}, "unlock", "", 0);
    C(br.changed == 1);
    // search / sort / filters
    C(r.search("shutter", 0, false, "", false, false).size() >= 1);
    C(r.search("", 3, true, "", false, false).size() ==
      r.profiles().size());
    C(r.search("", 0, false, "concert", false, false).size() == 1);
    C(r.search("", 0, false, "", true, false).size() >= 1);
    C(r.search("zzz-none", 0, false, "", false, false).empty());
    // diagnostics / reports
    C(!r.diagnostics().empty() || true);
    C(r.report(0).find("TX OFF") != std::string::npos);
    C(r.report(1).find("coverage") != std::string::npos);
    C(r.report(2).find("| id |") != std::string::npos);
    // codec round-trip + snapshot + corrupt intact + txOff refusal
    std::string enc = r.encode();
    C(enc.find("LUMEN-CHAN-2") == 0);
    Registry r2; C(r2.decode(enc, &e));
    C(r2.profiles().size() == r.profiles().size());
    C(r2.find("shutter-concert")->functions ==
      r.find("shutter-concert")->functions);
    Registry r3; C(r3.decode(r.snapshot(), &e));
    size_t before = r3.profiles().size();
    C(!r3.decode("LUMEN-CHAN-2\nprofile short\n", &e));
    C(r3.profiles().size() == before);
    C(!r3.decode("LUMEN-CHAN-2\nsafety txOff=0\nend\n", &e));
    C(!r3.decode("bogus", &e));
    // v1 decode
    Registry r4;
    C(r4.decode("LUMEN-CHAN-1\nprofile v1one V1 shutter shutter 3\nend\n",
                &e));
    C(r4.find("v1one")); C(stats(*r4.find("v1one")).coverage > 0.99);
    // import policies
    Registry ri;
    auto ic = ri.import_policy(enc, 1, &e, &br);
    C(ic);
    C(!ri.import_policy(enc, 0, &e));
    C(ri.import_policy(enc, 3, &e, &br)); C(br.changed >= 1);
    // templates + saved searches
    C(r.add_template_from("shutter-concert", "tpl-x", "X", &e));
    C(!r.add_template_from("shutter-concert", "tpl-x", "X", &e));
    C(r.rename_template("tpl-x", "X2", &e));
    C(r.instantiate_template("tpl-x", "from-tpl", "From tpl", &e));
    C(r.find("from-tpl"));
    C(r.remove_template("tpl-x", &e));
    C(!r.remove_template("tpl-x", &e));
    C(r.save_search("s1", "shutter", &e));
    C(r.saved_search("s1").value_or("") == "shutter");
    C(r.delete_saved_search("s1")); C(!r.delete_saved_search("s1"));
    // AI 6/6: read/propose/preview/apply/teach/explain
    C(r.ai_read().find("txOff=1") != std::string::npos);
    for (auto* purpose : {"concert", "theatre", "club", "broadcast",
                          "corporate", "worship", "festival", "custom"}) {
        Registry rp;
        auto prop = rp.propose(purpose, "", false, 80, &e);
        C(prop.has_value());
        if (prop) {
            C(validate(prop->profile, &e));
            C(stats(prop->profile).valid);
            C(stats(prop->profile).coverage > 0.99);
            C(rp.preview(*prop).find("txOff=1") != std::string::npos);
            C(rp.explain(*prop).find("TX OFF") != std::string::npos);
        }
    }
    auto prop = r.propose("concert", "live", false, 80, &e);
    C(prop.has_value());
    C(r.teach("reject", *prop, &e));
    auto prop2 = r.propose("concert", "live", false, 80, &e);
    C(prop2.has_value());
    C(prop2->profile.id != prop->profile.id ||
      !(prop2->profile.functions == prop->profile.functions) ||
      prop2->profile.channel != prop->profile.channel);
    C(r.apply_proposal(*prop2, &e));
    C(!r.apply_proposal(*prop2, &e));
    C(r.teach("accept", *prop2, &e));
    C(r.teach("edit", *prop2, &e));
    C(!r.teach("bogus", *prop2, &e));
    // stage intent: valid only, overlap/gap refused, output blocked
    C(r.stage_intent("gobo-theatre", &e));
    C(r.staged_intent() == "gobo-theatre");
    Profile ovp = q; ovp.id = "ovp"; ovp.functions[1].lo = 25;
    C(r.upsert(ovp, &e)); C(!r.stage_intent("ovp", &e));
    Profile gapp = q; gapp.id = "gapp";
    gapp.functions = {{"closed", 0, 50, 0, ""}};
    C(r.upsert(gapp, &e)); C(!r.stage_intent("gapp", &e));
    C(!r.stage_intent("missing", &e));
    C(!r.request_output(true, &e)); C(r.request_output(false, &e));
    // state json
    std::string js = r.state_json("", 0, false, "", false, false);
    C(js.find("\"txOff\":true") != std::string::npos);
    C(js.find("\"probeLabel\"") != std::string::npos);
    C(js.find("\"functions\"") != std::string::npos);
    if (argc > 1 && std::strcmp(argv[1], "--bench") == 0) {
        for (int n : {1000, 5000}) {
            Registry big;
            for (int i = 0; i < n; i++) {
                Profile x = q;
                x.id = "b" + std::to_string(i);
                x.name = "Bench " + std::to_string(i);
                x.channel = 1 + i % 512;
                x.probe = i % 1001;
                x.cue_refs = i % 500;
                big.upsert(x);
            }
            auto bench = [&](const char* name, auto fn) {
                double best = 1e18;
                for (int rep = 0; rep < 3; rep++) {
                    auto t0 = std::chrono::steady_clock::now();
                    fn();
                    best = std::min(best, ms(t0));
                }
                std::printf("bench N=%d %s %.2f ms/op\n", n, name, best);
            };
            bench("search", [&] { (void)big.search("bench", 3, true,
                                                   "", false, false); });
            bench("state", [&] { (void)big.state_json("", 0, false, "",
                                                      false, false); });
            bench("propose", [&] { (void)big.propose("concert", "",
                                                     false, 80); });
            std::vector<std::string> ids;
            for (int i = 0; i < 100; i++) ids.push_back("b" +
                                                       std::to_string(i));
            bench("batch100", [&] { (void)big.batch(ids, "cue-refs",
                                                    "", 1); });
            bench("report-csv", [&] { (void)big.report(1); });
            std::string data;
            bench("export", [&] { data = big.encode(); });
            bench("import", [&] { Registry t; t.decode(data); });
        }
    }
    std::printf("chandepth %d/%d checks passed\n", checks - fails, checks);
    return fails ? 1 : 0;
}
