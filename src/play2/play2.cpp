// LUMEN play2 implementation. See include/lumen/play2/play2.hpp.
#include "lumen/play2/play2.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>
#include <sstream>
#include <utility>

namespace lumen::play2 {
namespace {

constexpr double kEps = 1e-9;
bool finite(double v) { return std::isfinite(v); }
bool sameNumber(double a, double b) { return std::abs(a - b) <= kEps; }
bool validCueNumber(double n) { return finite(n) && n > 0 && n <= kMaxCueNumber; }
bool validSeconds(double v) { return finite(v) && v >= 0 && v <= kMaxTimingSec; }

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::string fmt(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}
std::string fmtShort(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%g", v);
    return buf;
}

// ---- text escaping for persistence: \\ \t \n \r only ----
std::string esc(const std::string& s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '\\': out += "\\\\"; break;
            case '\t': out += "\\t"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            default: out += c;
        }
    }
    return out;
}
bool unesc(const std::string& s, std::string& out) {
    out.clear();
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\\') { out += s[i]; continue; }
        if (++i >= s.size()) return false;
        switch (s[i]) {
            case '\\': out += '\\'; break;
            case 't': out += '\t'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            default: return false;
        }
    }
    return true;
}
std::vector<std::string> split(const std::string& s, char delim) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == delim) { out.push_back(cur); cur.clear(); }
        else cur += c;
    }
    out.push_back(cur);
    return out;
}
bool parseDouble(const std::string& s, double& v) {
    if (s.empty()) return false;
    try {
        std::size_t used = 0;
        v = std::stod(s, &used);
        return used == s.size() && std::isfinite(v);
    } catch (...) { return false; }
}
bool parseInt(const std::string& s, long long& v) {
    if (s.empty()) return false;
    try {
        std::size_t used = 0;
        v = std::stoll(s, &used);
        return used == s.size();
    } catch (...) { return false; }
}
bool parseBool(const std::string& s, bool& v) {
    if (s == "0") { v = false; return true; }
    if (s == "1") { v = true; return true; }
    return false;
}

const char* className(AttrClass c) { return pb::toString(c); }
bool classFromName(const std::string& s, AttrClass& c) {
    for (AttrClass k : {AttrClass::Intensity, AttrClass::Position, AttrClass::Color,
                        AttrClass::Beam, AttrClass::Other})
        if (s == className(k)) { c = k; return true; }
    return false;
}
std::string curveEncode(const Curve& c) {
    return std::to_string(static_cast<int>(c.kind)) + "," + fmt(c.x1) + "," +
           fmt(c.y1) + "," + fmt(c.x2) + "," + fmt(c.y2);
}
bool curveDecode(const std::string& s, Curve& c) {
    auto parts = split(s, ',');
    if (parts.size() != 5) return false;
    long long kind = 0;
    if (!parseInt(parts[0], kind) || kind < 0 ||
        kind > static_cast<long long>(pb::CurveKind::Bezier)) return false;
    c.kind = static_cast<pb::CurveKind>(kind);
    return parseDouble(parts[1], c.x1) && parseDouble(parts[2], c.y1) &&
           parseDouble(parts[3], c.x2) && parseDouble(parts[4], c.y2) && c.valid();
}

// TimingPatch <-> "key=value;key=value" ("" = empty patch).
std::string timingEncode(const TimingPatch& p) {
    std::vector<std::string> kv;
    auto num = [&](const char* k, const std::optional<double>& v) {
        if (v) kv.push_back(std::string(k) + "=" + fmt(*v));
    };
    num("delayIn", p.delayIn); num("fadeIn", p.fadeIn);
    num("delayOut", p.delayOut); num("fadeOut", p.fadeOut);
    if (p.curveIn) kv.push_back("curveIn=" + curveEncode(*p.curveIn));
    if (p.curveOut) kv.push_back("curveOut=" + curveEncode(*p.curveOut));
    num("follow", p.followTime); num("tc", p.timecodeSec);
    if (p.trigger) kv.push_back("trigger=" + std::to_string(static_cast<int>(*p.trigger)));
    for (const auto& [cls, ct] : p.perClass) {
        std::string pre = std::string("cls.") + className(cls) + ".";
        auto cnum = [&](const char* k, const std::optional<double>& v) {
            if (v) kv.push_back(pre + k + "=" + fmt(*v));
        };
        cnum("delayIn", ct.delayIn); cnum("fadeIn", ct.fadeIn);
        cnum("delayOut", ct.delayOut); cnum("fadeOut", ct.fadeOut);
        if (ct.curveIn) kv.push_back(pre + "curveIn=" + curveEncode(*ct.curveIn));
        if (ct.curveOut) kv.push_back(pre + "curveOut=" + curveEncode(*ct.curveOut));
    }
    std::string out;
    for (std::size_t i = 0; i < kv.size(); ++i) { if (i) out += ';'; out += kv[i]; }
    return out;
}
bool timingDecode(const std::string& s, TimingPatch& p) {
    p = TimingPatch{};
    if (s.empty()) return true;
    for (const std::string& item : split(s, ';')) {
        auto eq = item.find('=');
        if (eq == std::string::npos) return false;
        std::string key = item.substr(0, eq), val = item.substr(eq + 1);
        double d = 0;
        auto num = [&](std::optional<double>& dst) {
            if (!parseDouble(val, d)) return false;
            dst = d; return true;
        };
        if (key == "delayIn") { if (!num(p.delayIn)) return false; }
        else if (key == "fadeIn") { if (!num(p.fadeIn)) return false; }
        else if (key == "delayOut") { if (!num(p.delayOut)) return false; }
        else if (key == "fadeOut") { if (!num(p.fadeOut)) return false; }
        else if (key == "follow") { if (!num(p.followTime)) return false; }
        else if (key == "tc") { if (!num(p.timecodeSec)) return false; }
        else if (key == "curveIn" || key == "curveOut") {
            Curve c;
            if (!curveDecode(val, c)) return false;
            (key == "curveIn" ? p.curveIn : p.curveOut) = c;
        } else if (key == "trigger") {
            long long t = 0;
            if (!parseInt(val, t) || t < 0 || t > 2) return false;
            p.trigger = static_cast<TriggerMode>(t);
        } else if (key.rfind("cls.", 0) == 0) {
            auto rest = split(key.substr(4), '.');
            if (rest.size() != 2) return false;
            AttrClass cls;
            if (!classFromName(rest[0], cls)) return false;
            ClassTiming& ct = p.perClass[cls];
            const std::string& f = rest[1];
            if (f == "delayIn") { if (!num(ct.delayIn)) return false; }
            else if (f == "fadeIn") { if (!num(ct.fadeIn)) return false; }
            else if (f == "delayOut") { if (!num(ct.delayOut)) return false; }
            else if (f == "fadeOut") { if (!num(ct.fadeOut)) return false; }
            else if (f == "curveIn" || f == "curveOut") {
                Curve c;
                if (!curveDecode(val, c)) return false;
                (f == "curveIn" ? ct.curveIn : ct.curveOut) = c;
            } else return false;
        } else return false;
    }
    return static_cast<bool>(p.validate());
}

bool curveEqual(const Curve& a, const Curve& b) {
    return a.kind == b.kind && a.x1 == b.x1 && a.y1 == b.y1 && a.x2 == b.x2 && a.y2 == b.y2;
}
template <typename T>
bool optEqual(const std::optional<T>& a, const std::optional<T>& b) {
    if (a.has_value() != b.has_value()) return false;
    return !a || *a == *b;
}
bool optCurveEqual(const std::optional<Curve>& a, const std::optional<Curve>& b) {
    if (a.has_value() != b.has_value()) return false;
    return !a || curveEqual(*a, *b);
}

Status checkConfig(const ExecutorConfig& c) {
    if (c.priority < -100 || c.priority > 100)
        return Status::fail("executor priority out of range [-100,100]");
    if (!validSeconds(c.releaseFade)) return Status::fail("invalid releaseFade");
    if (c.defaultFade >= 0 && !validSeconds(c.defaultFade))
        return Status::fail("invalid defaultFade");
    if (c.sequenceId < 0) return Status::fail("invalid sequenceId");
    if (c.chase && c.chase->enabled && c.chase->stepSeconds() <= 0)
        return Status::fail("invalid chase config");
    return Status::success();
}

}  // namespace

// ------------------------------------------------------------ timing patch
bool TimingPatch::empty() const {
    return !delayIn && !fadeIn && !delayOut && !fadeOut && !curveIn && !curveOut &&
           perClass.empty() && !followTime && !trigger && !timecodeSec;
}

TimingPatch& TimingPatch::overlay(const TimingPatch& o) {
    if (o.delayIn) delayIn = o.delayIn;
    if (o.fadeIn) fadeIn = o.fadeIn;
    if (o.delayOut) delayOut = o.delayOut;
    if (o.fadeOut) fadeOut = o.fadeOut;
    if (o.curveIn) curveIn = o.curveIn;
    if (o.curveOut) curveOut = o.curveOut;
    if (o.followTime) followTime = o.followTime;
    if (o.trigger) trigger = o.trigger;
    if (o.timecodeSec) timecodeSec = o.timecodeSec;
    for (const auto& [cls, ct] : o.perClass) {
        ClassTiming& dst = perClass[cls];
        if (ct.delayIn) dst.delayIn = ct.delayIn;
        if (ct.fadeIn) dst.fadeIn = ct.fadeIn;
        if (ct.delayOut) dst.delayOut = ct.delayOut;
        if (ct.fadeOut) dst.fadeOut = ct.fadeOut;
        if (ct.curveIn) dst.curveIn = ct.curveIn;
        if (ct.curveOut) dst.curveOut = ct.curveOut;
    }
    return *this;
}

Status TimingPatch::validate() const {
    auto sec = [](const char* name, const std::optional<double>& v) -> Status {
        if (v && !validSeconds(*v))
            return Status::fail(std::string("invalid ") + name + " (0.." +
                                fmtShort(kMaxTimingSec) + " s)");
        return Status::success();
    };
    for (auto [name, v] : {std::pair{"delayIn", delayIn}, {"fadeIn", fadeIn},
                           {"delayOut", delayOut}, {"fadeOut", fadeOut}})
        if (auto s = sec(name, v); !s) return s;
    if (curveIn && !curveIn->valid()) return Status::fail("invalid curveIn");
    if (curveOut && !curveOut->valid()) return Status::fail("invalid curveOut");
    if (followTime && (!finite(*followTime) || *followTime < -1 ||
                       *followTime > kMaxTimingSec))
        return Status::fail("invalid followTime");
    if (timecodeSec && (!finite(*timecodeSec) || *timecodeSec < -1 ||
                        *timecodeSec > 24 * 3600))
        return Status::fail("invalid timecodeSec");
    for (const auto& [cls, ct] : perClass) {
        (void)cls;
        for (auto [name, v] : {std::pair{"delayIn", ct.delayIn}, {"fadeIn", ct.fadeIn},
                               {"delayOut", ct.delayOut}, {"fadeOut", ct.fadeOut}})
            if (auto s = sec(name, v); !s) return s;
        if (ct.curveIn && !ct.curveIn->valid()) return Status::fail("invalid class curveIn");
        if (ct.curveOut && !ct.curveOut->valid()) return Status::fail("invalid class curveOut");
    }
    return Status::success();
}

