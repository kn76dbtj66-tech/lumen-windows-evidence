#include "lumen/annotate/annotate.hpp"
#include "lumen/annotate/annotate_c.h"
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
using namespace lumen::annotate;
namespace {
int checks = 0, failures = 0;
#define CHECK(e) do { ++checks; if (!(e)) { ++failures; \
    std::printf("FAIL line %d: %s\n", __LINE__, #e); } } while (false)
bool near(double a, double b) { return std::abs(a - b) < 1e-9; }
Annotation ann(double s, double e, const char* label, Kind k = Kind::Look) {
    Annotation a; a.startSec = s; a.endSec = e; a.label = label; a.kind = k;
    a.author = "antonio"; a.rating = 4; a.color = "#22d3ee"; return a;
}
}  // namespace
int main() {
    // CRUD + validation
    Store st;
    std::uint64_t id1 = 0, id2 = 0;
    CHECK(st.add(ann(0, 8, "Intro look"), &id1) == Error::None && id1 == 1);
    CHECK(st.add(ann(8, 16, "Verse", Kind::Section), &id2) == Error::None && id2 == 2);
    CHECK(st.size() == 2 && st.find(id1)->label == "Intro look");
    CHECK(st.find(999) == nullptr);
    CHECK(st.add(ann(5, 5, "x")) == Error::InvalidRange);
    CHECK(st.add(ann(-1, 5, "x")) == Error::InvalidRange);
    CHECK(st.add(ann(0, 90000, "x")) == Error::InvalidRange);
    CHECK(st.add(ann(0, std::numeric_limits<double>::quiet_NaN(), "x")) == Error::InvalidRange);
    CHECK(st.add(ann(0, 5, "")) == Error::EmptyLabel);
    { auto a = ann(0, 5, "x"); a.label = std::string(129, 'a');
      CHECK(st.add(a) == Error::LabelTooLong); }
    { auto a = ann(0, 5, "x"); a.author = std::string(65, 'a');
      CHECK(st.add(a) == Error::AuthorTooLong); }
    { auto a = ann(0, 5, "x"); a.rating = 6; CHECK(st.add(a) == Error::InvalidRating); }
    { auto a = ann(0, 5, "x"); a.rating = -1; CHECK(st.add(a) == Error::InvalidRating); }
    { auto a = ann(0, 5, "x"); a.color = "red"; CHECK(st.add(a) == Error::InvalidColor); }
    { auto a = ann(0, 5, "x"); a.color = "#12345g"; CHECK(st.add(a) == Error::InvalidColor); }
    { auto a = ann(0, 5, "x"); a.tags.assign(17, "t"); CHECK(st.add(a) == Error::TooManyTags); }
    { auto a = ann(0, 5, "x"); a.tags = {std::string(33, 't')};
      CHECK(st.add(a) == Error::TagTooLong); }
    { auto a = ann(20, 24, "dup"); a.id = id1; CHECK(st.add(a) == Error::DuplicateId); }
    CHECK(st.size() == 2);  // failed adds changed nothing
    // update/remove + undo/redo
    { auto a = ann(0, 10, "Intro v2"); CHECK(st.update(id1, a) == Error::None); }
    CHECK(st.find(id1)->label == "Intro v2" && near(st.find(id1)->endSec, 10));
    CHECK(st.update(999, ann(0, 1, "x")) == Error::NotFound);
    CHECK(st.undo() == Error::None && st.find(id1)->label == "Intro look");
    CHECK(st.redo() == Error::None && st.find(id1)->label == "Intro v2");
    CHECK(st.remove(id2) == Error::None && st.size() == 1);
    CHECK(st.remove(id2) == Error::NotFound);
    CHECK(st.undo() == Error::None && st.size() == 2);
    Store fresh; CHECK(fresh.undo() == Error::UndoEmpty);
    CHECK(fresh.redo() == Error::RedoEmpty);
    CHECK(fresh.clear() == Error::None && !fresh.canUndo());
    // capacity cap
    { Caps c; c.maxAnnotations = 2; Store s(c);
      CHECK(s.add(ann(0, 1, "a")) == Error::None);
      CHECK(s.add(ann(1, 2, "b")) == Error::None);
      CHECK(s.add(ann(2, 3, "c")) == Error::CapacityExceeded); }
    // overlap policies; touching [0,8) [8,16) never conflicts
    { Store s({}, OverlapPolicy::ForbidSameKind);
      CHECK(s.add(ann(0, 8, "a")) == Error::None);
      CHECK(s.add(ann(8, 16, "b")) == Error::None);
      CHECK(s.add(ann(4, 12, "c")) == Error::OverlapConflict);
      CHECK(s.add(ann(4, 12, "sec", Kind::Section)) == Error::None);
      CHECK(s.conflicts(ann(4, 12, "c")).size() == 2);
      s.setPolicy(OverlapPolicy::Allow);
      CHECK(s.add(ann(4, 12, "c")) == Error::None); }
    { Store s({}, OverlapPolicy::ForbidAll);
      CHECK(s.add(ann(0, 8, "a")) == Error::None);
      CHECK(s.add(ann(4, 12, "sec", Kind::Section)) == Error::OverlapConflict); }
    // iou / overlaps
    CHECK(near(iou(ann(0, 10, "a"), ann(0, 10, "b")), 1.0));
    CHECK(near(iou(ann(0, 10, "a"), ann(5, 15, "b")), 1.0 / 3.0));
    CHECK(near(iou(ann(0, 10, "a"), ann(10, 20, "b")), 0.0));
    CHECK(!overlaps(ann(0, 10, "a"), ann(10, 20, "b")));
    // search/filter/sort
    { Store s;
      auto a = ann(0, 8, "Intro Wash"); a.tags = {"blue", "slow"}; a.rating = 5;
      auto b = ann(8, 16, "Chorus Hit", Kind::Section); b.tags = {"strobe"};
      b.author = "vega"; b.rating = 3; b.note = "big drop";
      auto c = ann(16, 24, "verse wash"); c.tags = {"Blue"}; c.rating = 2;
      s.add(a); s.add(b); s.add(c);
      Filter f; f.text = "WASH"; CHECK(s.search(f).size() == 2);
      f = {}; f.tag = "blue"; CHECK(s.search(f).size() == 2);
      f = {}; f.author = "VEGA"; CHECK(s.search(f).size() == 1);
      f = {}; f.kind = Kind::Section; CHECK(s.search(f).size() == 1);
      f = {}; f.minRating = 3; CHECK(s.search(f).size() == 2);
      f = {}; f.windowStart = 7; f.windowEnd = 9; CHECK(s.search(f).size() == 2);
      f = {}; f.text = "drop"; CHECK(s.search(f).size() == 1);
      f = {}; f.sort = SortBy::RatingDesc;
      CHECK(s.search(f).front().rating == 5 && s.search(f).back().rating == 2);
      f = {}; f.sort = SortBy::Label; CHECK(s.search(f).front().label == "Chorus Hit");
      Stats stt = s.stats();
      CHECK(stt.total == 3 && stt.looks == 2 && stt.sections == 1 && stt.authors == 2);
      CHECK(near(stt.unionDurationSec, 24) && near(stt.meanRating, 10.0 / 3.0)); }
    { Store s; s.add(ann(0, 10, "a")); s.add(ann(5, 12, "b"));
      CHECK(near(s.stats().unionDurationSec, 12)); }
    // snap to injected grid
    { Store s; std::uint64_t id = 0; s.add(ann(0.12, 7.9, "a"), &id);
      Grid g; g.beats = {0, 0.5, 1, 1.5, 2, 4, 6, 8}; g.sections = {0, 8, 16};
      double out; bool snapped;
      CHECK(s.snapTime(0.12, g, SnapMode::Beat, 0.25, out, snapped) == Error::None
            && near(out, 0) && snapped);
      CHECK(s.snapTime(3.0, g, SnapMode::Beat, 0.25, out, snapped) == Error::None
            && near(out, 3.0) && !snapped);
      CHECK(s.snapTime(7.9, g, SnapMode::Section, 0.25, out, snapped) == Error::None
            && near(out, 8));
      Grid bad; bad.beats = {2, 1};
      CHECK(s.snapTime(1, bad, SnapMode::Beat, 0.5, out, snapped) == Error::InvalidGrid);
      CHECK(s.snapTime(1, g, SnapMode::Beat, -1, out, snapped) == Error::InvalidArgument);
      bool changed = false;
      CHECK(s.snapAnnotation(id, g, SnapMode::Both, 0.25, changed) == Error::None && changed);
      CHECK(near(s.find(id)->startSec, 0) && near(s.find(id)->endSec, 8));
      CHECK(s.undo() == Error::None && near(s.find(id)->startSec, 0.12));
      CHECK(s.snapAnnotation(999, g, SnapMode::Beat, 0.25, changed) == Error::NotFound);
      // snap that collapses range is rejected, state intact
      Store s2; std::uint64_t idb = 0; s2.add(ann(0.4, 0.6, "tiny"), &idb);
      Grid g2; g2.beats = {0, 0.5, 1};
      CHECK(s2.snapAnnotation(idb, g2, SnapMode::Beat, 0.25, changed)
            == Error::InvalidRange);
      CHECK(near(s2.find(idb)->startSec, 0.4)); }
    // JSON round-trip incl escapes; strict errors; atomicity
    { Store s; auto a = ann(0, 8.5, "In\"tro\\x\n"); a.tags = {"a,b", "c"};
      a.note = "n;ote"; s.add(a); s.add(ann(8.5, 16, "Verse", Kind::Section));
      std::string json = s.exportJson();
      Store t; CHECK(t.importJson(json) == Error::None && t.size() == 2);
      CHECK(t.items() == s.items());
      CHECK(t.importJson("[]") == Error::None && t.empty());
      CHECK(t.importJson("[{\"start\":0,\"end\":1,\"label\":\"x\",\"bogus\":1}]")
            == Error::ParseError);
      CHECK(t.importJson("[{\"start\":0,\"label\":\"x\"}]") == Error::ParseError);
      CHECK(t.importJson("not json") == Error::ParseError);
      CHECK(t.importJson(json + " garbage") == Error::ParseError);
      CHECK(t.empty());  // failed imports atomic
      Store u; u.add(ann(0, 4, "keep"));
      CHECK(u.importJson(json, false) == Error::None && u.size() == 3);
      CHECK(u.undo() == Error::None && u.size() == 1); }
    // CSV round-trip incl quoting
    { Store s; auto a = ann(0, 8, "Intro, \"big\""); a.tags = {"blue", "slow"};
      a.note = "line1\nline2"; s.add(a);
      std::string csv = s.exportCsv();
      Store t; CHECK(t.importCsv(csv) == Error::None && t.items() == s.items());
      CHECK(t.importCsv("wrong,header\n") == Error::ParseError);
      CHECK(t.importCsv("id,start,end,kind,label,tags,rating,author,color,note\n"
                        "1,0,8,look,\"unterminated,,,,,\n") == Error::ParseError);
      CHECK(t.size() == 1); }
    // agreement + merge
    { Store a, b;
      auto a1 = ann(0, 8, "Intro"); a1.tags = {"blue"}; a1.rating = 5;
      auto a2 = ann(8, 16, "Chorus", Kind::Section); a2.rating = 4;
      auto a3 = ann(16, 20, "OnlyA");
      a.add(a1); a.add(a2); a.add(a3);
      auto b1 = ann(0.5, 8.5, "intro"); b1.author = "vega"; b1.tags = {"blue", "slow"};
      b1.rating = 4;
      auto b2 = ann(8, 16, "Drop", Kind::Section); b2.author = "vega"; b2.rating = 2;
      auto b3 = ann(24, 28, "OnlyB"); b3.author = "vega";
      b.add(b1); b.add(b2); b.add(b3);
      Agreement agr;
      CHECK(agreement(a.items(), b.items(), 0.5, agr) == Error::None);
      CHECK(agr.matched == 2 && agr.onlyA == 1 && agr.onlyB == 1);
      CHECK(near(agr.labelAgreement, 0.5));
      CHECK(near(agr.ratingMeanAbsDiff, 1.5));
      CHECK(agr.meanIoU > 0.9 && agr.meanIoU <= 1.0);
      CHECK(near(agr.tagJaccard, 0.75));  // (0.5 + 1 both-empty) / 2
      CHECK(agreement(a.items(), b.items(), 1.5, agr) == Error::InvalidArgument);
      Store merged; Agreement agr2;
      CHECK(a.merge(b, MergeStrategy::Consensus, 0.5, merged, agr2) == Error::None);
      CHECK(merged.size() == 4);  // 2 consensus + OnlyA + OnlyB
      CHECK(agr2.matched == 2);
      const Annotation* cons = nullptr;
      for (auto& m : merged.items()) if (m.label == "Intro") cons = &m;
      CHECK(cons && near(cons->startSec, 0.25) && near(cons->endSec, 8.25));
      CHECK(cons && cons->author == "antonio+vega" && cons->rating == 5);  // round(4.5)
      CHECK(cons && cons->tags.size() == 2);
      bool slash = false;
      for (auto& m : merged.items()) if (m.label == "Chorus / Drop") slash = true;
      CHECK(slash);
      Store both; Agreement agr3;
      CHECK(a.merge(b, MergeStrategy::KeepBoth, 0.5, both, agr3) == Error::None
            && both.size() == 6);
      // kind mismatch never matches
      Store c, d; c.add(ann(0, 8, "x", Kind::Look));
      d.add(ann(0, 8, "x", Kind::Section));
      Agreement agr4;
      CHECK(agreement(c.items(), d.items(), 0.1, agr4) == Error::None
            && agr4.matched == 0 && near(agr4.meanIoU, 0)); }
    // error names
    CHECK(std::string(errorName(Error::OverlapConflict)) == "overlap_conflict");
    CHECK(std::string(errorName(Error::None)) == "none");
    // C ABI
    { lumen_annotate* p = lumen_annotate_create();
      CHECK(p != nullptr);
      long long cid = lumen_annotate_add(p, 0.12, 7.9, 0, "Intro", "antonio", 5, "#22d3ee");
      CHECK(cid > 0 && lumen_annotate_count(p) == 1);
      CHECK(lumen_annotate_add(p, 5, 5, 0, "x", "a", 1, "#ffffff") < 0);
      CHECK(lumen_annotate_add(p, 0, 1, 7, "x", "a", 1, "#ffffff") == -15);
      int changed = 0;
      CHECK(lumen_annotate_snap_beat(p, cid, 0.0, 0.5, 0.25, &changed) == 0 && changed == 1);
      char buf[4096];
      long long len = lumen_annotate_export_json(p, buf, sizeof buf);
      CHECK(len > 0 && std::string(buf).find("\"start\":0") != std::string::npos);
      CHECK(lumen_annotate_export_json(p, nullptr, 0) == len);
      CHECK(lumen_annotate_undo(p) == 0);
      CHECK(lumen_annotate_redo(p) == 0);
      CHECK(lumen_annotate_set_policy(p, 1) == 0);
      CHECK(lumen_annotate_set_policy(p, 9) == 15);
      CHECK(lumen_annotate_remove(p, cid) == 0 && lumen_annotate_count(p) == 0);
      CHECK(lumen_annotate_import_json(p, buf) == 0 && lumen_annotate_count(p) == 1);
      CHECK(lumen_annotate_clear(p) == 0 && lumen_annotate_count(p) == 0);
      lumen_annotate_destroy(p);
      lumen_annotate_destroy(nullptr);
      CHECK(lumen_annotate_count(nullptr) == 0); }
    std::printf("%s %d/%d\n", failures ? "FAIL" : "PASS", checks - failures, checks);
    return failures ? 1 : 0;
}
