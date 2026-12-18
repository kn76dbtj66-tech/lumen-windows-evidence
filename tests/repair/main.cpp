// S03.06 repair wizard tests (Vega). Synthetic payloads only.
#include "lumen/repair/repair.hpp"
#include "lumen/repair/repair_c.h"
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::repair;
static int total = 0, passed = 0;
#define CHECK(cond) do { ++total; if (cond) ++passed; \
    else std::printf("FAIL line %d: %s\n", __LINE__, #cond); } while (0)
static bool has(const Report& r, IssueCode c) {
    for (auto& i : r.issues) if (i.code == c) return true;
    return false;
}
int main() {
    RepairWizard w;
    std::string good = make_payload(
        R"([{"id":"fx1"},{"id":"fx2"}])",
        R"([{"id":"cue1","fixture_ref":"fx1"}])", R"([{"id":"pal1"}])");
    // Clean payload: no issues, health 1000, round-trips clean.
    Report r = w.repair(good);
    CHECK(r.issues.empty()); CHECK(r.health_milli == 1000);
    CHECK(r.recoverable && r.repair_applied); CHECK(r.kept_entries == 4);
    CHECK(r.salvaged_sections.size() == 5); CHECK(r.dropped_entries.empty());
    CHECK(w.analyze(r.repaired_payload).issues.empty());
    CHECK(r.quarantine_copy == good); CHECK(r.original_preserved);
    CHECK(r.quarantine_hash == fnv1a(good));
    // Analyze = plan only, no output.
    Report a = w.analyze(good);
    CHECK(a.recoverable && !a.repair_applied && a.repaired_payload.empty());
    // Empty / wrong format refuse.
    CHECK(!w.repair("").recoverable); CHECK(has(w.repair("  "), IssueCode::EmptyPayload));
    Report nf = w.repair(R"({"format":"other","version":3,"sections":{}})");
    CHECK(!nf.recoverable && has(nf, IssueCode::NotLumenFormat));
    CHECK(nf.repaired_payload.empty() && nf.health_milli == 0);
    // Bad checksum: reported, recomputed, repaired payload verifies.
    std::string bad = good;
    std::size_t cp = bad.find("\"checksum\":\"") + 12;
    bad.replace(cp, 16, "0000000000000000");
    if (bad == good) bad[cp] = 'f';
    Report bc = w.repair(bad);
    CHECK(has(bc, IssueCode::BadChecksum)); CHECK(bc.recoverable);
    CHECK(w.analyze(bc.repaired_payload).issues.empty());
    CHECK(bc.quarantine_copy == bad);
    // Missing checksum + missing version.
    Report mc = w.repair(R"({"format":"lumen-show","sections":{"fixtures":[],"cues":[],"palettes":[],"groups":[],"macros":[]}})");
    CHECK(has(mc, IssueCode::MissingChecksum));
    CHECK(has(mc, IssueCode::MissingVersion)); CHECK(mc.recoverable);
    CHECK(w.analyze(mc.repaired_payload).issues.empty());
    // Unknown future version: warning, mapped down, entries kept.
    std::string fut = make_payload(R"([{"id":"fx1","future_field":7}])", "[]",
                                   "[]", "[]", "[]", 99);
    Report fv = w.repair(fut);
    CHECK(has(fv, IssueCode::UnknownVersion)); CHECK(fv.warnings() >= 1);
    CHECK(fv.kept_entries == 1);
    CHECK(fv.repaired_payload.find("future_field") != std::string::npos);
    CHECK(w.analyze(fv.repaired_payload).issues.empty());
    // Invalid version 0.
    CHECK(has(w.repair(make_payload("[]", "[]", "[]", "[]", "[]", 0)),
              IssueCode::UnknownVersion));
    // Duplicate ids: renamed by default (data kept), dropped on request.
    std::string dup = make_payload(
        R"([{"id":"fx1","name":"a"},{"id":"fx1","name":"b"},{"id":"fx1","name":"c"}])",
        R"([{"id":"cue1","fixture_ref":"fx1"}])");
    Report dr = w.repair(dup);
    CHECK(has(dr, IssueCode::DuplicateId)); CHECK(dr.renamed_entries.size() == 2);
    CHECK(dr.dropped_entries.empty()); CHECK(dr.kept_entries == 4);
    CHECK(dr.repaired_payload.find("fx1#2") != std::string::npos);
    CHECK(dr.repaired_payload.find("fx1#3") != std::string::npos);
    CHECK(w.analyze(dr.repaired_payload).issues.empty());
    Options drop_dup; drop_dup.duplicate_strategy = DuplicateStrategy::DropLater;
    Report dd = w.repair(dup, drop_dup);
    CHECK(dd.dropped_entries.size() == 2); CHECK(dd.kept_entries == 2);
    // Invalid ref: drop entry default; clear-ref keeps entry.
    std::string iref = make_payload(R"([{"id":"fx1"}])",
        R"([{"id":"cue1","fixture_ref":"fx_gone"},{"id":"cue2","fixture_ref":"fx1"}])");
    Report ir = w.repair(iref);
    CHECK(has(ir, IssueCode::InvalidRef));
    CHECK(ir.dropped_entries.size() == 1 && ir.dropped_entries[0] == "cues:cue1");
    CHECK(ir.kept_entries == 2);
    CHECK(w.analyze(ir.repaired_payload).issues.empty());
    Options clear; clear.ref_strategy = RefStrategy::ClearRef;
    Report cr = w.repair(iref, clear);
    CHECK(cr.dropped_entries.empty()); CHECK(cr.kept_entries == 3);
    CHECK(w.analyze(cr.repaired_payload).issues.empty());
    // Ref to wrong section type is invalid even if id exists elsewhere.
    std::string wrong = make_payload(R"([{"id":"fx1"}])",
        R"([{"id":"cue1","palette_ref":"fx1"}])");
    CHECK(has(w.repair(wrong), IssueCode::InvalidRef));
    // allow_drop_invalid=false refuses, no output, quarantine still held.
    Options nodrop; nodrop.allow_drop_invalid = false;
    Report nd = w.repair(iref, nodrop);
    CHECK(!nd.recoverable && nd.repaired_payload.empty());
    CHECK(nd.quarantine_copy == iref);
    // Malformed / no-id entries dropped and named.
    std::string mal = make_payload(R"([{"id":"fx1"},42,{"name":"noid"},{"id":""}])", "[]");
    Report mr = w.repair(mal);
    CHECK(has(mr, IssueCode::MalformedEntry)); CHECK(has(mr, IssueCode::MissingId));
    CHECK(mr.dropped_entries.size() == 3); CHECK(mr.kept_entries == 1);
    CHECK(w.analyze(mr.repaired_payload).issues.empty());
    // Missing sections rebuilt as defaults; opt-out omits them.
    Report ms = w.repair(make_payload(R"([{"id":"fx1"}])", "[]"));
    CHECK(ms.rebuilt_sections.empty());  // make_payload emits all sections
    std::string partial =
        R"({"format":"lumen-show","version":3,"checksum":"x","sections":{"fixtures":[{"id":"fx1"}]}})";
    Report pr = w.repair(partial);
    CHECK(has(pr, IssueCode::MissingSection));
    CHECK(pr.rebuilt_sections.size() == 4); CHECK(pr.recoverable);
    CHECK(w.analyze(pr.repaired_payload).issues.empty());
    Options norebuild; norebuild.rebuild_defaults = false;
    Report nr = w.repair(partial, norebuild);
    CHECK(nr.rebuilt_sections.empty());
    CHECK(nr.repaired_payload.find("\"cues\"") == std::string::npos);
    // Truncated: complete entries salvaged, partial dropped+reported,
    // repaired payload parses clean; refusal when salvage disabled.
    std::string trunc = good.substr(0, good.size() - 30);
    Report tr = w.repair(trunc);
    CHECK(has(tr, IssueCode::Truncated)); CHECK(tr.recoverable);
    CHECK(tr.kept_entries >= 2);
    CHECK(w.analyze(tr.repaired_payload).issues.empty());
    CHECK(tr.quarantine_copy == trunc);
    Options nosalv; nosalv.salvage_truncated = false;
    CHECK(!w.repair(trunc, nosalv).recoverable);
    // Truncated mid-entry inside fixtures.
    std::string mid = R"({"format":"lumen-show","version":3,"checksum":"x","sections":{"fixtures":[{"id":"fx1"},{"id":"fx2","na)";
    Report midr = w.repair(mid);
    CHECK(has(midr, IssueCode::Truncated)); CHECK(midr.kept_entries == 1);
    CHECK(!midr.dropped_entries.empty());
    CHECK(w.analyze(midr.repaired_payload).issues.empty());
    // Unterminated string + trailing garbage.
    CHECK(has(w.repair(good + " GARBAGE"), IssueCode::TrailingGarbage));
    CHECK(w.repair(good + " GARBAGE").recoverable);
    CHECK(has(w.repair(mid), IssueCode::UnterminatedString));  // ends mid-string
    // Unknown section preserved verbatim, not silently lost.
    std::string unk = good;
    unk.insert(unk.size() - 2, R"(,"future_section":[{"id":"z1"}])");
    Report ur = w.repair(unk);
    CHECK(has(ur, IssueCode::UnknownSection));
    CHECK(ur.repaired_payload.find("future_section") != std::string::npos);
    CHECK(ur.repaired_payload.find("z1") != std::string::npos);
    // Health degrades with severity; summary names drops (never silent).
    CHECK(bc.health_milli < 1000); CHECK(ir.health_milli < bc.health_milli + 200);
    CHECK(ir.summary().find("dropped: cues:cue1") != std::string::npos);
    CHECK(ir.summary().find("quarantine") != std::string::npos);
    // Input string object itself untouched by repair.
    std::string before = iref; (void)w.repair(iref); CHECK(iref == before);
    // Demo seed: dup renamed, invalid-ref cue dropped, macros rebuilt,
    // bad checksum recomputed; repaired payload clean.
    RepairWizard demo; Report d = demo.seed_demo();
    CHECK(demo.seeded()); CHECK(d.recoverable);
    CHECK(has(d, IssueCode::BadChecksum)); CHECK(has(d, IssueCode::DuplicateId));
    CHECK(has(d, IssueCode::InvalidRef)); CHECK(has(d, IssueCode::MissingSection));
    CHECK(d.renamed_entries.size() == 1); CHECK(d.dropped_entries.size() == 1);
    CHECK(d.rebuilt_sections.size() == 1); CHECK(d.kept_entries == 5);
    CHECK(w.analyze(d.repaired_payload).issues.empty());
    // C ABI.
    lumen_repair* c = lumen_repair_create();
    CHECK(c != nullptr); CHECK(lumen_repair_seed_demo(c) == 0);
    CHECK(lumen_repair_recoverable(c) == 1);
    CHECK(lumen_repair_original_preserved(c) == 1);
    CHECK(lumen_repair_issue_count(c) >= 4);
    CHECK(lumen_repair_dropped_count(c) == 1);
    CHECK(lumen_repair_renamed_count(c) == 1);
    CHECK(lumen_repair_kept_count(c) == 5);
    CHECK(lumen_repair_quarantine_bytes(c) > 0);
    CHECK(lumen_repair_health_milli(c) > 0 && lumen_repair_health_milli(c) < 1000);
    char buf[8192];
    CHECK(lumen_repair_summary(c, buf, sizeof(buf)) > 0);
    CHECK(std::strstr(buf, "Repair report") != nullptr);
    CHECK(lumen_repair_export_repaired(c, buf, sizeof(buf)) > 0);
    CHECK(std::strstr(buf, "fx1#2") != nullptr);
    CHECK(lumen_repair_export_quarantine(c, buf, sizeof(buf)) > 0);
    CHECK(std::strstr(buf, "deadbeef") != nullptr);
    CHECK(lumen_repair_summary(c, buf, 8) == 7);  // truncation safe
    lumen_repair_destroy(c);
    CHECK(lumen_repair_seed_demo(nullptr) == -1);
    std::printf("CHECK %s %d/%d\n", passed == total ? "PASS" : "FAIL",
                passed, total);
    return passed == total ? 0 : 1;
}