TimingPatch TimingPatch::fromTiming(const CueTiming& t) {
    TimingPatch p;
    p.delayIn = t.delayIn; p.fadeIn = t.fadeIn;
    p.delayOut = t.delayOut; p.fadeOut = t.fadeOut;
    p.curveIn = t.curveIn; p.curveOut = t.curveOut;
    p.perClass = t.perClass;
    p.followTime = t.followTime; p.trigger = t.trigger; p.timecodeSec = t.timecodeSec;
    return p;
}

bool TimingPatch::operator==(const TimingPatch& o) const {
    if (!optEqual(delayIn, o.delayIn) || !optEqual(fadeIn, o.fadeIn) ||
        !optEqual(delayOut, o.delayOut) || !optEqual(fadeOut, o.fadeOut) ||
        !optCurveEqual(curveIn, o.curveIn) || !optCurveEqual(curveOut, o.curveOut) ||
        !optEqual(followTime, o.followTime) || !optEqual(trigger, o.trigger) ||
        !optEqual(timecodeSec, o.timecodeSec) || perClass.size() != o.perClass.size())
        return false;
    for (const auto& [cls, ct] : perClass) {
        auto it = o.perClass.find(cls);
        if (it == o.perClass.end()) return false;
        const ClassTiming& b = it->second;
        if (!optEqual(ct.delayIn, b.delayIn) || !optEqual(ct.fadeIn, b.fadeIn) ||
            !optEqual(ct.delayOut, b.delayOut) || !optEqual(ct.fadeOut, b.fadeOut) ||
            !optCurveEqual(ct.curveIn, b.curveIn) || !optCurveEqual(ct.curveOut, b.curveOut))
            return false;
    }
    return true;
}

TimingDefaults TimingDefaults::builtin() { return {"Builtin", {}}; }
TimingDefaults TimingDefaults::snap() {
    TimingDefaults d{"Snap", {}};
    d.timing.fadeIn = 0; d.timing.fadeOut = 0;
    Curve s; s.kind = pb::CurveKind::SnapStart;
    d.timing.curveIn = s; d.timing.curveOut = s;
    return d;
}
TimingDefaults TimingDefaults::theatrical() {
    TimingDefaults d{"Theatrical", {}};
    d.timing.fadeIn = 3; d.timing.fadeOut = 3;
    d.timing.curveIn = Curve::easeInOut(); d.timing.curveOut = Curve::easeInOut();
    // Position moves slower than intensity in a theatrical look.
    d.timing.perClass[AttrClass::Position].fadeIn = 5;
    d.timing.perClass[AttrClass::Position].fadeOut = 5;
    return d;
}
TimingDefaults TimingDefaults::concert() {
    TimingDefaults d{"Concert", {}};
    d.timing.fadeIn = 0.5; d.timing.fadeOut = 1;
    Curve e; e.kind = pb::CurveKind::EaseOut;
    d.timing.curveIn = e; d.timing.curveOut = e;
    return d;
}
TimingDefaults TimingDefaults::slowFade() {
    TimingDefaults d{"Slow fade", {}};
    d.timing.fadeIn = 10; d.timing.fadeOut = 10;
    Curve s; s.kind = pb::CurveKind::Sine;
    d.timing.curveIn = s; d.timing.curveOut = s;
    return d;
}
TimingDefaults TimingDefaults::followShow() {
    TimingDefaults d = theatrical();
    d.name = "Follow show";
    d.timing.trigger = TriggerMode::Follow;
    d.timing.followTime = 2;
    return d;
}

const char* toString(TimingSource s) {
    switch (s) {
        case TimingSource::Builtin: return "builtin";
        case TimingSource::Show: return "show";
        case TimingSource::List: return "list";
        case TimingSource::Cue: return "cue";
    }
    return "?";
}

ResolvedTiming resolveTiming(const TimingPatch& show, const TimingPatch& list,
                             const TimingPatch& cue) {
    ResolvedTiming r;
    CueTiming& t = r.timing;  // starts at builtin: zeros, linear, Go
    auto& prov = r.provenance;
    for (const char* f : {"delayIn", "fadeIn", "delayOut", "fadeOut", "curveIn",
                          "curveOut", "followTime", "trigger", "timecodeSec"})
        prov[f] = TimingSource::Builtin;
    auto apply = [&](const TimingPatch& p, TimingSource src) {
        if (p.delayIn) { t.delayIn = *p.delayIn; prov["delayIn"] = src; }
        if (p.fadeIn) { t.fadeIn = *p.fadeIn; prov["fadeIn"] = src; }
        if (p.delayOut) { t.delayOut = *p.delayOut; prov["delayOut"] = src; }
        if (p.fadeOut) { t.fadeOut = *p.fadeOut; prov["fadeOut"] = src; }
        if (p.curveIn) { t.curveIn = *p.curveIn; prov["curveIn"] = src; }
        if (p.curveOut) { t.curveOut = *p.curveOut; prov["curveOut"] = src; }
        if (p.followTime) { t.followTime = *p.followTime; prov["followTime"] = src; }
        if (p.trigger) { t.trigger = *p.trigger; prov["trigger"] = src; }
        if (p.timecodeSec) { t.timecodeSec = *p.timecodeSec; prov["timecodeSec"] = src; }
        for (const auto& [cls, ct] : p.perClass) {
            ClassTiming& dst = t.perClass[cls];
            std::string pre = std::string("perClass.") + className(cls) + ".";
            if (ct.delayIn) { dst.delayIn = ct.delayIn; prov[pre + "delayIn"] = src; }
            if (ct.fadeIn) { dst.fadeIn = ct.fadeIn; prov[pre + "fadeIn"] = src; }
            if (ct.delayOut) { dst.delayOut = ct.delayOut; prov[pre + "delayOut"] = src; }
            if (ct.fadeOut) { dst.fadeOut = ct.fadeOut; prov[pre + "fadeOut"] = src; }
            if (ct.curveIn) { dst.curveIn = ct.curveIn; prov[pre + "curveIn"] = src; }
            if (ct.curveOut) { dst.curveOut = ct.curveOut; prov[pre + "curveOut"] = src; }
        }
    };
    apply(show, TimingSource::Show);
    apply(list, TimingSource::List);
    apply(cue, TimingSource::Cue);
    return r;
}
ResolvedTiming resolveTiming(const TimingDefaults& show, const TimingDefaults& list,
                             const TimingPatch& cue) {
    return resolveTiming(show.timing, list.timing, cue);
}

std::string ResolvedTiming::explain() const {
    std::ostringstream os;
    bool first = true;
    auto field = [&](const std::string& name, const std::string& value) {
        if (!first) os << ", ";
        first = false;
        auto it = provenance.find(name);
        os << name << "=" << value << " ("
           << toString(it == provenance.end() ? TimingSource::Builtin : it->second) << ")";
    };
    field("delayIn", fmtShort(timing.delayIn));
    field("fadeIn", fmtShort(timing.fadeIn));
    field("delayOut", fmtShort(timing.delayOut));
    field("fadeOut", fmtShort(timing.fadeOut));
    field("curveIn", pb::toString(timing.curveIn.kind));
    field("curveOut", pb::toString(timing.curveOut.kind));
    if (timing.trigger != TriggerMode::Go || timing.followTime >= 0)
        field("followTime", fmtShort(timing.followTime));
    return os.str();
}

// Fast path: same layered result as resolveTiming() without building the
// provenance map (export/stats/validate run this per cue).
static CueTiming resolveFast(const TimingPatch& show, const TimingPatch& list,
                      const TimingPatch& cue) {
    TimingPatch merged;
    merged.overlay(show).overlay(list).overlay(cue);
    CueTiming t;
    if (merged.delayIn) t.delayIn = *merged.delayIn;
    if (merged.fadeIn) t.fadeIn = *merged.fadeIn;
    if (merged.delayOut) t.delayOut = *merged.delayOut;
    if (merged.fadeOut) t.fadeOut = *merged.fadeOut;
    if (merged.curveIn) t.curveIn = *merged.curveIn;
    if (merged.curveOut) t.curveOut = *merged.curveOut;
    t.perClass = merged.perClass;
    if (merged.followTime) t.followTime = *merged.followTime;
    if (merged.trigger) t.trigger = *merged.trigger;
    if (merged.timecodeSec) t.timecodeSec = *merged.timecodeSec;
    return t;
}
static CueTiming resolveFast(const TimingDefaults& show, const TimingDefaults& list,
                      const TimingPatch& cue) {
    return resolveFast(show.timing, list.timing, cue);
}

EffectiveClassTiming effectiveFor(const CueTiming& t, AttrClass cls) {
    EffectiveClassTiming e{t.delayIn, t.fadeIn, t.delayOut, t.fadeOut,
                           t.curveIn, t.curveOut};
    auto it = t.perClass.find(cls);
    if (it != t.perClass.end()) {
        const ClassTiming& c = it->second;
        if (c.delayIn) e.delayIn = *c.delayIn;
        if (c.fadeIn) e.fadeIn = *c.fadeIn;
        if (c.delayOut) e.delayOut = *c.delayOut;
        if (c.fadeOut) e.fadeOut = *c.fadeOut;
        if (c.curveIn) e.curveIn = *c.curveIn;
        if (c.curveOut) e.curveOut = *c.curveOut;
    }
    return e;
}

Status CueEntry::validate() const {
    if (!validCueNumber(number))
        return Status::fail("cue number out of range (0.." + fmtShort(kMaxCueNumber) + "]");
    if (auto s = timing.validate(); !s) return s;
    for (const auto& [param, v] : values) {
        (void)param;
        if (!finite(v.value) || v.value < 0 || v.value > 1)
            return Status::fail("cue value out of range 0..1");
    }
    return Status::success();
}

// ------------------------------------------------------------------ cue list
CueList::Snapshot CueList::snapshot() const {
    return {id, name, tracking, loop, defaults, entries_};
}
void CueList::restore(const Snapshot& s) {
    id = s.id; name = s.name; tracking = s.tracking; loop = s.loop;
    defaults = s.defaults; entries_ = s.entries;
}
void CueList::checkpoint() {
    if (txnDepth_ > 0 && txnCheckpointed_) return;
    undo_.push_back(snapshot());
    if (undo_.size() > kMaxUndoDepth) undo_.erase(undo_.begin());
    redo_.clear();
    if (txnDepth_ > 0) txnCheckpointed_ = true;
}
void CueList::beginTransaction() { ++txnDepth_; }
void CueList::endTransaction() {
    if (txnDepth_ > 0 && --txnDepth_ == 0) txnCheckpointed_ = false;
}
Status CueList::undo() {
    if (txnDepth_ > 0) return Status::fail("undo inside a transaction");
    if (undo_.empty()) return Status::fail("nothing to undo");
    redo_.push_back(snapshot());
    restore(undo_.back());
    undo_.pop_back();
    return Status::success();
}
Status CueList::redo() {
    if (txnDepth_ > 0) return Status::fail("redo inside a transaction");
    if (redo_.empty()) return Status::fail("nothing to redo");
    undo_.push_back(snapshot());
    restore(redo_.back());
    redo_.pop_back();
    return Status::success();
}
void CueList::clearHistory() { undo_.clear(); redo_.clear(); }

