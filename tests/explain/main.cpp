// S29.03 explain journal tests. CHECK PASS n/n.
#include "lumen/explain/explain.hpp"
#include <cmath>
#include <cstdio>
#include <string>
using namespace lumen::explain;
static int checks = 0, failures = 0;
#define CHECK(name, cond) do { ++checks; if (!(cond)) { ++failures; \
    std::printf("FAIL %s (line %d)\n", name, __LINE__); } } while (0)
static bool near(double a, double b) { return std::abs(a - b) < 1e-9; }
static Decision mk(double t, const char* intent) {
    Decision d; d.kind = Kind::Effect; d.simulated = true; d.source = "sim";
    d.inputs.timestampSec = t; d.inputs.section = Section::Drop;
    d.inputs.beatPhase = 0.5; d.inputs.bpm = 128; d.inputs.energy = 0.8;
    d.inputs.confidence = 0.9; d.chosenIntent = intent; d.chosenScore = 0.8;
    d.alternatives = {{"chase", 0.62}, {"hold", 0.4}};
    d.factors = {{"energy", 0.24, "high"}, {"section", 0.18, "drop"}};
    d.constraints = {{"strobe_rate_cap", "photosafety", true, true, 14, 6}};
    return d;
}
int main() {
    Journal j(4);
    Decision cur; Explanation ex; std::uint64_t id = 0;
    CHECK("empty current", j.current(cur) == Error::Empty);
    CHECK("empty step", j.stepForward() == Error::Empty);
    CHECK("empty explain", j.explainCurrent(ex) == Error::Empty);
    CHECK("seed0 invalid", j.seedSimulated(0) == Error::InvalidArgument);
    CHECK("cap0 invalid", j.setCapacity(0) == Error::InvalidArgument);

    CHECK("record", j.record(mk(0, "strobe_burst"), id) == Error::None && id == 1);
    CHECK("live tail cursor", j.current(cur) == Error::None && cur.id == 1);
    CHECK("backwards time invalid", j.record(mk(-1, "x"), id) == Error::InvalidArgument);
    Decision bad = mk(1, ""); CHECK("empty intent invalid", j.record(bad, id) == Error::InvalidArgument);
    bad = mk(1, "x"); bad.inputs.energy = 1.5;
    CHECK("energy range", j.record(bad, id) == Error::InvalidArgument);
    bad = mk(1, "x"); bad.inputs.confidence = std::nan("");
    CHECK("nan confidence", j.record(bad, id) == Error::InvalidArgument);
    bad = mk(1, "x"); bad.alternatives[0].score = 2;
    CHECK("alt score range", j.record(bad, id) == Error::InvalidArgument);
    bad = mk(1, "x"); bad.inputs.bpm = 500;
    CHECK("bpm range", j.record(bad, id) == Error::InvalidArgument);

    for (int i = 1; i <= 5; ++i)
        CHECK("record more", j.record(mk(i * 4.0, "look"), id) == Error::None);
    CHECK("ring cap", j.size() == 4 && j.dropped() == 2);
    CHECK("evicted not found", j.byId(1, cur) == Error::NotFound);
    CHECK("cursor latest", j.cursorPos() == 3 && j.current(cur) == Error::None && cur.id == 6);
    CHECK("step fwd end", j.stepForward() == Error::OutOfRange);
    CHECK("step back", j.stepBack() == Error::None && j.cursorPos() == 2);
    CHECK("jump", j.jumpToFiltered(0) == Error::None && j.cursorPos() == 0);
    CHECK("step back start", j.stepBack() == Error::OutOfRange);
    CHECK("jump oob", j.jumpToFiltered(99) == Error::OutOfRange);
    CHECK("jump id", j.jumpToId(5) == Error::None && j.cursorPos() == 2);
    CHECK("jump id missing", j.jumpToId(999) == Error::NotFound);
    CHECK("jump latest", j.jumpToLatest() == Error::None && j.cursorPos() == 3);

    // Filters.
    Filter f; f.kind = Kind::Palette;
    CHECK("filter none", j.setFilter(f) == Error::None && j.filteredCount() == 0);
    CHECK("filter empty current", j.current(cur) == Error::Empty && j.cursorPos() == -1);
    f = Filter{}; f.section = Section::Drop; f.safetyClampsOnly = true;
    CHECK("filter clamps", j.setFilter(f) == Error::None && j.filteredCount() == 4);
    f.minConfidence = 0.95;
    CHECK("filter confidence", j.setFilter(f) == Error::None && j.filteredCount() == 0);
    f.minConfidence = 2.0;
    CHECK("filter invalid", j.setFilter(f) == Error::InvalidArgument);
    CHECK("filter reset", j.setFilter(Filter{}) == Error::None && j.filteredCount() == 4);

    // Why + counterfactual.
    CHECK("explain", j.explain(6, ex) == Error::None);
    CHECK("explain sim labelled", ex.summary.rfind("[SIM]", 0) == 0);
    CHECK("runner up", ex.runnerUp == "chase" && near(ex.margin, 0.18));
    CHECK("top factor", !ex.topFactors.empty() && ex.topFactors[0].name == "energy");
    CHECK("clamp note", ex.constraintNotes.size() == 1 &&
          ex.constraintNotes[0].find("SAFETY CLAMP") == 0);
    CHECK("counterfactual delta", near(ex.counterfactualFactorDelta, 0.19));
    CHECK("counterfactual text", ex.counterfactual.find("chase") != std::string::npos &&
          ex.counterfactual.find("Linear estimate: energy") != std::string::npos);
    CHECK("explain missing", j.explain(999, ex) == Error::NotFound);

    Journal bare(8); Decision solo = mk(0, "only");
    solo.alternatives.clear(); solo.factors.clear(); solo.constraints.clear();
    CHECK("solo record", bare.record(solo, id) == Error::None);
    CHECK("solo explain", bare.explain(id, ex) == Error::None &&
          ex.runnerUp.empty() && ex.counterfactual.find("unavailable") != std::string::npos);

    // Seed + stats + export.
    Journal s(64);
    CHECK("seed", s.seedSimulated(8) == Error::None && s.size() == 8);
    CHECK("seed deterministic", s.entries()[3].chosenIntent == "strobe_burst" &&
          s.entries()[4].chosenIntent == "strobe_capped");
    Stats st = s.stats();
    CHECK("stats clamps", st.safetyClamps == 2);
    CHECK("stats avg", st.avgConfidence > 0.7 && st.avgMargin > 0.1);
    std::string js = s.exportJson();
    CHECK("json schema", js.find("\"schema\":\"lumen.explain/1\"") != std::string::npos);
    CHECK("json sim", js.find("\"simulated\":true") != std::string::npos);
    CHECK("json clamp", js.find("\"safetyClamp\":true") != std::string::npos);
    std::string tx = s.exportText();
    CHECK("text export", tx.find("counterfactual:") != std::string::npos &&
          tx.find("[SIM]") != std::string::npos);
    // Escaping.
    Journal e(4); Decision q = mk(0, "a\"b\\c");
    CHECK("esc record", e.record(q, id) == Error::None);
    CHECK("esc json", e.exportJson().find("a\\\"b\\\\c") != std::string::npos);
    // Names round-trip.
    Kind k; Section sec;
    CHECK("kind name", kindFromName("safety", k) && k == Kind::Safety && !kindFromName("nope", k));
    CHECK("section name", sectionFromName("drop", sec) && sec == Section::Drop);
    CHECK("error name", std::string(errorName(Error::NotFound)) == "not_found");
    // setCapacity shrink.
    CHECK("shrink", s.setCapacity(3) == Error::None && s.size() == 3 && s.dropped() == 5);
    s.clear(); CHECK("clear", s.size() == 0 && s.current(cur) == Error::Empty);

    std::printf("PASS %d/%d\n", checks - failures, checks);
    return failures ? 1 : 0;
}
