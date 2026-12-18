// M14.06 suggestion engine — see suggest.hpp. Deterministic, stdlib only.
#include "lumen/suggest/suggest.hpp"
#include <cmath>
#include <set>
#include <utility>

namespace lumen::suggest {

const char* toString(OpKind k) {
    switch (k) {
        case OpKind::SetFixtureAttr: return "fixture_attr";
        case OpKind::RecallPreset: return "preset_recall";
        case OpKind::CueEdit: return "cue_edit";
    }
    return "?";
}
const char* toString(Source s) {
    switch (s) {
        case Source::Injected: return "injected";
        case Source::SimRule: return "sim_rule";
        case Source::Operator: return "operator";
    }
    return "?";
}
const char* toString(Decision d) {
    switch (d) {
        case Decision::Pending: return "pending";
        case Decision::Accepted: return "accepted";
        case Decision::Rejected: return "rejected";
    }
    return "?";
}
const char* toString(Status s) {
    switch (s) {
        case Status::Pending: return "pending";
        case Status::PartiallyApplied: return "partially_applied";
        case Status::Applied: return "applied";
        case Status::Rejected: return "rejected";
        case Status::Expired: return "expired";
        case Status::Conflicted: return "conflicted";
    }
    return "?";
}
const char* toString(Error e) {
    switch (e) {
        case Error::None: return "none";
        case Error::EmptyOps: return "empty_ops";
        case Error::BadConfidence: return "bad_confidence";
        case Error::BadValue: return "bad_value";
        case Error::BadField: return "bad_field";
        case Error::DuplicateKey: return "duplicate_key";
        case Error::UnknownSuggestion: return "unknown_suggestion";
        case Error::BadItemIndex: return "bad_item_index";
        case Error::AlreadyResolved: return "already_resolved";
        case Error::Expired: return "expired";
        case Error::NoAcceptedItems: return "no_accepted_items";
        case Error::Conflict: return "conflict";
        case Error::NothingToUndo: return "nothing_to_undo";
        case Error::BadTtl: return "bad_ttl";
    }
    return "?";
}

static bool in(double v, double lo, double hi) { return v >= lo && v <= hi; }

bool Engine::validateOp(const Op& op, Error& err) {
    if (op.target.empty() || op.field.empty() ||
        op.target.find_first_of(" \t|/") != std::string::npos ||
        op.field.find_first_of(" \t|/") != std::string::npos) {
        err = Error::BadField; return false;
    }
    if (!op.remove && !std::isfinite(op.value)) { err = Error::BadValue; return false; }
    if (op.remove) return true;
    const std::string& f = op.field;
    bool ok = false;
    switch (op.kind) {
        case OpKind::SetFixtureAttr:
            if (f == "pan" || f == "tilt") ok = in(op.value, -1.0, 1.0);
            else if (f == "intensity" || f == "red" || f == "green" || f == "blue" ||
                     f == "white" || f == "zoom" || f == "focus" || f == "strobe")
                ok = in(op.value, 0.0, 1.0);
            else { err = Error::BadField; return false; }
            break;
        case OpKind::RecallPreset:
            if (f != "recall") { err = Error::BadField; return false; }
            ok = in(op.value, 0.0, 1.0);  // recall level / fade mix
            break;
        case OpKind::CueEdit:
            if (f == "fadeTime" || f == "followTime" || f == "delay")
                ok = in(op.value, 0.0, 3600.0);
            else if (f == "level") ok = in(op.value, 0.0, 1.0);
            else { err = Error::BadField; return false; }
            break;
    }
    if (!ok) { err = Error::BadValue; return false; }
    return true;
}

void Engine::log(double now, std::string action, std::uint64_t id, std::string detail) {
    audit_.push_back(AuditEntry{audit_.size() + 1, now, std::move(action), id, std::move(detail)});
}
void Engine::initState(std::map<std::string, double> state) { state_ = std::move(state); }

VoidResult Engine::setStateField(const std::string& key, double value, double now) {
    if (key.empty() || !std::isfinite(value)) return {false, Error::BadValue};
    state_[key] = value; ++version_;
    log(now, "external", 0, key);
    return {true, Error::None};
}

Result<std::uint64_t> Engine::propose(std::string title, std::string rationale,
                                      double confidence, Source source,
                                      std::vector<Op> ops, double now, double ttlSeconds) {
    Result<std::uint64_t> r;
    if (ops.empty()) { r.error = Error::EmptyOps; return r; }
    if (!std::isfinite(confidence) || confidence < 0.0 || confidence > 1.0) {
        r.error = Error::BadConfidence; return r;
    }
    if (!std::isfinite(ttlSeconds) || ttlSeconds <= 0.0) { r.error = Error::BadTtl; return r; }
    std::set<std::string> keys;
    for (const Op& op : ops) {
        Error e = Error::None;
        if (!validateOp(op, e) || op.remove) { r.error = op.remove ? Error::BadValue : e; return r; }
        if (!keys.insert(op.key()).second) { r.error = Error::DuplicateKey; return r; }
    }
    Suggestion s;
    s.id = nextId_++; s.title = std::move(title); s.rationale = std::move(rationale);
    s.confidence = confidence; s.source = source;
    s.createdAt = now; s.expiresAt = now + ttlSeconds; s.baseVersion = version_;
    for (Op& op : ops) {
        Item it; it.op = std::move(op);
        auto cur = state_.find(it.op.key());
        if (cur != state_.end()) it.baseValue = cur->second;
        s.items.push_back(std::move(it));
    }
    const std::uint64_t id = s.id;
    suggestions_.emplace(id, std::move(s));
    log(now, "propose", id, std::string(toString(source)));
    r.ok = true; r.value = id; return r;
}

void Engine::seedDemoState() {
    initState({{"fixture.1/intensity", 0.40}, {"fixture.1/red", 0.20},
               {"fixture.1/blue", 0.80}, {"fixture.2/intensity", 0.55},
               {"preset.3/recall", 0.0}, {"cue.2/fadeTime", 1.0},
               {"cue.2/level", 0.70}});
}

int Engine::proposeSim(double now) {
    // Deterministic SIM rules (labelled): no model, no inference claim.
    int made = 0;
    auto get = [&](const char* k, double dflt) {
        auto it = state_.find(k); return it == state_.end() ? dflt : it->second;
    };
    if (get("fixture.1/intensity", 0.0) < 0.85) {
        auto r = propose("SIM: alza frontale caldo",
                         "Regola SIM: intensity fixture.1 sotto 0.85, alza e scalda il colore.",
                         0.72, Source::SimRule,
                         {Op{OpKind::SetFixtureAttr, "fixture.1", "intensity", 0.85, false},
                          Op{OpKind::SetFixtureAttr, "fixture.1", "red", 0.90, false},
                          Op{OpKind::SetFixtureAttr, "fixture.1", "blue", 0.25, false}},
                         now, 300.0);
        if (r) ++made;
    }
    {
        auto r = propose("SIM: richiama preset 3 e allunga fade cue 2",
                         "Regola SIM: preset.3 non richiamato e fade cue.2 breve.",
                         0.64, Source::SimRule,
                         {Op{OpKind::RecallPreset, "preset.3", "recall", 1.0, false},
                          Op{OpKind::CueEdit, "cue.2", "fadeTime", 3.5, false},
                          Op{OpKind::CueEdit, "cue.2", "level", 0.90, false}},
                         now, 300.0);
        if (r) ++made;
    }
    return made;
}

const Suggestion* Engine::find(std::uint64_t id) const {
    auto it = suggestions_.find(id);
    return it == suggestions_.end() ? nullptr : &it->second;
}
Suggestion* Engine::findMut(std::uint64_t id) {
    auto it = suggestions_.find(id);
    return it == suggestions_.end() ? nullptr : &it->second;
}
std::vector<const Suggestion*> Engine::suggestions() const {
    std::vector<const Suggestion*> out;
    for (const auto& [id, s] : suggestions_) { (void)id; out.push_back(&s); }
    return out;
}
int Engine::pendingCount() const {
    int n = 0;
    for (const auto& [id, s] : suggestions_) { (void)id; if (s.status == Status::Pending) ++n; }
    return n;
}

Result<std::vector<DiffEntry>> Engine::diff(std::uint64_t id) const {
    Result<std::vector<DiffEntry>> r;
    const Suggestion* s = find(id);
    if (!s) { r.error = Error::UnknownSuggestion; return r; }
    for (const Item& it : s->items) {
        DiffEntry d; d.key = it.op.key(); d.kind = it.op.kind;
        d.newValue = it.op.value; d.decision = it.decision;
        auto cur = state_.find(d.key);
        if (cur != state_.end()) d.oldValue = cur->second;
        d.changed = !d.oldValue || *d.oldValue != d.newValue;
        d.conflict = (d.oldValue.has_value() != it.baseValue.has_value()) ||
                     (d.oldValue && it.baseValue && *d.oldValue != *it.baseValue);
        r.value.push_back(std::move(d));
    }
    r.ok = true; return r;
}

VoidResult Engine::decide(std::uint64_t id, std::size_t idx, bool accept, double now) {
    Suggestion* s = findMut(id);
    if (!s) return {false, Error::UnknownSuggestion};
    if (idx >= s->items.size()) return {false, Error::BadItemIndex};
    if (s->status != Status::Pending) return {false, Error::AlreadyResolved};
    if (isExpired(*s, now)) { s->status = Status::Expired; log(now, "expire", id, "decide"); return {false, Error::Expired}; }
    Item& it = s->items[idx];
    if (it.decision != Decision::Pending) return {false, Error::AlreadyResolved};
    it.decision = accept ? Decision::Accepted : Decision::Rejected;
    if (accept) ++teachAccepted_; else ++teachRejected_;
    log(now, "decide", id, it.op.key() + (accept ? " accept" : " reject"));
    return {true, Error::None};
}

VoidResult Engine::decideAll(std::uint64_t id, bool accept, double now) {
    Suggestion* s = findMut(id);
    if (!s) return {false, Error::UnknownSuggestion};
    if (s->status != Status::Pending) return {false, Error::AlreadyResolved};
    if (isExpired(*s, now)) { s->status = Status::Expired; log(now, "expire", id, "decide_all"); return {false, Error::Expired}; }
    for (Item& it : s->items) {
        if (it.decision != Decision::Pending) continue;
        it.decision = accept ? Decision::Accepted : Decision::Rejected;
        if (accept) ++teachAccepted_; else ++teachRejected_;
    }
    log(now, "decide_all", id, accept ? "accept" : "reject");
    if (!accept) { s->status = Status::Rejected; log(now, "reject", id, "all"); }
    return {true, Error::None};
}

Result<ApplyResult> Engine::apply(std::uint64_t id, double now) {
    Result<ApplyResult> r;
    Suggestion* s = findMut(id);
    if (!s) { r.error = Error::UnknownSuggestion; return r; }
    if (s->status != Status::Pending) { r.error = Error::AlreadyResolved; return r; }
    if (isExpired(*s, now)) {
        s->status = Status::Expired; log(now, "expire", id, "apply");
        r.error = Error::Expired; return r;
    }
    int accepted = 0;
    for (const Item& it : s->items) if (it.decision == Decision::Accepted) ++accepted;
    if (accepted == 0) { r.error = Error::NoAcceptedItems; return r; }
    // Conflict check first: atomic, no partial mutation on conflict.
    for (const Item& it : s->items) {
        if (it.decision != Decision::Accepted) continue;
        auto cur = state_.find(it.op.key());
        const bool curHas = cur != state_.end();
        if (curHas != it.baseValue.has_value() ||
            (curHas && it.baseValue && cur->second != *it.baseValue)) {
            s->status = Status::Conflicted;
            log(now, "conflict", id, it.op.key());
            r.error = Error::Conflict; return r;
        }
    }
    ApplyResult out;
    for (const Item& it : s->items) {
        if (it.decision != Decision::Accepted) continue;
        Op inv = it.op;
        if (it.baseValue) { inv.value = *it.baseValue; inv.remove = false; }
        else { inv.remove = true; }
        out.inverseOps.push_back(inv);
        state_[it.op.key()] = it.op.value;
        ++out.appliedItems;
    }
    ++version_;
    out.newState = state_;
    out.partial = out.appliedItems < static_cast<int>(s->items.size());
    s->status = out.partial ? Status::PartiallyApplied : Status::Applied;
    undoStack_.push_back(out.inverseOps);
    log(now, "apply", id, std::to_string(out.appliedItems) + (out.partial ? " partial" : " full"));
    r.ok = true; r.value = std::move(out); return r;
}

VoidResult Engine::undo(double now) {
    if (undoStack_.empty()) return {false, Error::NothingToUndo};
    std::vector<Op> inv = undoStack_.back(); undoStack_.pop_back();
    for (const Op& op : inv) {
        if (op.remove) state_.erase(op.key());
        else state_[op.key()] = op.value;
    }
    ++version_;
    log(now, "undo", 0, std::to_string(inv.size()) + " ops");
    return {true, Error::None};
}

int Engine::expireSweep(double now) {
    int n = 0;
    for (auto& [id, s] : suggestions_) {
        if (s.status == Status::Pending && isExpired(s, now)) {
            s.status = Status::Expired; ++n; log(now, "expire", id, "sweep");
        }
    }
    return n;
}

}  // namespace lumen::suggest