const CueEntry* CueList::find(double number) const {
    for (const auto& e : entries_)
        if (sameNumber(e.number, number)) return &e;
    return nullptr;
}
CueEntry* CueList::findMut(double number) {
    for (auto& e : entries_)
        if (sameNumber(e.number, number)) return &e;
    return nullptr;
}
std::optional<std::size_t> CueList::indexOf(double number) const {
    for (std::size_t i = 0; i < entries_.size(); ++i)
        if (sameNumber(entries_[i].number, number)) return i;
    return std::nullopt;
}
std::optional<double> CueList::nextNumber(double after) const {
    for (const auto& e : entries_)
        if (e.number > after + kEps) return e.number;
    return std::nullopt;
}
std::optional<double> CueList::prevNumber(double before) const {
    std::optional<double> out;
    for (const auto& e : entries_) {
        if (e.number < before - kEps) out = e.number;
        else break;
    }
    return out;
}
std::optional<double> CueList::suggestAfter(double number) const {
    if (!find(number)) return std::nullopt;
    auto next = nextNumber(number);
    if (!next) {
        double cand = std::floor(number) + 1;
        if (cand <= number + kEps) cand = number + 1;
        return validCueNumber(cand) ? std::optional<double>(cand) : std::nullopt;
    }
    double mid = (number + *next) / 2;
    if (mid - number <= 1e-6 || *next - mid <= 1e-6) return std::nullopt;
    return mid;
}
std::optional<double> CueList::suggestBefore(double number) const {
    if (!find(number)) return std::nullopt;
    auto prev = prevNumber(number);
    if (!prev) {
        double cand = number / 2;
        return cand > 1e-6 ? std::optional<double>(cand) : std::nullopt;
    }
    double mid = (*prev + number) / 2;
    if (mid - *prev <= 1e-6 || number - mid <= 1e-6) return std::nullopt;
    return mid;
}
std::vector<double> CueList::numbers() const {
    std::vector<double> out;
    out.reserve(entries_.size());
    for (const auto& e : entries_) out.push_back(e.number);
    return out;
}
std::vector<double> CueList::search(const CueFilter& f, const TimingDefaults& show) const {
    std::vector<double> out;
    std::string needle = lower(f.nameContains);
    for (const auto& e : entries_) {
        if (!needle.empty() && lower(e.name).find(needle) == std::string::npos) continue;
        if (f.hasParam && !e.values.count(*f.hasParam)) continue;
        if (f.block && e.block != *f.block) continue;
        if (f.enabled && e.enabled != *f.enabled) continue;
        if (f.trigger &&
            resolveFast(show, defaults, e.timing).trigger != *f.trigger)
            continue;
        out.push_back(e.number);
    }
    return out;
}
CueListStats CueList::stats(const TimingDefaults& show) const {
    CueListStats s;
    s.cues = entries_.size();
    std::set<ParamId> params;
    for (const auto& e : entries_) {
        if (e.block) ++s.blockCues;
        for (const auto& [p, v] : e.values) { (void)v; params.insert(p); }
        if (!e.enabled) continue;
        ++s.enabledCues;
        auto t = resolveFast(show, defaults, e.timing);
        if (t.trigger == TriggerMode::Follow && t.followTime >= 0) ++s.followCues;
        s.estimatedDurationSec +=
            std::max(t.delayIn + t.fadeIn, t.delayOut + t.fadeOut) +
            (t.trigger == TriggerMode::Follow && t.followTime > 0 ? t.followTime : 0);
    }
    s.distinctParams = params.size();
    if (!entries_.empty()) {
        s.firstNumber = entries_.front().number;
        s.lastNumber = entries_.back().number;
    }
    return s;
}
std::vector<std::string> CueList::validate(const TimingDefaults& show) const {
    std::vector<std::string> w;
    if (id <= 0) w.push_back("cue list id must be > 0");
    if (auto s = defaults.validate(); !s) w.push_back("defaults: " + s.error);
    double prevTc = -1;
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        const CueEntry& e = entries_[i];
        std::string at = "cue " + fmtShort(e.number) + ": ";
        if (auto s = e.validate(); !s) w.push_back(at + s.error);
        if (i && sameNumber(entries_[i - 1].number, e.number))
            w.push_back(at + "duplicate cue number");
        if (e.values.empty()) w.push_back(at + "no values");
        auto t = resolveFast(show, defaults, e.timing);
        bool lastEnabled = true;
        for (std::size_t j = i + 1; j < entries_.size(); ++j)
            if (entries_[j].enabled) { lastEnabled = false; break; }
        if (e.enabled && lastEnabled && t.trigger == TriggerMode::Follow &&
            t.followTime >= 0 && !loop)
            w.push_back(at + "follow on last cue (nothing to follow to)");
        if (t.trigger == TriggerMode::Timecode) {
            if (t.timecodeSec < 0) w.push_back(at + "timecode trigger without timecode");
            else if (prevTc >= 0 && t.timecodeSec < prevTc)
                w.push_back(at + "timecode goes backwards");
            if (t.timecodeSec >= 0) prevTc = t.timecodeSec;
        }
        if (t.trigger == TriggerMode::Follow && t.followTime < 0)
            w.push_back(at + "follow trigger without follow time");
    }
    return w;
}
std::string CueList::describe(const TimingDefaults& show) const {
    auto s = stats(show);
    std::ostringstream os;
    os << "Cue list " << id << " \"" << name << "\" (" << s.cues << " cues, "
       << s.enabledCues << " enabled, " << (tracking ? "tracking" : "cue-only")
       << (loop ? ", loop" : "") << ", defaults \"" << defaults.name << "\")";
    for (const auto& e : entries_) {
        auto r = resolveTiming(show, defaults, e.timing);
        os << "\n  " << fmtShort(e.number) << " \"" << e.name << "\""
           << (e.block ? " [block]" : "") << (e.enabled ? "" : " [disabled]")
           << " values=" << e.values.size() << " " << r.explain();
    }
    return os.str();
}

namespace {
void insertSorted(std::vector<CueEntry>& v, CueEntry e) {
    auto it = std::lower_bound(v.begin(), v.end(), e.number,
                               [](const CueEntry& a, double n) { return a.number < n; });
    v.insert(it, std::move(e));
}
}  // namespace

Status CueList::add(CueEntry entry, DuplicatePolicy policy) {
    if (auto s = entry.validate(); !s) return s;
    if (find(entry.number) && policy == DuplicatePolicy::Reject)
        return Status::fail("cue " + fmtShort(entry.number) + " already exists");
    checkpoint();
    if (CueEntry* old = findMut(entry.number)) *old = std::move(entry);
    else insertSorted(entries_, std::move(entry));
    return Status::success();
}
Status CueList::insertAfter(double after, CueEntry entry) {
    if (!find(after)) return Status::fail("no cue " + fmtShort(after));
    if (entry.number <= 0) {
        auto sug = suggestAfter(after);
        if (!sug) return Status::fail("no room after cue " + fmtShort(after) +
                                      "; renumber first");
        entry.number = *sug;
    } else if (entry.number <= after + kEps ||
               (nextNumber(after) && entry.number >= *nextNumber(after) - kEps)) {
        return Status::fail("insert number is not between neighbours");
    }
    return add(std::move(entry));
}
Status CueList::insertBefore(double before, CueEntry entry) {
    if (!find(before)) return Status::fail("no cue " + fmtShort(before));
    if (entry.number <= 0) {
        auto sug = suggestBefore(before);
        if (!sug) return Status::fail("no room before cue " + fmtShort(before) +
                                      "; renumber first");
        entry.number = *sug;
    } else if (entry.number >= before - kEps ||
               (prevNumber(before) && entry.number <= *prevNumber(before) + kEps)) {
        return Status::fail("insert number is not between neighbours");
    }
    return add(std::move(entry));
}
Status CueList::insertAt(std::size_t index, CueEntry entry) {
    if (index > entries_.size()) return Status::fail("insert index out of range");
    if (auto s = entry.validate(); !s) return s;
    if (find(entry.number)) return Status::fail("cue already exists");
    if (index > 0 && entry.number <= entries_[index - 1].number + kEps)
        return Status::fail("insert number does not fit at index");
    if (index < entries_.size() && entry.number >= entries_[index].number - kEps)
        return Status::fail("insert number does not fit at index");
    checkpoint();
    entries_.insert(entries_.begin() + static_cast<long>(index), std::move(entry));
    return Status::success();
}
Status CueList::erase(double number) {
    auto idx = indexOf(number);
    if (!idx) return Status::fail("no cue " + fmtShort(number));
    checkpoint();
    entries_.erase(entries_.begin() + static_cast<long>(*idx));
    return Status::success();
}
Status CueList::eraseRange(double from, double to) {
    if (from > to) std::swap(from, to);
    std::vector<double> hit;
    for (const auto& e : entries_)
        if (e.number >= from - kEps && e.number <= to + kEps) hit.push_back(e.number);
    if (hit.empty()) return Status::fail("no cues in range");
    checkpoint();
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                  [&](const CueEntry& e) {
                                      return e.number >= from - kEps &&
                                             e.number <= to + kEps;
                                  }),
                   entries_.end());
    return Status::success();
}
Status CueList::clear() {
    if (entries_.empty()) return Status::success();
    checkpoint();
    entries_.clear();
    return Status::success();
}
Status CueList::duplicate(double number, double newNumber) {
    const CueEntry* src = find(number);
    if (!src) return Status::fail("no cue " + fmtShort(number));
    CueEntry copy = *src;
    if (newNumber <= 0) {
        auto sug = suggestAfter(number);
        if (!sug) return Status::fail("no room after cue; renumber first");
        copy.number = *sug;
        if (!copy.name.empty()) copy.name += " copy";
    } else {
        copy.number = newNumber;
    }
    return add(std::move(copy));
}
Status CueList::move(double number, double newNumber) {
    if (!find(number)) return Status::fail("no cue " + fmtShort(number));
    if (!validCueNumber(newNumber)) return Status::fail("invalid new cue number");
    if (!sameNumber(number, newNumber) && find(newNumber))
        return Status::fail("cue " + fmtShort(newNumber) + " already exists");
    if (sameNumber(number, newNumber)) return Status::success();
    checkpoint();
    CueEntry e = *find(number);
    e.number = newNumber;
    entries_.erase(entries_.begin() + static_cast<long>(*indexOf(number)));
    insertSorted(entries_, std::move(e));
    return Status::success();
}
Status CueList::moveBefore(double number, double target) {
    if (!find(number) || !find(target)) return Status::fail("no such cue");
    if (sameNumber(number, target)) return Status::success();
    // Temporarily consider the list without the moving cue for the gap.
    CueList probe = *this;
    probe.clearHistory();
    probe.entries_.erase(probe.entries_.begin() +
                         static_cast<long>(*probe.indexOf(number)));
    auto sug = probe.suggestBefore(target);
    if (!sug) return Status::fail("no room before target; renumber first");
    return move(number, *sug);
}
Status CueList::moveAfter(double number, double target) {
    if (!find(number) || !find(target)) return Status::fail("no such cue");
    if (sameNumber(number, target)) return Status::success();
    CueList probe = *this;
    probe.clearHistory();
    probe.entries_.erase(probe.entries_.begin() +
                         static_cast<long>(*probe.indexOf(number)));
    auto sug = probe.suggestAfter(target);
    if (!sug) return Status::fail("no room after target; renumber first");
    return move(number, *sug);
}

