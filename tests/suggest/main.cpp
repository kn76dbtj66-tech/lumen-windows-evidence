// M14.06 suggestion engine tests. CHECK PASS n/n.
#include "lumen/suggest/suggest.hpp"
#include <cmath>
#include <cstdio>
using namespace lumen::suggest;
static int checks = 0, failures = 0;
#define CHECK(name, cond) do { ++checks; if (!(cond)) { ++failures; \
    std::printf("FAIL %s (line %d)\n", name, __LINE__); } } while (0)
static Op fx(const char* t, const char* f, double v) {
    return Op{OpKind::SetFixtureAttr, t, f, v, false};
}
int main() {
    Engine e; e.seedDemoState();
    // propose + diff
    auto id = e.propose("warm", "why", 0.8, Source::Injected,
                        {fx("fixture.1", "intensity", 0.9),
                         Op{OpKind::RecallPreset, "preset.3", "recall", 1.0, false},
                         Op{OpKind::CueEdit, "cue.2", "fadeTime", 4.0, false}}, 100.0, 60.0);
    CHECK("propose ok", id && id.value == 1);
    auto d = e.diff(id.value);
    CHECK("diff size", d && d.value.size() == 3);
    CHECK("diff old->new", d.value[0].oldValue && *d.value[0].oldValue == 0.40 &&
          d.value[0].newValue == 0.9 && d.value[0].changed && !d.value[0].conflict);
    CHECK("diff kinds", d.value[1].kind == OpKind::RecallPreset &&
          d.value[2].kind == OpKind::CueEdit);
    CHECK("pending count", e.pendingCount() == 1);
    // validation errors
    CHECK("empty ops", e.propose("x", "", 0.5, Source::Injected, {}, 0, 10).error == Error::EmptyOps);
    CHECK("bad confidence", e.propose("x", "", 1.5, Source::Injected, {fx("fixture.1","intensity",0.5)}, 0, 10).error == Error::BadConfidence);
    CHECK("nan confidence", e.propose("x", "", NAN, Source::Injected, {fx("fixture.1","intensity",0.5)}, 0, 10).error == Error::BadConfidence);
    CHECK("bad ttl", e.propose("x", "", 0.5, Source::Injected, {fx("fixture.1","intensity",0.5)}, 0, 0).error == Error::BadTtl);
    CHECK("value range", e.propose("x", "", 0.5, Source::Injected, {fx("fixture.1","intensity",1.2)}, 0, 10).error == Error::BadValue);
    CHECK("pan range ok", e.propose("pan", "", 0.5, Source::Operator, {fx("fixture.1","pan",-0.5)}, 0, 10).ok);
    CHECK("bad field", e.propose("x", "", 0.5, Source::Injected, {fx("fixture.1","bogus",0.5)}, 0, 10).error == Error::BadField);
    CHECK("cue fade range", e.propose("x", "", 0.5, Source::Injected,
          {Op{OpKind::CueEdit,"cue.1","fadeTime",-1.0,false}}, 0, 10).error == Error::BadValue);
    CHECK("duplicate key", e.propose("x", "", 0.5, Source::Injected,
          {fx("fixture.1","intensity",0.5), fx("fixture.1","intensity",0.6)}, 0, 10).error == Error::DuplicateKey);
    CHECK("unknown diff", e.diff(999).error == Error::UnknownSuggestion);
    // apply with nothing accepted
    CHECK("no accepted", e.apply(id.value, 110.0).error == Error::NoAcceptedItems);
    // partial accept: accept 0 and 2, reject 1
    CHECK("decide bad idx", e.decide(id.value, 9, true, 110.0).error == Error::BadItemIndex);
    CHECK("accept item0", e.decide(id.value, 0, true, 110.0).ok);
    CHECK("re-decide refused", e.decide(id.value, 0, false, 110.0).error == Error::AlreadyResolved);
    CHECK("reject item1", e.decide(id.value, 1, false, 110.0).ok);
    CHECK("accept item2", e.decide(id.value, 2, true, 110.0).ok);
    CHECK("teach counts", e.teachAccepted() == 2 && e.teachRejected() == 1);
    auto ap = e.apply(id.value, 111.0);
    CHECK("partial apply", ap && ap.value.partial && ap.value.appliedItems == 2);
    CHECK("state applied", e.state().at("fixture.1/intensity") == 0.9 &&
          e.state().at("cue.2/fadeTime") == 4.0 &&
          e.state().at("preset.3/recall") == 0.0);
    CHECK("inverse ops", ap.value.inverseOps.size() == 2 &&
          ap.value.inverseOps[0].value == 0.40);
    CHECK("status partial", e.find(id.value)->status == Status::PartiallyApplied);
    CHECK("re-apply refused", e.apply(id.value, 112.0).error == Error::AlreadyResolved);
    // undo restores
    CHECK("undo depth", e.undoDepth() == 1);
    CHECK("undo ok", e.undo(113.0).ok);
    CHECK("undo restored", e.state().at("fixture.1/intensity") == 0.40 &&
          e.state().at("cue.2/fadeTime") == 1.0);
    CHECK("undo empty", e.undo(114.0).error == Error::NothingToUndo);
    // batch accept + full apply + absent-key inverse removes
    auto id2 = e.propose("new key", "", 0.6, Source::Injected,
                         {fx("fixture.9", "intensity", 0.5)}, 200.0, 60.0);
    auto d2 = e.diff(id2.value);
    CHECK("absent old", d2 && !d2.value[0].oldValue && d2.value[0].changed);
    CHECK("accept all", e.decideAll(id2.value, true, 201.0).ok);
    auto ap2 = e.apply(id2.value, 202.0);
    CHECK("full apply", ap2 && !ap2.value.partial && e.state().count("fixture.9/intensity") == 1);
    CHECK("inverse remove flag", ap2.value.inverseOps[0].remove);
    CHECK("undo removes key", e.undo(203.0).ok && e.state().count("fixture.9/intensity") == 0);
    // batch reject
    auto id3 = e.propose("no", "", 0.3, Source::Injected, {fx("fixture.2","intensity",0.1)}, 300.0, 60.0);
    CHECK("reject all", e.decideAll(id3.value, false, 301.0).ok &&
          e.find(id3.value)->status == Status::Rejected);
    CHECK("apply rejected refused", e.apply(id3.value, 302.0).error == Error::AlreadyResolved);
    // conflict: state changed since proposal
    auto id4 = e.propose("conflict", "", 0.9, Source::Injected,
                         {fx("fixture.2","intensity",0.99), fx("fixture.1","red",0.5)}, 400.0, 60.0);
    CHECK("external mutation", e.setStateField("fixture.2/intensity", 0.20, 401.0).ok);
    auto d4 = e.diff(id4.value);
    CHECK("diff conflict flag", d4.value[0].conflict && !d4.value[1].conflict);
    e.decideAll(id4.value, true, 402.0);
    const double redBefore = e.state().at("fixture.1/red");
    CHECK("apply conflict typed", e.apply(id4.value, 403.0).error == Error::Conflict);
    CHECK("conflict atomic no mutation", e.state().at("fixture.1/red") == redBefore &&
          e.state().at("fixture.2/intensity") == 0.20);
    CHECK("status conflicted", e.find(id4.value)->status == Status::Conflicted);
    // expiry
    auto id5 = e.propose("old", "", 0.5, Source::Injected, {fx("fixture.1","blue",0.1)}, 500.0, 10.0);
    CHECK("decide after expiry", e.decide(id5.value, 0, true, 511.0).error == Error::Expired &&
          e.find(id5.value)->status == Status::Expired);
    auto id6 = e.propose("old2", "", 0.5, Source::Injected, {fx("fixture.1","blue",0.2)}, 500.0, 10.0);
    e.decideAll(id6.value, true, 505.0);
    CHECK("apply after expiry", e.apply(id6.value, 511.0).error == Error::Expired);
    auto id7 = e.propose("old3", "", 0.5, Source::Injected, {fx("fixture.1","blue",0.3)}, 500.0, 10.0);
    CHECK("expire sweep", e.expireSweep(600.0) >= 1 && e.find(id7.value)->status == Status::Expired);
    // SIM rules labelled + deterministic
    Engine sim; sim.seedDemoState();
    CHECK("sim proposes 2", sim.proposeSim(1000.0) == 2);
    bool allSim = true;
    for (auto* s : sim.suggestions()) allSim = allSim && s->source == Source::SimRule &&
        s->title.rfind("SIM:", 0) == 0 && s->confidence > 0.0 && s->confidence <= 1.0;
    CHECK("sim labelled", allSim);
    Engine sim2; sim2.seedDemoState(); sim2.proposeSim(1000.0);
    CHECK("sim deterministic", sim.suggestions()[0]->items[0].op.value ==
          sim2.suggestions()[0]->items[0].op.value);
    // audit log grows and is ordered
    CHECK("audit nonempty", !e.audit().empty() && e.audit().front().action == "propose");
    bool seqOk = true;
    for (std::size_t i = 0; i < e.audit().size(); ++i) seqOk = seqOk && e.audit()[i].seq == i + 1;
    CHECK("audit seq", seqOk);
    bool hasApply = false, hasUndo = false, hasConflict = false;
    for (auto& a : e.audit()) {
        hasApply = hasApply || a.action == "apply";
        hasUndo = hasUndo || a.action == "undo";
        hasConflict = hasConflict || a.action == "conflict";
    }
    CHECK("audit actions", hasApply && hasUndo && hasConflict);
    std::printf("CHECK PASS %d/%d\n", checks - failures, checks);
    return failures ? 1 : 0;
}