#define PLAY2_CUE_MUT(number, body)                                              \
    do {                                                                         \
        if (!find(number)) return Status::fail("no cue " + fmtShort(number));   \
        checkpoint();                                                            \
        CueEntry* e = findMut(number);                                           \
        body;                                                                    \
        return Status::success();                                                \
    } while (0)

Status CueList::rename(double n, std::string v) { PLAY2_CUE_MUT(n, e->name = std::move(v)); }
Status CueList::setNote(double n, std::string v) { PLAY2_CUE_MUT(n, e->note = std::move(v)); }
Status CueList::setColor(double n, std::string v) { PLAY2_CUE_MUT(n, e->color = std::move(v)); }
Status CueList::setBlock(double n, bool v) { PLAY2_CUE_MUT(n, e->block = v); }
Status CueList::setEnabled(double n, bool v) { PLAY2_CUE_MUT(n, e->enabled = v); }
Status CueList::clearTiming(double n) { PLAY2_CUE_MUT(n, e->timing = TimingPatch{}); }
Status CueList::clearValues(double n) { PLAY2_CUE_MUT(n, e->values.clear()); }
#undef PLAY2_CUE_MUT

Status CueList::setTiming(double number, TimingPatch patch) {
    if (!find(number)) return Status::fail("no cue " + fmtShort(number));
    if (auto s = patch.validate(); !s) return s;
    checkpoint();
    findMut(number)->timing = std::move(patch);
    return Status::success();
}
Status CueList::patchTiming(double number, const TimingPatch& p) {
    if (!find(number)) return Status::fail("no cue " + fmtShort(number));
    if (auto s = p.validate(); !s) return s;
    checkpoint();
    findMut(number)->timing.overlay(p);
    return Status::success();
}
Status CueList::bakeTiming(double number, const TimingDefaults& show) {
    const CueEntry* e = find(number);
    if (!e) return Status::fail("no cue " + fmtShort(number));
    TimingPatch baked =
        TimingPatch::fromTiming(resolveFast(show, defaults, e->timing));
    checkpoint();
    findMut(number)->timing = std::move(baked);
    return Status::success();
}
Status CueList::setValue(double number, ParamId param, pb::ParamValue value) {
    if (!find(number)) return Status::fail("no cue " + fmtShort(number));
    if (!finite(value.value) || value.value < 0 || value.value > 1)
        return Status::fail("value out of range 0..1");
    checkpoint();
    findMut(number)->values[param] = value;
    return Status::success();
}
Status CueList::removeValue(double number, ParamId param) {
    const CueEntry* e = find(number);
    if (!e) return Status::fail("no cue " + fmtShort(number));
    if (!e->values.count(param)) return Status::fail("cue has no such parameter");
    checkpoint();
    findMut(number)->values.erase(param);
    return Status::success();
}
Status CueList::mergeValues(double number, const ValueMap& values) {
    if (!find(number)) return Status::fail("no cue " + fmtShort(number));
    for (const auto& [p, v] : values) {
        (void)p;
        if (!finite(v.value) || v.value < 0 || v.value > 1)
            return Status::fail("value out of range 0..1");
    }
    checkpoint();
    for (const auto& [p, v] : values) findMut(number)->values[p] = v;
    return Status::success();
}
Status CueList::replaceValues(double number, ValueMap values) {
    if (!find(number)) return Status::fail("no cue " + fmtShort(number));
    for (const auto& [p, v] : values) {
        (void)p;
        if (!finite(v.value) || v.value < 0 || v.value > 1)
            return Status::fail("value out of range 0..1");
    }
    checkpoint();
    findMut(number)->values = std::move(values);
    return Status::success();
}

Status CueList::requireCues(const std::vector<double>& nums) const {
    if (nums.empty()) return Status::fail("empty cue selection");
    std::set<double> seen;
    for (double n : nums) {
        if (!find(n)) return Status::fail("no cue " + fmtShort(n));
        for (double s : seen)
            if (sameNumber(s, n)) return Status::fail("duplicate cue in selection");
        seen.insert(n);
    }
    return Status::success();
}
Status CueList::batchErase(const std::vector<double>& nums) {
    if (auto s = requireCues(nums); !s) return s;
    checkpoint();
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                  [&](const CueEntry& e) {
                                      return std::any_of(nums.begin(), nums.end(),
                                                         [&](double n) {
                                                             return sameNumber(n, e.number);
                                                         });
                                  }),
                   entries_.end());
    return Status::success();
}
Status CueList::batchPatchTiming(const std::vector<double>& nums, const TimingPatch& p) {
    if (auto s = requireCues(nums); !s) return s;
    if (auto s = p.validate(); !s) return s;
    checkpoint();
    for (double n : nums) findMut(n)->timing.overlay(p);
    return Status::success();
}
Status CueList::batchClearTiming(const std::vector<double>& nums) {
    if (auto s = requireCues(nums); !s) return s;
    checkpoint();
    for (double n : nums) findMut(n)->timing = TimingPatch{};
    return Status::success();
}
Status CueList::batchBakeTiming(const std::vector<double>& nums,
                                const TimingDefaults& show) {
    if (auto s = requireCues(nums); !s) return s;
    checkpoint();
    for (double n : nums) {
        CueEntry* e = findMut(n);
        e->timing = TimingPatch::fromTiming(
            resolveFast(show, defaults, e->timing));
    }
    return Status::success();
}
Status CueList::batchScaleTiming(const std::vector<double>& nums, double factor,
                                 bool bakeFirst, const TimingDefaults& show) {
    if (auto s = requireCues(nums); !s) return s;
    if (!finite(factor) || factor < 0) return Status::fail("invalid scale factor");
    // Pre-check scaled values stay in range (atomicity).
    for (double n : nums) {
        TimingPatch p = bakeFirst
            ? TimingPatch::fromTiming(resolveFast(show, defaults, find(n)->timing))
            : find(n)->timing;
        auto chk = [&](const std::optional<double>& v) {
            return !v || validSeconds(*v * factor);
        };
        if (!chk(p.delayIn) || !chk(p.fadeIn) || !chk(p.delayOut) || !chk(p.fadeOut))
            return Status::fail("scaled timing out of range");
        for (const auto& [cls, ct] : p.perClass) {
            (void)cls;
            if (!chk(ct.delayIn) || !chk(ct.fadeIn) || !chk(ct.delayOut) ||
                !chk(ct.fadeOut))
                return Status::fail("scaled timing out of range");
        }
    }
    checkpoint();
    auto scale = [&](std::optional<double>& v) { if (v) *v *= factor; };
    for (double n : nums) {
        CueEntry* e = findMut(n);
        if (bakeFirst)
            e->timing = TimingPatch::fromTiming(
                resolveFast(show, defaults, e->timing));
        scale(e->timing.delayIn); scale(e->timing.fadeIn);
        scale(e->timing.delayOut); scale(e->timing.fadeOut);
        for (auto& [cls, ct] : e->timing.perClass) {
            (void)cls;
            scale(ct.delayIn); scale(ct.fadeIn);
            scale(ct.delayOut); scale(ct.fadeOut);
        }
    }
    return Status::success();
}
Status CueList::batchSetBlock(const std::vector<double>& nums, bool block) {
    if (auto s = requireCues(nums); !s) return s;
    checkpoint();
    for (double n : nums) findMut(n)->block = block;
    return Status::success();
}
Status CueList::batchSetEnabled(const std::vector<double>& nums, bool enabled) {
    if (auto s = requireCues(nums); !s) return s;
    checkpoint();
    for (double n : nums) findMut(n)->enabled = enabled;
    return Status::success();
}
Status CueList::batchRename(const std::vector<double>& nums, const std::string& pattern) {
    if (auto s = requireCues(nums); !s) return s;
    checkpoint();
    for (std::size_t i = 0; i < nums.size(); ++i) {
        CueEntry* e = findMut(nums[i]);
        std::string out, old = e->name;
        for (std::size_t k = 0; k < pattern.size();) {
            if (pattern.compare(k, 3, "{n}") == 0) { out += fmtShort(e->number); k += 3; }
            else if (pattern.compare(k, 3, "{i}") == 0) { out += std::to_string(i + 1); k += 3; }
            else if (pattern.compare(k, 6, "{name}") == 0) { out += old; k += 6; }
            else out += pattern[k++];
        }
        e->name = out;
    }
    return Status::success();
}
Status CueList::batchShift(const std::vector<double>& nums, double delta) {
    if (auto s = requireCues(nums); !s) return s;
    if (!finite(delta) || delta == 0) return Status::fail("invalid shift");
    std::set<double> moving;
    for (double n : nums) moving.insert(find(n)->number);
    for (double n : nums) {
        double target = find(n)->number + delta;
        if (!validCueNumber(target)) return Status::fail("shifted cue number out of range");
        const CueEntry* clash = find(target);
        if (clash && !moving.count(clash->number))
            return Status::fail("shift collides with cue " + fmtShort(target));
    }
    checkpoint();
    // Resolve indices first: shifting in place could alias a later target
    // (e.g. [1,2] +1: cue 1 becomes 2 before cue 2 is looked up).
    std::vector<std::size_t> idx;
    for (double n : nums) idx.push_back(*indexOf(n));
    for (std::size_t i : idx) entries_[i].number += delta;
    std::sort(entries_.begin(), entries_.end(),
              [](const CueEntry& a, const CueEntry& b) { return a.number < b.number; });
    return Status::success();
}
std::vector<double> CueList::previewRenumber(double start, double step) const {
    std::vector<double> out;
    for (std::size_t i = 0; i < entries_.size(); ++i)
        out.push_back(start + step * static_cast<double>(i));
    return out;
}
Status CueList::renumber(double start, double step) {
    if (!validCueNumber(start) || !finite(step) || step <= 0)
        return Status::fail("invalid renumber start/step");
    if (!entries_.empty() &&
        !validCueNumber(start + step * static_cast<double>(entries_.size() - 1)))
        return Status::fail("renumber exceeds cue number ceiling");
    checkpoint();
    for (std::size_t i = 0; i < entries_.size(); ++i)
        entries_[i].number = start + step * static_cast<double>(i);
    return Status::success();
}

Status CueList::merge(const CueList& other, double offset, DuplicatePolicy policy) {
    if (!finite(offset)) return Status::fail("invalid merge offset");
    for (const auto& e : other.entries_) {
        double n = e.number + offset;
        if (!validCueNumber(n)) return Status::fail("merged cue number out of range");
        if (policy == DuplicatePolicy::Reject && find(n))
            return Status::fail("merge collides at cue " + fmtShort(n));
    }
    checkpoint();
    for (const auto& e : other.entries_) {
        CueEntry copy = e;
        copy.number += offset;
        if (CueEntry* old = findMut(copy.number)) *old = std::move(copy);
        else insertSorted(entries_, std::move(copy));
    }
    return Status::success();
}
CueList CueList::extractRange(double from, double to, int newId,
                              std::string newName) const {
    if (from > to) std::swap(from, to);
    CueList out(newId, std::move(newName));
    out.tracking = tracking; out.loop = loop; out.defaults = defaults;
    for (const auto& e : entries_)
        if (e.number >= from - kEps && e.number <= to + kEps)
            out.entries_.push_back(e);
    return out;
}
Status CueList::splitAt(double atNumber, int newId, std::string newName,
                        CueList& tailOut) {
    if (!find(atNumber)) return Status::fail("no cue " + fmtShort(atNumber));
    CueList tail = extractRange(atNumber, kMaxCueNumber, newId, std::move(newName));
    checkpoint();
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                  [&](const CueEntry& e) {
                                      return e.number >= atNumber - kEps;
                                  }),
                   entries_.end());
    tailOut = std::move(tail);
    return Status::success();
}
Status CueList::setDefaults(TimingDefaults d) {
    if (auto s = d.validate(); !s) return s;
    checkpoint();
    defaults = std::move(d);
    return Status::success();
}
Status CueList::setTracking(bool t) { checkpoint(); tracking = t; return Status::success(); }
Status CueList::setLoop(bool l) { checkpoint(); loop = l; return Status::success(); }

pb::Sequence CueList::toSequence(const TimingDefaults& show, bool includeDisabled) const {
    pb::Sequence seq;
    seq.id = id; seq.name = name; seq.tracking = tracking; seq.loop = loop;
    for (const auto& e : entries_) {
        if (!e.enabled && !includeDisabled) continue;
        pb::Cue c;
        c.number = e.number; c.name = e.name; c.values = e.values; c.block = e.block;
        c.timing = resolveFast(show, defaults, e.timing);
        seq.cues.push_back(std::move(c));
    }
    return seq;
}
CueList CueList::fromSequence(const pb::Sequence& seq) {
    CueList out(seq.id, seq.name);
    out.tracking = seq.tracking; out.loop = seq.loop;
    for (const auto& c : seq.cues) {
        CueEntry e;
        e.number = c.number; e.name = c.name; e.values = c.values; e.block = c.block;
        e.timing = TimingPatch::fromTiming(c.timing);
        insertSorted(out.entries_, std::move(e));
    }
    return out;
}
Status CueList::applyToEngine(pb::PlaybackEngine& engine, const TimingDefaults& show,
                              bool includeDisabled) const {
    return engine.addSequence(toSequence(show, includeDisabled));
}

std::string CueList::serialize() const {
    std::ostringstream os;
    os << "LUMEN_PLAY2_CUELIST\t1\n";
    os << "list\t" << id << '\t' << esc(name) << '\t' << (tracking ? 1 : 0) << '\t'
       << (loop ? 1 : 0) << '\n';
    os << "defaults\t" << esc(defaults.name) << '\t' << timingEncode(defaults.timing)
       << '\n';
    for (const auto& e : entries_) {
        os << "cue\t" << fmt(e.number) << '\t' << esc(e.name) << '\t' << esc(e.note)
           << '\t' << esc(e.color) << '\t' << (e.block ? 1 : 0) << '\t'
           << (e.enabled ? 1 : 0) << '\t' << timingEncode(e.timing) << '\t';
        bool first = true;
        for (const auto& [p, v] : e.values) {
            if (!first) os << ';';
            first = false;
            os << p << ':' << fmt(v.value) << ':' << className(v.cls);
        }
        os << '\n';
    }
    os << "end\n";
    return os.str();
}
Status CueList::deserialize(const std::string& text) {
    CueList tmp;
    bool sawHeader = false, sawList = false, sawEnd = false;
    for (const std::string& line : split(text, '\n')) {
        if (line.empty()) continue;
        if (sawEnd) return Status::fail("trailing data after end");
        auto f = split(line, '\t');
        if (!sawHeader) {
            if (f.size() != 2 || f[0] != "LUMEN_PLAY2_CUELIST" || f[1] != "1")
                return Status::fail("bad cue list header");
            sawHeader = true;
            continue;
        }
        if (f[0] == "list") {
            long long listId = 0;
            bool tr = false, lp = false;
            if (f.size() != 5 || sawList || !parseInt(f[1], listId) || listId <= 0 ||
                !unesc(f[2], tmp.name) || !parseBool(f[3], tr) || !parseBool(f[4], lp))
                return Status::fail("bad list line");
            tmp.id = static_cast<int>(listId); tmp.tracking = tr; tmp.loop = lp;
            sawList = true;
        } else if (f[0] == "defaults") {
            if (f.size() != 3 || !unesc(f[1], tmp.defaults.name) ||
                !timingDecode(f[2], tmp.defaults.timing))
                return Status::fail("bad defaults line");
        } else if (f[0] == "cue") {
            if (!sawList || f.size() != 9) return Status::fail("bad cue line");
            CueEntry e;
            bool block = false, enabled = false;
            if (!parseDouble(f[1], e.number) || !unesc(f[2], e.name) ||
                !unesc(f[3], e.note) || !unesc(f[4], e.color) ||
                !parseBool(f[5], block) || !parseBool(f[6], enabled) ||
                !timingDecode(f[7], e.timing))
                return Status::fail("bad cue line");
            e.block = block; e.enabled = enabled;
            if (!f[8].empty()) {
                for (const std::string& item : split(f[8], ';')) {
                    auto parts = split(item, ':');
                    long long param = 0;
                    double value = 0;
                    AttrClass cls;
                    if (parts.size() != 3 || !parseInt(parts[0], param) ||
                        !parseDouble(parts[1], value) || !classFromName(parts[2], cls))
                        return Status::fail("bad cue value");
                    e.values[static_cast<ParamId>(param)] = {value, cls};
                }
            }
            if (auto s = e.validate(); !s) return s;
            if (tmp.find(e.number)) return Status::fail("duplicate cue in file");
            insertSorted(tmp.entries_, std::move(e));
        } else if (f[0] == "end") {
            if (f.size() != 1 || !sawList) return Status::fail("bad end line");
            sawEnd = true;
        } else {
            return Status::fail("unknown line: " + f[0]);
        }
    }
    if (!sawHeader || !sawList || !sawEnd) return Status::fail("truncated cue list");
    checkpoint();
    id = tmp.id; name = tmp.name; tracking = tmp.tracking; loop = tmp.loop;
    defaults = tmp.defaults; entries_ = std::move(tmp.entries_);
    return Status::success();
}

// ---------------------------------------------------------- executor defaults
Status ExecutorDefaults::validate() const {
    if (priority < -100 || priority > 100) return Status::fail("priority out of range");
    if (!validSeconds(releaseFade)) return Status::fail("invalid releaseFade");
    if (defaultFade && !validSeconds(*defaultFade))
        return Status::fail("invalid defaultFade");
    return Status::success();
}
ExecutorConfig ExecutorDefaults::makeConfig(ExecId id, int sequenceId,
                                            std::string cfgName) const {
    ExecutorConfig c;
    c.id = id; c.sequenceId = sequenceId; c.name = std::move(cfgName);
    applyTo(c);
    return c;
}
void ExecutorDefaults::applyTo(ExecutorConfig& c) const {
    c.priority = priority; c.faderMode = faderMode; c.buttonMode = buttonMode;
    c.releaseMode = releaseMode; c.releaseFade = releaseFade;
    c.autoStart = autoStart; c.autoStop = autoStop; c.pickup = pickup;
    c.defaultFade = defaultFade ? *defaultFade : -1.0;
}
ExecutorDefaults ExecutorDefaults::theatrical() {
    ExecutorDefaults d;
    d.releaseMode = pb::ReleaseMode::CueTiming;
    d.pickup = pb::PickupMode::Pickup;
    d.autoStop = false;
    return d;
}
ExecutorDefaults ExecutorDefaults::busking() {
    ExecutorDefaults d;
    d.buttonMode = pb::ButtonMode::Flash;
    d.releaseFade = 0.3;
    return d;
}

std::string ExecutorSlot::displayLabel() const {
    if (!label.empty()) return label;
    return exec ? exec->name : std::string{};
}
std::size_t ExecutorPage::occupied() const {
    std::size_t n = 0;
    for (const auto& [slot, s] : slots) { (void)slot; if (!s.empty()) ++n; }
    return n;
}

namespace {
ExecutorPage makeTemplate(int number, const std::string& name, const std::string& color,
                          const std::vector<std::pair<std::string, pb::ButtonMode>>& slots,
                          pb::FaderMode fader = pb::FaderMode::Master) {
    ExecutorPage p;
    p.number = number; p.name = name; p.color = color;
    int slot = 1;
    for (const auto& [label, button] : slots) {
        ExecutorSlot s;
        ExecutorConfig c;
        c.id = {number, slot}; c.name = label; c.sequenceId = 0;
        c.buttonMode = button; c.faderMode = fader;
        s.exec = c; s.label = label;
        p.slots[slot++] = std::move(s);
    }
    return p;
}
}  // namespace

ExecutorPage theatricalPageTemplate(int number) {
    auto p = makeTemplate(number, "Theatrical", "indigo",
                          {{"Main", pb::ButtonMode::Go},
                           {"House", pb::ButtonMode::Toggle},
                           {"Working", pb::ButtonMode::Toggle},
                           {"Curtain", pb::ButtonMode::Go},
                           {"Interval", pb::ButtonMode::Go}});
    for (auto& [slot, s] : p.slots) {
        (void)slot;
        s.exec->releaseMode = pb::ReleaseMode::CueTiming;
        s.exec->pickup = pb::PickupMode::Pickup;
        s.exec->autoStop = false;
    }
    p.slots[1].exec->killProtect = true;  // main stack survives kill-others
    return p;
}
ExecutorPage concertPageTemplate(int number) {
    auto p = makeTemplate(number, "Concert", "cyan",
                          {{"Main", pb::ButtonMode::Go},
                           {"Front", pb::ButtonMode::Toggle},
                           {"Back", pb::ButtonMode::Toggle},
                           {"Movers", pb::ButtonMode::Toggle},
                           {"Strobe", pb::ButtonMode::Flash},
                           {"Blinders", pb::ButtonMode::Flash},
                           {"Haze", pb::ButtonMode::Toggle},
                           {"Chase", pb::ButtonMode::Tap}});
    p.slots[5].exec->priority = pb::kPriorityHigh;
    p.slots[6].exec->priority = pb::kPriorityHigh;
    return p;
}
ExecutorPage buskingPageTemplate(int number) {
    auto p = makeTemplate(number, "Busking", "amber",
                          {{"Colour A", pb::ButtonMode::Flash},
                           {"Colour B", pb::ButtonMode::Flash},
                           {"Positions", pb::ButtonMode::Toggle},
                           {"Movement", pb::ButtonMode::Toggle},
                           {"Beam FX", pb::ButtonMode::Flash},
                           {"Swap Solo", pb::ButtonMode::Swap},
                           {"Temp Hit", pb::ButtonMode::Temp},
                           {"Speed", pb::ButtonMode::Tap}});
    p.slots[6].exec->priority = pb::kPrioritySwap;
    p.slots[8].exec->faderMode = pb::FaderMode::Speed;
    for (auto& [slot, s] : p.slots) { (void)slot; s.exec->releaseFade = 0.3; }
    return p;
}

// ----------------------------------------------------------------- page bank
PageBank::PageBank(int maxSlotsPerPage, int maxPages)
    : maxSlots_(std::clamp(maxSlotsPerPage, 1, 999)),
      maxPages_(std::clamp(maxPages, 1, 9999)) {
    pages_[1] = ExecutorPage{1, "Page 1", "", {}};
}
PageBank::Snapshot PageBank::snapshot() const {
    return {pages_, maxSlots_, maxPages_, defaults};
}
void PageBank::restore(const Snapshot& s) {
    pages_ = s.pages; maxSlots_ = s.maxSlots; maxPages_ = s.maxPages;
    defaults = s.defaults;
    if (!pages_.count(current_))
        current_ = pages_.empty() ? 1 : pages_.begin()->first;
}
void PageBank::checkpoint() {
    if (txnDepth_ > 0 && txnCheckpointed_) return;
    undo_.push_back(snapshot());
    if (undo_.size() > kMaxUndoDepth) undo_.erase(undo_.begin());
    redo_.clear();
    if (txnDepth_ > 0) txnCheckpointed_ = true;
}
void PageBank::beginTransaction() { ++txnDepth_; }
void PageBank::endTransaction() {
    if (txnDepth_ > 0 && --txnDepth_ == 0) txnCheckpointed_ = false;
}
Status PageBank::undo() {
    if (txnDepth_ > 0) return Status::fail("undo inside a transaction");
    if (undo_.empty()) return Status::fail("nothing to undo");
    redo_.push_back(snapshot());
    restore(undo_.back());
    undo_.pop_back();
    return Status::success();
}
Status PageBank::redo() {
    if (txnDepth_ > 0) return Status::fail("redo inside a transaction");
    if (redo_.empty()) return Status::fail("nothing to redo");
    undo_.push_back(snapshot());
    restore(redo_.back());
    redo_.pop_back();
    return Status::success();
}
void PageBank::clearHistory() { undo_.clear(); redo_.clear(); }

std::vector<ExecutorPage> PageBank::pages() const {
    std::vector<ExecutorPage> out;
    for (const auto& [n, p] : pages_) { (void)n; out.push_back(p); }
    return out;
}
const ExecutorPage* PageBank::page(int number) const {
    auto it = pages_.find(number);
    return it == pages_.end() ? nullptr : &it->second;
}
const ExecutorSlot* PageBank::slot(ExecId id) const {
    const ExecutorPage* p = page(id.page);
    if (!p) return nullptr;
    auto it = p->slots.find(id.slot);
    return it == p->slots.end() ? nullptr : &it->second;
}
std::vector<ExecId> PageBank::occupiedSlots(int pageNumber) const {
    std::vector<ExecId> out;
    if (const ExecutorPage* p = page(pageNumber))
        for (const auto& [slot, s] : p->slots)
            if (!s.empty()) out.push_back({pageNumber, slot});
    return out;
}
std::vector<ExecId> PageBank::emptySlots(int pageNumber) const {
    std::vector<ExecId> out;
    if (!page(pageNumber)) return out;
    for (int slot = 1; slot <= maxSlots_; ++slot) {
        const ExecutorSlot* s = this->slot({pageNumber, slot});
        if (!s || s->empty()) out.push_back({pageNumber, slot});
    }
    return out;
}
std::vector<ExecId> PageBank::findBySequence(int sequenceId) const {
    std::vector<ExecId> out;
    for (const auto& [pn, p] : pages_)
        for (const auto& [slot, s] : p.slots)
            if (s.exec && s.exec->sequenceId == sequenceId) out.push_back({pn, slot});
    return out;
}
std::vector<ExecId> PageBank::findByName(const std::string& contains) const {
    std::vector<ExecId> out;
    std::string needle = lower(contains);
    for (const auto& [pn, p] : pages_)
        for (const auto& [slot, s] : p.slots)
            if (!s.empty() && lower(s.displayLabel()).find(needle) != std::string::npos)
                out.push_back({pn, slot});
    return out;
}
std::vector<ExecId> PageBank::fixedExecutors() const {
    std::vector<ExecId> out;
    for (const auto& [pn, p] : pages_)
        for (const auto& [slot, s] : p.slots)
            if (s.exec && s.exec->fixed) out.push_back({pn, slot});
    return out;
}
std::vector<std::string> PageBank::validate() const {
    std::vector<std::string> w;
    if (auto s = defaults.validate(); !s) w.push_back("defaults: " + s.error);
    std::map<int, ExecId> fixedBySlot;
    for (const auto& [pn, p] : pages_) {
        if (p.name.empty())
            w.push_back("page " + std::to_string(pn) + ": empty name");
        for (const auto& [slot, s] : p.slots) {
            std::string at = "page " + std::to_string(pn) + " slot " +
                             std::to_string(slot) + ": ";
            if (slot < 1 || slot > maxSlots_) w.push_back(at + "slot out of range");
            if (!s.exec) continue;
            if (auto st = checkConfig(*s.exec); !st) w.push_back(at + st.error);
            if (s.exec->sequenceId == 0 &&
                s.exec->faderMode != pb::FaderMode::GrandMaster &&
                s.exec->faderMode != pb::FaderMode::Inhibit)
                w.push_back(at + "no sequence assigned");
            if (s.exec->fixed) {
                auto [it, inserted] = fixedBySlot.emplace(slot, ExecId{pn, slot});
                if (!inserted)
                    w.push_back(at + "fixed slot also fixed on page " +
                                std::to_string(it->second.page));
                else {
                    // A fixed executor shadows the same slot on other pages.
                    for (const auto& [pn2, p2] : pages_) {
                        if (pn2 == pn) continue;
                        auto it2 = p2.slots.find(slot);
                        if (it2 != p2.slots.end() && !it2->second.empty() &&
                            !it2->second.exec->fixed)
                            w.push_back(at + "fixed executor shadows occupied slot on page " +
                                        std::to_string(pn2));
                    }
                }
            }
        }
    }
    return w;
}
std::string PageBank::describe() const {
    std::ostringstream os;
    os << "Page bank: " << pages_.size() << " pages x " << maxSlots_
       << " slots, current page " << current_;
    for (const auto& [pn, p] : pages_) {
        os << "\n  Page " << pn << " \"" << p.name << "\" (" << p.occupied()
           << " occupied)";
        for (const auto& [slot, s] : p.slots) {
            if (s.empty() && s.label.empty()) continue;
            os << "\n    " << slot << " \"" << s.displayLabel() << "\"";
            if (s.exec)
                os << " seq=" << s.exec->sequenceId
                   << " prio=" << s.exec->priority
                   << " fader=" << pb::toString(s.exec->faderMode)
                   << " button=" << pb::toString(s.exec->buttonMode)
                   << (s.exec->fixed ? " fixed" : "")
                   << (s.exec->killProtect ? " protected" : "");
            if (s.locked) os << " locked";
        }
    }
    return os.str();
}

Status PageBank::checkSlotId(ExecId id) const {
    if (!pages_.count(id.page))
        return Status::fail("no page " + std::to_string(id.page));
    if (id.slot < 1 || id.slot > maxSlots_)
        return Status::fail("slot out of range 1.." + std::to_string(maxSlots_));
    return Status::success();
}
Status PageBank::checkEditable(ExecId id) const {
    if (auto s = checkSlotId(id); !s) return s;
    const ExecutorSlot* s = slot(id);
    if (s && s->locked) return Status::fail("slot is locked");
    return Status::success();
}
ExecutorSlot& PageBank::slotRef(ExecId id) { return pages_[id.page].slots[id.slot]; }

Status PageBank::addPage(int number, std::string name, std::string color) {
    if (number < 1 || number > maxPages_)
        return Status::fail("page number out of range 1.." + std::to_string(maxPages_));
    if (pages_.count(number)) return Status::fail("page already exists");
    checkpoint();
    ExecutorPage p;
    p.number = number;
    p.name = name.empty() ? "Page " + std::to_string(number) : std::move(name);
    p.color = std::move(color);
    pages_[number] = std::move(p);
    return Status::success();
}
Status PageBank::renamePage(int number, std::string name) {
    if (!pages_.count(number)) return Status::fail("no such page");
    checkpoint();
    pages_[number].name = std::move(name);
    return Status::success();
}
Status PageBank::setPageColor(int number, std::string color) {
    if (!pages_.count(number)) return Status::fail("no such page");
    checkpoint();
    pages_[number].color = std::move(color);
    return Status::success();
}
Status PageBank::removePage(int number, bool force) {
    auto it = pages_.find(number);
    if (it == pages_.end()) return Status::fail("no such page");
    if (pages_.size() == 1) return Status::fail("cannot remove the last page");
    if (!force && it->second.occupied() > 0)
        return Status::fail("page is not empty (use force)");
    for (const auto& [slot, s] : it->second.slots) {
        (void)slot;
        if (s.locked && !s.empty()) return Status::fail("page has a locked executor");
    }
    checkpoint();
    pages_.erase(it);
    if (current_ == number) current_ = pages_.begin()->first;
    return Status::success();
}
Status PageBank::duplicatePage(int from, int to, bool overwrite) {
    if (!pages_.count(from)) return Status::fail("no such page");
    if (to < 1 || to > maxPages_) return Status::fail("page number out of range");
    if (from == to) return Status::fail("cannot duplicate a page onto itself");
    if (pages_.count(to) && !overwrite) return Status::fail("target page exists");
    if (pages_.count(to))
        for (const auto& [slot, s] : pages_[to].slots) {
            (void)slot;
            if (s.locked && !s.empty())
                return Status::fail("target page has a locked executor");
        }
    checkpoint();
    ExecutorPage copy = pages_[from];
    copy.number = to;
    for (auto& [slot, s] : copy.slots)
        if (s.exec) s.exec->id = {to, slot};
    pages_[to] = std::move(copy);
    return Status::success();
}
Status PageBank::movePage(int from, int to) {
    if (!pages_.count(from)) return Status::fail("no such page");
    if (to < 1 || to > maxPages_) return Status::fail("page number out of range");
    if (pages_.count(to)) return Status::fail("target page exists");
    checkpoint();
    ExecutorPage p = pages_[from];
    pages_.erase(from);
    p.number = to;
    for (auto& [slot, s] : p.slots)
        if (s.exec) s.exec->id = {to, slot};
    pages_[to] = std::move(p);
    if (current_ == from) current_ = to;
    return Status::success();
}
Status PageBank::swapPages(int a, int b) {
    if (!pages_.count(a) || !pages_.count(b)) return Status::fail("no such page");
    if (a == b) return Status::success();
    checkpoint();
    ExecutorPage pa = pages_[a], pbb = pages_[b];
    pa.number = b; pbb.number = a;
    for (auto& [slot, s] : pa.slots) if (s.exec) s.exec->id = {b, slot};
    for (auto& [slot, s] : pbb.slots) if (s.exec) s.exec->id = {a, slot};
    pages_[a] = std::move(pbb);
    pages_[b] = std::move(pa);
    if (current_ == a) current_ = b;
    else if (current_ == b) current_ = a;
    return Status::success();
}
Status PageBank::clearPage(int number) {
    if (!pages_.count(number)) return Status::fail("no such page");
    for (const auto& [slot, s] : pages_[number].slots) {
        (void)slot;
        if (s.locked && !s.empty()) return Status::fail("page has a locked executor");
    }
    checkpoint();
    for (auto& [slot, s] : pages_[number].slots) {
        (void)slot;
        if (!s.locked) s.exec.reset();
    }
    return Status::success();
}
Status PageBank::applyTemplate(const ExecutorPage& tmpl, bool overwrite) {
    if (tmpl.number < 1 || tmpl.number > maxPages_)
        return Status::fail("template page number out of range");
    for (const auto& [slot, s] : tmpl.slots) {
        if (slot < 1 || slot > maxSlots_) return Status::fail("template slot out of range");
        if (s.exec) if (auto st = checkConfig(*s.exec); !st) return st;
    }
    if (pages_.count(tmpl.number) && pages_[tmpl.number].occupied() > 0 && !overwrite)
        return Status::fail("page is not empty (use overwrite)");
    if (pages_.count(tmpl.number))
        for (const auto& [slot, s] : pages_[tmpl.number].slots) {
            (void)slot;
            if (s.locked && !s.empty()) return Status::fail("page has a locked executor");
        }
    checkpoint();
    ExecutorPage copy = tmpl;
    for (auto& [slot, s] : copy.slots)
        if (s.exec) s.exec->id = {copy.number, slot};
    pages_[copy.number] = std::move(copy);
    return Status::success();
}
Status PageBank::setCurrentPage(int number) {
    if (!pages_.count(number)) return Status::fail("no such page");
    current_ = number;
    return Status::success();
}
Status PageBank::nextPage(bool wrap) {
    auto it = pages_.upper_bound(current_);
    if (it == pages_.end()) {
        if (!wrap) return Status::fail("already on last page");
        it = pages_.begin();
    }
    current_ = it->first;
    return Status::success();
}
Status PageBank::prevPage(bool wrap) {
    auto it = pages_.lower_bound(current_);
    if (it == pages_.begin()) {
        if (!wrap) return Status::fail("already on first page");
        it = pages_.end();
    }
    --it;
    current_ = it->first;
    return Status::success();
}

Status PageBank::assign(ExecId id, ExecutorConfig cfg, bool overwrite) {
    if (auto s = checkEditable(id); !s) return s;
    if (auto s = checkConfig(cfg); !s) return s;
    const ExecutorSlot* cur = slot(id);
    if (cur && !cur->empty() && !overwrite) return Status::fail("slot occupied");
    checkpoint();
    cfg.id = id;
    slotRef(id).exec = std::move(cfg);
    return Status::success();
}
Status PageBank::assignSequence(ExecId id, int sequenceId, std::string name,
                                bool overwrite) {
    if (auto s = defaults.validate(); !s) return s;
    return assign(id, defaults.makeConfig(id, sequenceId, std::move(name)), overwrite);
}
Status PageBank::unassign(ExecId id) {
    if (auto s = checkEditable(id); !s) return s;
    const ExecutorSlot* cur = slot(id);
    if (!cur || cur->empty()) return Status::fail("slot is empty");
    checkpoint();
    slotRef(id).exec.reset();
    return Status::success();
}
Status PageBank::setSlotLabel(ExecId id, std::string label) {
    if (auto s = checkSlotId(id); !s) return s;
    checkpoint();
    slotRef(id).label = std::move(label);
    return Status::success();
}
Status PageBank::setSlotColor(ExecId id, std::string color) {
    if (auto s = checkSlotId(id); !s) return s;
    checkpoint();
    slotRef(id).color = std::move(color);
    return Status::success();
}
Status PageBank::setSlotLocked(ExecId id, bool locked) {
    if (auto s = checkSlotId(id); !s) return s;
    checkpoint();
    slotRef(id).locked = locked;
    return Status::success();
}
Status PageBank::updateConfig(ExecId id, ExecutorConfig cfg) {
    if (auto s = checkEditable(id); !s) return s;
    if (auto s = checkConfig(cfg); !s) return s;
    const ExecutorSlot* cur = slot(id);
    if (!cur || cur->empty()) return Status::fail("slot is empty");
    checkpoint();
    cfg.id = id;
    slotRef(id).exec = std::move(cfg);
    return Status::success();
}
Status PageBank::moveExecutor(ExecId from, ExecId to, bool overwrite) {
    if (auto s = checkEditable(from); !s) return s;
    if (auto s = checkEditable(to); !s) return s;
    if (from == to) return Status::success();
    const ExecutorSlot* src = slot(from);
    if (!src || src->empty()) return Status::fail("source slot is empty");
    const ExecutorSlot* dst = slot(to);
    if (dst && !dst->empty() && !overwrite) return Status::fail("target slot occupied");
    checkpoint();
    ExecutorSlot moved = slotRef(from);
    slotRef(from) = ExecutorSlot{};  // label/colour travel with the executor
    moved.exec->id = to;
    slotRef(to) = std::move(moved);
    return Status::success();
}
Status PageBank::swapExecutors(ExecId a, ExecId b) {
    if (auto s = checkEditable(a); !s) return s;
    if (auto s = checkEditable(b); !s) return s;
    if (a == b) return Status::success();
    checkpoint();
    ExecutorSlot sa = slot(a) ? *slot(a) : ExecutorSlot{};
    ExecutorSlot sb = slot(b) ? *slot(b) : ExecutorSlot{};
    if (sa.exec) sa.exec->id = b;
    if (sb.exec) sb.exec->id = a;
    slotRef(a) = std::move(sb);
    slotRef(b) = std::move(sa);
    return Status::success();
}
Status PageBank::copyExecutor(ExecId from, ExecId to, bool overwrite) {
    if (auto s = checkSlotId(from); !s) return s;
    if (auto s = checkEditable(to); !s) return s;
    if (from == to) return Status::success();
    const ExecutorSlot* src = slot(from);
    if (!src || src->empty()) return Status::fail("source slot is empty");
    const ExecutorSlot* dst = slot(to);
    if (dst && !dst->empty() && !overwrite) return Status::fail("target slot occupied");
    checkpoint();
    ExecutorSlot copy = *src;
    copy.locked = false;  // a copy is never born locked
    copy.exec->id = to;
    slotRef(to) = std::move(copy);
    return Status::success();
}

Status PageBank::requireOccupied(const std::vector<ExecId>& ids) const {
    if (ids.empty()) return Status::fail("empty executor selection");
    std::set<ExecId> seen;
    for (ExecId id : ids) {
        if (auto s = checkEditable(id); !s) return s;
        const ExecutorSlot* cur = slot(id);
        if (!cur || cur->empty()) return Status::fail("slot is empty");
        if (!seen.insert(id).second) return Status::fail("duplicate slot in selection");
    }
    return Status::success();
}
Status PageBank::batchAssignSequence(int pageNumber, int firstSlot, int count,
                                     int sequenceId, const std::string& baseName,
                                     bool overwrite) {
    if (count <= 0) return Status::fail("count must be > 0");
    if (auto s = defaults.validate(); !s) return s;
    for (int i = 0; i < count; ++i) {
        ExecId id{pageNumber, firstSlot + i};
        if (auto s = checkEditable(id); !s) return s;
        const ExecutorSlot* cur = slot(id);
        if (cur && !cur->empty() && !overwrite) return Status::fail("slot occupied");
    }
    checkpoint();
    for (int i = 0; i < count; ++i) {
        ExecId id{pageNumber, firstSlot + i};
        slotRef(id).exec = defaults.makeConfig(
            id, sequenceId, baseName + " " + std::to_string(i + 1));
    }
    return Status::success();
}
Status PageBank::batchClear(const std::vector<ExecId>& ids) {
    if (auto s = requireOccupied(ids); !s) return s;
    checkpoint();
    for (ExecId id : ids) slotRef(id).exec.reset();
    return Status::success();
}
Status PageBank::batchSetPriority(const std::vector<ExecId>& ids, int priority) {
    if (priority < -100 || priority > 100) return Status::fail("priority out of range");
    if (auto s = requireOccupied(ids); !s) return s;
    checkpoint();
    for (ExecId id : ids) slotRef(id).exec->priority = priority;
    return Status::success();
}
Status PageBank::batchSetFaderMode(const std::vector<ExecId>& ids, pb::FaderMode m) {
    if (auto s = requireOccupied(ids); !s) return s;
    checkpoint();
    for (ExecId id : ids) slotRef(id).exec->faderMode = m;
    return Status::success();
}
Status PageBank::batchSetButtonMode(const std::vector<ExecId>& ids, pb::ButtonMode m) {
    if (auto s = requireOccupied(ids); !s) return s;
    checkpoint();
    for (ExecId id : ids) slotRef(id).exec->buttonMode = m;
    return Status::success();
}
Status PageBank::batchSetFixed(const std::vector<ExecId>& ids, bool fixed) {
    if (auto s = requireOccupied(ids); !s) return s;
    checkpoint();
    for (ExecId id : ids) slotRef(id).exec->fixed = fixed;
    return Status::success();
}
Status PageBank::setDefaults(ExecutorDefaults d) {
    if (auto s = d.validate(); !s) return s;
    checkpoint();
    defaults = d;
    return Status::success();
}

Status PageBank::applyToEngine(pb::PlaybackEngine& engine) const {
    for (const auto& [pn, p] : pages_) {
        (void)pn;
        for (const auto& [slot, s] : p.slots) {
            (void)slot;
            if (s.exec) if (auto st = checkConfig(*s.exec); !st) return st;
        }
    }
    for (const auto& [pn, p] : pages_)
        if (auto s = engine.addPage({pn, p.name}); !s) return s;
    for (const auto& [pn, p] : pages_)
        for (const auto& [slot, s] : p.slots)
            if (s.exec) {
                ExecutorConfig cfg = *s.exec;
                cfg.id = {pn, slot};
                if (auto st = engine.assign(cfg); !st) return st;
            }
    return Status::success();
}
Status PageBank::loadFromEngine(const pb::PlaybackEngine& engine, double now) {
    auto enginePages = engine.pages();
    auto views = engine.views(now);
    for (const auto& v : views) {
        if (v.config.id.slot > maxSlots_ || v.config.id.page > maxPages_)
            return Status::fail("engine layout exceeds bank limits");
    }
    checkpoint();
    pages_.clear();
    for (const auto& p : enginePages) {
        ExecutorPage page;
        page.number = p.number; page.name = p.name;
        pages_[p.number] = std::move(page);
    }
    if (pages_.empty()) pages_[1] = ExecutorPage{1, "Page 1", "", {}};
    for (const auto& v : views) {
        ExecutorSlot s;
        s.exec = v.config;
        s.label = v.config.name;
        pages_[v.config.id.page].slots[v.config.id.slot] = std::move(s);
    }
    current_ = engine.currentPage();
    if (!pages_.count(current_)) current_ = pages_.begin()->first;
    return Status::success();
}

namespace {
std::string chaseEncode(const std::optional<pb::ChaseConfig>& ch) {
    if (!ch) return "-";
    return std::string(ch->enabled ? "1" : "0") + "," + fmt(ch->bpm) + "," +
           fmt(ch->beatDivision) + "," + fmt(ch->fadeRatio) + "," +
           curveEncode(ch->curve) + "," +
           std::to_string(static_cast<int>(ch->direction)) + "," +
           std::to_string(ch->seed) + "," + (ch->oneShot ? "1" : "0") + "," +
           (ch->startOnGo ? "1" : "0");
}
bool chaseDecode(const std::string& s, std::optional<pb::ChaseConfig>& ch) {
    if (s == "-") { ch.reset(); return true; }
    auto parts = split(s, ',');
    // enabled,bpm,division,ratio, curve(5 fields), direction,seed,oneShot,startOnGo
    if (parts.size() != 13) return false;
    pb::ChaseConfig c;
    long long dir = 0, seed = 0;
    std::string curveStr;
    for (int i = 4; i < 9; ++i) { if (i > 4) curveStr += ','; curveStr += parts[i]; }
    if (!parseBool(parts[0], c.enabled) || !parseDouble(parts[1], c.bpm) ||
        !parseDouble(parts[2], c.beatDivision) || !parseDouble(parts[3], c.fadeRatio) ||
        !curveDecode(curveStr, c.curve) || !parseInt(parts[9], dir) || dir < 0 || dir > 3 ||
        !parseInt(parts[10], seed) || seed < 0 ||
        !parseBool(parts[11], c.oneShot) || !parseBool(parts[12], c.startOnGo))
        return false;
    c.direction = static_cast<pb::ChaseDirection>(dir);
    c.seed = static_cast<std::uint32_t>(seed);
    ch = c;
    return true;
}
std::string defaultsEncode(const ExecutorDefaults& d) {
    return std::to_string(d.priority) + "," +
           std::to_string(static_cast<int>(d.faderMode)) + "," +
           std::to_string(static_cast<int>(d.buttonMode)) + "," +
           std::to_string(static_cast<int>(d.releaseMode)) + "," +
           fmt(d.releaseFade) + "," + (d.autoStart ? "1" : "0") + "," +
           (d.autoStop ? "1" : "0") + "," +
           std::to_string(static_cast<int>(d.pickup)) + "," +
           (d.defaultFade ? fmt(*d.defaultFade) : std::string("-"));
}
bool defaultsDecode(const std::string& s, ExecutorDefaults& d) {
    auto p = split(s, ',');
    if (p.size() != 9) return false;
    long long prio = 0, fader = 0, button = 0, release = 0, pickup = 0;
    if (!parseInt(p[0], prio) || !parseInt(p[1], fader) || fader < 0 || fader > 6 ||
        !parseInt(p[2], button) || button < 0 || button > 9 ||
        !parseInt(p[3], release) || release < 0 || release > 3 ||
        !parseDouble(p[4], d.releaseFade) || !parseBool(p[5], d.autoStart) ||
        !parseBool(p[6], d.autoStop) || !parseInt(p[7], pickup) || pickup < 0 ||
        pickup > 2)
        return false;
    d.priority = static_cast<int>(prio);
    d.faderMode = static_cast<pb::FaderMode>(fader);
    d.buttonMode = static_cast<pb::ButtonMode>(button);
    d.releaseMode = static_cast<pb::ReleaseMode>(release);
    d.pickup = static_cast<pb::PickupMode>(pickup);
    if (p[8] == "-") d.defaultFade.reset();
    else {
        double v = 0;
        if (!parseDouble(p[8], v)) return false;
        d.defaultFade = v;
    }
    return static_cast<bool>(d.validate());
}
}  // namespace

std::string PageBank::serialize() const {
    std::ostringstream os;
    os << "LUMEN_PLAY2_PAGEBANK\t1\n";
    os << "bank\t" << maxSlots_ << '\t' << maxPages_ << '\t' << current_ << '\t'
       << defaultsEncode(defaults) << '\n';
    for (const auto& [pn, p] : pages_) {
        os << "page\t" << pn << '\t' << esc(p.name) << '\t' << esc(p.color) << '\n';
        for (const auto& [slot, s] : p.slots) {
            if (s.empty() && s.label.empty() && s.color.empty() && !s.locked) continue;
            os << "slot\t" << pn << '\t' << slot << '\t' << esc(s.label) << '\t'
               << esc(s.color) << '\t' << (s.locked ? 1 : 0) << '\t';
            if (!s.exec) {
                os << "-\n";
                continue;
            }
            const ExecutorConfig& c = *s.exec;
            os << esc(c.name) << '\t' << c.sequenceId << '\t' << c.priority << '\t'
               << static_cast<int>(c.faderMode) << '\t'
               << static_cast<int>(c.buttonMode) << '\t'
               << static_cast<int>(c.releaseMode) << '\t' << fmt(c.releaseFade)
               << '\t' << (c.autoStart ? 1 : 0) << '\t' << (c.autoStop ? 1 : 0)
               << '\t' << (c.fixed ? 1 : 0) << '\t' << (c.killProtect ? 1 : 0)
               << '\t' << c.exclusiveGroup << '\t' << (c.restartOnGoAtEnd ? 1 : 0)
               << '\t' << static_cast<int>(c.pickup) << '\t' << fmt(c.defaultFade)
               << '\t' << chaseEncode(c.chase) << '\n';
        }
    }
    os << "end\n";
    return os.str();
}
Status PageBank::deserialize(const std::string& text) {
    PageBank tmp;
    tmp.pages_.clear();
    bool sawHeader = false, sawBank = false, sawEnd = false;
    for (const std::string& line : split(text, '\n')) {
        if (line.empty()) continue;
        if (sawEnd) return Status::fail("trailing data after end");
        auto f = split(line, '\t');
        if (!sawHeader) {
            if (f.size() != 2 || f[0] != "LUMEN_PLAY2_PAGEBANK" || f[1] != "1")
                return Status::fail("bad page bank header");
            sawHeader = true;
            continue;
        }
        if (f[0] == "bank") {
            long long slots = 0, pages = 0, current = 0;
            if (f.size() != 5 || sawBank || !parseInt(f[1], slots) ||
                !parseInt(f[2], pages) || !parseInt(f[3], current) || slots < 1 ||
                slots > 999 || pages < 1 || pages > 9999 ||
                !defaultsDecode(f[4], tmp.defaults))
                return Status::fail("bad bank line");
            tmp.maxSlots_ = static_cast<int>(slots);
            tmp.maxPages_ = static_cast<int>(pages);
            tmp.current_ = static_cast<int>(current);
            sawBank = true;
        } else if (f[0] == "page") {
            long long pn = 0;
            ExecutorPage p;
            if (!sawBank || f.size() != 4 || !parseInt(f[1], pn) || pn < 1 ||
                pn > tmp.maxPages_ || tmp.pages_.count(static_cast<int>(pn)) ||
                !unesc(f[2], p.name) || !unesc(f[3], p.color))
                return Status::fail("bad page line");
            p.number = static_cast<int>(pn);
            tmp.pages_[p.number] = std::move(p);
        } else if (f[0] == "slot") {
            long long pn = 0, slot = 0;
            ExecutorSlot s;
            bool locked = false;
            if (!sawBank || f.size() < 7 || !parseInt(f[1], pn) ||
                !parseInt(f[2], slot) || !tmp.pages_.count(static_cast<int>(pn)) ||
                slot < 1 || slot > tmp.maxSlots_ || !unesc(f[3], s.label) ||
                !unesc(f[4], s.color) || !parseBool(f[5], locked))
                return Status::fail("bad slot line");
            s.locked = locked;
            if (f[6] == "-") {
                if (f.size() != 7) return Status::fail("bad empty slot line");
            } else {
                if (f.size() != 22) return Status::fail("bad slot config line");
                ExecutorConfig c;
                long long seq = 0, prio = 0, fader = 0, button = 0, release = 0,
                          group = 0, pickup = 0;
                if (!unesc(f[6], c.name) || !parseInt(f[7], seq) ||
                    !parseInt(f[8], prio) || !parseInt(f[9], fader) || fader < 0 ||
                    fader > 6 || !parseInt(f[10], button) || button < 0 || button > 9 ||
                    !parseInt(f[11], release) || release < 0 || release > 3 ||
                    !parseDouble(f[12], c.releaseFade) ||
                    !parseBool(f[13], c.autoStart) || !parseBool(f[14], c.autoStop) ||
                    !parseBool(f[15], c.fixed) || !parseBool(f[16], c.killProtect) ||
                    !parseInt(f[17], group) || !parseBool(f[18], c.restartOnGoAtEnd) ||
                    !parseInt(f[19], pickup) || pickup < 0 || pickup > 2 ||
                    !parseDouble(f[20], c.defaultFade) ||
                    !chaseDecode(f[21], c.chase))
                    return Status::fail("bad slot config line");
                c.id = {static_cast<int>(pn), static_cast<int>(slot)};
                c.sequenceId = static_cast<int>(seq);
                c.priority = static_cast<int>(prio);
                c.faderMode = static_cast<pb::FaderMode>(fader);
                c.buttonMode = static_cast<pb::ButtonMode>(button);
                c.releaseMode = static_cast<pb::ReleaseMode>(release);
                c.exclusiveGroup = static_cast<int>(group);
                c.pickup = static_cast<pb::PickupMode>(pickup);
                if (auto st = checkConfig(c); !st) return st;
                s.exec = std::move(c);
            }
            auto& pageSlots = tmp.pages_[static_cast<int>(pn)].slots;
            if (pageSlots.count(static_cast<int>(slot)))
                return Status::fail("duplicate slot in file");
            pageSlots[static_cast<int>(slot)] = std::move(s);
        } else if (f[0] == "end") {
            if (f.size() != 1 || !sawBank || tmp.pages_.empty())
                return Status::fail("bad end line");
            sawEnd = true;
        } else {
            return Status::fail("unknown line: " + f[0]);
        }
    }
    if (!sawHeader || !sawBank || !sawEnd) return Status::fail("truncated page bank");
    checkpoint();
    pages_ = std::move(tmp.pages_);
    maxSlots_ = tmp.maxSlots_; maxPages_ = tmp.maxPages_;
    defaults = tmp.defaults;
    current_ = pages_.count(tmp.current_) ? tmp.current_ : pages_.begin()->first;
    return Status::success();
}

}  // namespace lumen::play2
