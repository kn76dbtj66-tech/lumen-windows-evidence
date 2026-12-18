// LUMEN play5 implementation. See play5.hpp for the model.
#include "lumen/play5/play5.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace lumen::play5 {
namespace {

bool nearEq(double a, double b, double eps) { return std::abs(a - b) <= eps; }

bool valueEq(const std::optional<ParamValue>& a,
             const std::optional<ParamValue>& b, double eps) {
    if (a.has_value() != b.has_value()) return false;
    if (!a) return true;
    return a->cls == b->cls && nearEq(a->value, b->value, eps);
}

std::optional<ParamValue> getOpt(const ValueMap& m, ParamId p) {
    auto it = m.find(p);
    if (it == m.end()) return std::nullopt;
    return it->second;
}

std::string fmt(double v, const char* spec = "%.2f") {
    char buf[64];
    std::snprintf(buf, sizeof buf, spec, v);
    return buf;
}

const char* className(AttrClass c) {
    switch (c) {
        case AttrClass::Intensity: return "intensity";
        case AttrClass::Position: return "position";
        case AttrClass::Color: return "color";
        case AttrClass::Beam: return "beam";
        case AttrClass::Other: return "other";
    }
    return "other";
}

bool parseClass(const std::string& s, AttrClass& out) {
    for (auto c : {AttrClass::Intensity, AttrClass::Position, AttrClass::Color,
                   AttrClass::Beam, AttrClass::Other})
        if (s == className(c)) { out = c; return true; }
    return false;
}

std::vector<std::string> splitLines(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) lines.push_back(line);
    }
    return lines;
}

bool parseDouble(const std::string& s, double& out) {
    if (s.empty()) return false;
    try {
        std::size_t used = 0;
        out = std::stod(s, &used);
        return used == s.size() && std::isfinite(out);
    } catch (...) { return false; }
}

bool parseInt(const std::string& s, long& out) {
    if (s.empty()) return false;
    try {
        std::size_t used = 0;
        out = std::stol(s, &used);
        return used == s.size();
    } catch (...) { return false; }
}

}  // namespace

double settleSeconds(const Cue& cue) {
    double best = std::max(cue.timing.delayIn + cue.timing.fadeIn,
                           cue.timing.delayOut + cue.timing.fadeOut);
    for (const auto& [cls, ct] : cue.timing.perClass) {
        (void)cls;
        double dIn = ct.delayIn.value_or(cue.timing.delayIn);
        double fIn = ct.fadeIn.value_or(cue.timing.fadeIn);
        double dOut = ct.delayOut.value_or(cue.timing.delayOut);
        double fOut = ct.fadeOut.value_or(cue.timing.fadeOut);
        best = std::max({best, dIn + fIn, dOut + fOut});
    }
    return std::max(0.0, best);
}

// ------------------------------------------------------- show timeline sim
ShowTimeline simulateShow(const Sequence& seq, const TimelineOptions& opts) {
    ShowTimeline tl;
    const double eps = std::max(0.0, opts.epsilon);
    double rate = opts.rate;
    if (!(rate > 0.0) || !std::isfinite(rate)) {
        tl.warnings.push_back("invalid rate, using 1x");
        rate = 1.0;
    }
    const double dwell = std::max(0.0, opts.manualDwellSec) / rate;
    const auto& cues = seq.cues;
    if (cues.empty()) {
        tl.warnings.push_back("sequence has no cues");
        return tl;
    }

    std::vector<ValueMap> settled(cues.size());
    for (std::size_t i = 0; i < cues.size(); ++i)
        settled[i] = seq.trackedValues(i);

    double prevStart = 0.0, prevSettleDur = 0.0;
    for (std::size_t i = 0; i < cues.size(); ++i) {
        const Cue& cue = cues[i];
        TimelineEvent ev;
        ev.cueNumber = cue.number;
        ev.name = cue.name;
        const double settleDur = settleSeconds(cue) / rate;
        if (i == 0) {
            if (cue.timing.trigger == pb::TriggerMode::Timecode &&
                cue.timing.timecodeSec >= 0.0)
                ev.startSec = cue.timing.timecodeSec;
        } else if (cue.timing.trigger == pb::TriggerMode::Timecode &&
                   cue.timing.timecodeSec >= 0.0) {
            ev.startSec = cue.timing.timecodeSec;
            if (ev.startSec < prevStart - eps) {
                tl.warnings.push_back("cue " + fmt(cue.number, "%g") +
                                      " timecode is before the previous cue; clamped");
                ev.startSec = prevStart;
            }
        } else if (cues[i - 1].timing.trigger == pb::TriggerMode::Follow &&
                   cues[i - 1].timing.followTime >= 0.0) {
            ev.startSec = prevStart + prevSettleDur +
                          cues[i - 1].timing.followTime / rate;
            if (cues[i - 1].timing.followTime == 0.0)
                tl.warnings.push_back("cue " + fmt(cues[i - 1].number, "%g") +
                                      " has a zero-time follow");
        } else {
            ev.startSec = prevStart + prevSettleDur + dwell;
            ev.assumedManual = true;
        }
        ev.settleSec = ev.startSec + settleDur;

        switch (cue.timing.trigger) {
            case pb::TriggerMode::Go: ++tl.manualCues; break;
            case pb::TriggerMode::Follow: ++tl.followCues; break;
            case pb::TriggerMode::Timecode: ++tl.timecodeCues; break;
        }
        if (settleDur > opts.longFadeWarnSec)
            tl.warnings.push_back("cue " + fmt(cue.number, "%g") + " fade " +
                                  fmt(settleDur) + "s exceeds long-fade threshold");

        // Changed params vs previous settled state + activity.
        std::set<ParamId> params;
        for (const auto& [p, v] : settled[i]) { (void)v; params.insert(p); }
        if (i > 0)
            for (const auto& [p, v] : settled[i - 1]) { (void)v; params.insert(p); }
        for (ParamId p : params) {
            auto cur = getOpt(settled[i], p);
            std::optional<ParamValue> prev =
                i > 0 ? getOpt(settled[i - 1], p) : std::nullopt;
            if (!valueEq(cur, prev, eps)) {
                ++ev.changedParams;
                auto& act = tl.activity[p];
                ++act.changes;
                if (act.firstChangeSec < 0.0) act.firstChangeSec = ev.startSec;
                act.lastChangeSec = ev.startSec;
            }
        }
        if (i > 0 && ev.changedParams == 0)
            tl.warnings.push_back("cue " + fmt(cue.number, "%g") +
                                  " changes nothing vs the previous settled state");

        tl.events.push_back(ev);
        prevStart = ev.startSec;
        prevSettleDur = settleDur;
    }

    for (std::size_t i = 0; i < tl.events.size(); ++i) {
        auto& ev = tl.events[i];
        if (i + 1 < tl.events.size()) {
            ev.dwellSec = tl.events[i + 1].startSec - ev.startSec;
            ev.overlapSec = std::max(0.0, ev.settleSec - tl.events[i + 1].startSec);
            if (ev.overlapSec > eps)
                tl.warnings.push_back("cue " + fmt(ev.cueNumber, "%g") +
                                      " is still fading when the next cue starts (" +
                                      fmt(ev.overlapSec) + "s overlap)");
        } else {
            ev.dwellSec = ev.settleSec - ev.startSec;
        }
        // Long blackout: every settled intensity at zero for the dwell.
        bool anyIntensity = false, allZero = true;
        for (const auto& [p, v] : settled[i]) {
            (void)p;
            if (v.cls == AttrClass::Intensity) {
                anyIntensity = true;
                if (v.value > eps) allZero = false;
            }
        }
        if (anyIntensity && allZero && ev.dwellSec > opts.blackoutWarnSec)
            tl.warnings.push_back("cue " + fmt(ev.cueNumber, "%g") +
                                  " holds a blackout for " + fmt(ev.dwellSec) + "s");
    }
    tl.totalSec = tl.events.back().settleSec;

    // Peak concurrent fades: sweep interval endpoints (ends before starts
    // at the same instant; zero-length fades count at their instant).
    struct Point { double t; int delta; };
    std::vector<Point> points;
    for (const auto& ev : tl.events) {
        if (ev.settleSec > ev.startSec + eps) {
            points.push_back({ev.startSec, +1});
            points.push_back({ev.settleSec, -1});
        }
    }
    std::sort(points.begin(), points.end(), [](const Point& a, const Point& b) {
        if (a.t != b.t) return a.t < b.t;
        return a.delta < b.delta;  // ends first
    });
    int cur = 0;
    for (const auto& pt : points) {
        cur += pt.delta;
        if (cur > tl.peakConcurrentFades) {
            tl.peakConcurrentFades = cur;
            tl.peakAtSec = pt.t;
        }
    }
    if (tl.peakConcurrentFades == 0 && !tl.events.empty())
        tl.peakConcurrentFades = 1;  // all snaps: one cue at a time
    return tl;
}

std::string ShowTimeline::describe() const {
    std::ostringstream out;
    out << "show timeline: " << events.size() << " cues, total " << fmt(totalSec)
        << "s, peak " << peakConcurrentFades << " concurrent fades at "
        << fmt(peakAtSec) << "s (" << manualCues << " manual, " << followCues
        << " follow, " << timecodeCues << " timecode)";
    for (const auto& w : warnings) out << "\n  warning: " << w;
    return out.str();
}

// ------------------------------------------------------------ blind editing
void BlindSession::begin(ValueMap live) {
    active_ = true;
    base_ = live;
    blind_ = std::move(live);
    erased_.clear();
    undo_.clear();
}

void BlindSession::pushUndo() {
    undo_.push_back({blind_, erased_});
    if (undo_.size() > kMaxUndo) undo_.erase(undo_.begin());
}

void BlindSession::set(ParamId param, ParamValue value) {
    if (!active_) return;
    value.value = std::clamp(value.value, 0.0, 1.0);
    pushUndo();
    blind_[param] = value;
    erased_.erase(param);
}

void BlindSession::erase(ParamId param) {
    if (!active_) return;
    pushUndo();
    blind_.erase(param);
    erased_.insert(param);
}

bool BlindSession::undo() {
    if (undo_.empty()) return false;
    blind_ = undo_.back().blind;
    erased_ = undo_.back().erased;
    undo_.pop_back();
    return true;
}

std::vector<ParamId> BlindSession::editedParams() const {
    std::set<ParamId> out;
    std::set<ParamId> params;
    for (const auto& [p, v] : base_) { (void)v; params.insert(p); }
    for (const auto& [p, v] : blind_) { (void)v; params.insert(p); }
    for (ParamId p : erased_) params.insert(p);
    for (ParamId p : params) {
        std::optional<ParamValue> blindVal =
            erased_.count(p) ? std::nullopt : getOpt(blind_, p);
        if (!valueEq(blindVal, getOpt(base_, p), 1e-6)) out.insert(p);
    }
    return {out.begin(), out.end()};
}

bool BlindSession::dirty() const { return active_ && !editedParams().empty(); }

MergeResult BlindSession::preview(const ValueMap& live, MergePolicy policy) const {
    MergeResult r;
    if (!active_) {
        r.merged = live;
        return r;
    }
    std::set<ParamId> params;
    for (const auto& [p, v] : base_) { (void)v; params.insert(p); }
    for (const auto& [p, v] : live) { (void)v; params.insert(p); }
    for (const auto& [p, v] : blind_) { (void)v; params.insert(p); }
    for (ParamId p : erased_) params.insert(p);

    for (ParamId p : params) {
        auto base = getOpt(base_, p);
        auto liveVal = getOpt(live, p);
        std::optional<ParamValue> blindVal =
            erased_.count(p) ? std::nullopt : getOpt(blind_, p);
        const bool blindChanged = !valueEq(blindVal, base, 1e-6);
        const bool liveChanged = !valueEq(liveVal, base, 1e-6);

        std::optional<ParamValue> winner;
        if (blindChanged && liveChanged &&
            !valueEq(blindVal, liveVal, 1e-6)) {
            r.conflicts.push_back({p, base, liveVal, blindVal});
            winner = (policy == MergePolicy::PreferBlind) ? blindVal : liveVal;
            if (policy == MergePolicy::PreferBlind) r.appliedBlind.push_back(p);
        } else if (blindChanged) {
            winner = blindVal;
            r.appliedBlind.push_back(p);
        } else {
            winner = liveVal;
            if (liveChanged) r.keptLive.push_back(p);
        }
        if (winner) r.merged[p] = *winner;
    }
    return r;
}

void BlindSession::accept(const MergeResult& result) {
    if (!active_) return;
    base_ = result.merged;
    blind_ = result.merged;
    erased_.clear();
    undo_.clear();
}

std::string MergeResult::describe() const {
    std::ostringstream out;
    out << "blind merge: " << appliedBlind.size() << " blind edits applied, "
        << keptLive.size() << " live changes kept, " << conflicts.size()
        << " conflicts";
    for (const auto& c : conflicts)
        out << "\n  conflict on param " << c.param;
    return out.str();
}

// ----------------------------------------------------------- output limiter
namespace {
Status validateRule(const LimitRule& rule) {
    for (auto v : {rule.minValue, rule.maxValue})
        if (v && (!std::isfinite(*v) || *v < 0.0 || *v > 1.0))
            return Status::fail("limit value outside 0..1");
    if (rule.minValue && rule.maxValue && *rule.minValue > *rule.maxValue)
        return Status::fail("minValue above maxValue");
    if (rule.maxSlewPerSec == 0.0 || std::isnan(rule.maxSlewPerSec))
        return Status::fail("maxSlewPerSec must be > 0 or < 0 (unlimited)");
    return Status::success();
}

void intersectRule(LimitRule& acc, const LimitRule& layer) {
    if (layer.minValue)
        acc.minValue = acc.minValue ? std::max(*acc.minValue, *layer.minValue)
                                    : layer.minValue;
    if (layer.maxValue)
        acc.maxValue = acc.maxValue ? std::min(*acc.maxValue, *layer.maxValue)
                                    : layer.maxValue;
    if (layer.maxSlewPerSec > 0.0)
        acc.maxSlewPerSec = acc.maxSlewPerSec > 0.0
                                 ? std::min(acc.maxSlewPerSec, layer.maxSlewPerSec)
                                 : layer.maxSlewPerSec;
}
}  // namespace

Status OutputLimiter::setGlobalRule(LimitRule rule) {
    if (auto s = validateRule(rule); !s) return s;
    global_ = rule;
    return Status::success();
}
Status OutputLimiter::setClassRule(AttrClass cls, LimitRule rule) {
    if (auto s = validateRule(rule); !s) return s;
    classRules_[cls] = rule;
    return Status::success();
}
Status OutputLimiter::setParamRule(ParamId param, LimitRule rule) {
    if (auto s = validateRule(rule); !s) return s;
    paramRules_[param] = rule;
    return Status::success();
}
void OutputLimiter::clearAllRules() {
    global_ = {};
    classRules_.clear();
    paramRules_.clear();
}

LimitRule OutputLimiter::effectiveRule(ParamId param, AttrClass cls) const {
    LimitRule acc;
    intersectRule(acc, global_);
    if (auto it = classRules_.find(cls); it != classRules_.end())
        intersectRule(acc, it->second);
    if (auto it = paramRules_.find(param); it != paramRules_.end())
        intersectRule(acc, it->second);
    return acc;
}

ValueMap OutputLimiter::apply(const ValueMap& input, double now) {
    ++stats_.calls;
    stats_.lastClamped.clear();
    double dt = 0.0;
    if (lastNow_) {
        dt = now - *lastNow_;
        if (dt < 0.0) {
            ++stats_.clockAnomalies;
            dt = 0.0;
        }
    }
    const bool firstCall = !lastNow_.has_value();
    lastNow_ = now;
    const bool bypass = bypassed(now);

    ValueMap out;
    for (const auto& [param, pv] : input) {
        double value = std::clamp(pv.value, 0.0, 1.0);
        const double requested = value;
        auto prevIt = lastOut_.find(param);
        const bool havePrev = prevIt != lastOut_.end();

        if (frozen_ && havePrev && !bypass) {
            value = prevIt->second.value;
        } else if (!bypass) {
            LimitRule rule = effectiveRule(param, pv.cls);
            double lo = rule.minValue.value_or(0.0);
            double hi = rule.maxValue.value_or(1.0);
            if (lo > hi) std::swap(lo, hi);  // intersecting layers can cross
            double capped = std::clamp(value, lo, hi);
            if (capped != value) {
                ++stats_.clampedParams;
                stats_.lastClamped.push_back(param);
            }
            value = capped;
            if (rule.maxSlewPerSec > 0.0 && havePrev && !firstCall) {
                double maxDelta = rule.maxSlewPerSec * dt;
                double delta = value - prevIt->second.value;
                if (std::abs(delta) > maxDelta) {
                    value = prevIt->second.value +
                            std::copysign(maxDelta, delta);
                    ++stats_.slewLimitedParams;
                    if (std::find(stats_.lastClamped.begin(),
                                  stats_.lastClamped.end(), param) ==
                        stats_.lastClamped.end())
                        stats_.lastClamped.push_back(param);
                }
            }
        }
        stats_.totalClampAmount += std::abs(requested - value);
        out[param] = {value, pv.cls};
    }
    lastOut_ = out;  // params absent from input drop their state
    return out;
}

void OutputLimiter::resetState() {
    lastOut_.clear();
    lastNow_.reset();
    stats_ = {};
    frozen_ = false;
    bypassUntil_ = -1e100;
}

namespace {
std::string ruleFields(const LimitRule& r) {
    std::ostringstream out;
    out << "min=" << (r.minValue ? fmt(*r.minValue, "%.6g") : std::string("-"))
        << " max=" << (r.maxValue ? fmt(*r.maxValue, "%.6g") : std::string("-"))
        << " slew=" << fmt(r.maxSlewPerSec, "%.6g");
    return out.str();
}

bool parseRuleFields(std::istringstream& in, LimitRule& rule) {
    std::string tok;
    bool sawAny = false;
    while (in >> tok) {
        sawAny = true;
        auto eq = tok.find('=');
        if (eq == std::string::npos) return false;
        std::string key = tok.substr(0, eq), val = tok.substr(eq + 1);
        double d = 0.0;
        if (key == "min" || key == "max") {
            if (val == "-") continue;
            if (!parseDouble(val, d)) return false;
            (key == "min" ? rule.minValue : rule.maxValue) = d;
        } else if (key == "slew") {
            if (!parseDouble(val, d)) return false;
            rule.maxSlewPerSec = d;
        } else {
            return false;
        }
    }
    return sawAny;
}
}  // namespace

std::string OutputLimiter::serialize() const {
    std::ostringstream out;
    out << "lumen-play5-limiter 1\n";
    out << "global " << ruleFields(global_) << "\n";
    for (const auto& [cls, rule] : classRules_)
        out << "class " << className(cls) << " " << ruleFields(rule) << "\n";
    for (const auto& [param, rule] : paramRules_)
        out << "param " << param << " " << ruleFields(rule) << "\n";
    return out.str();
}

Status OutputLimiter::deserialize(const std::string& text) {
    auto lines = splitLines(text);
    if (lines.empty() || lines[0] != "lumen-play5-limiter 1")
        return Status::fail("bad limiter header");
    OutputLimiter next;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        std::istringstream in(lines[i]);
        std::string kind;
        in >> kind;
        LimitRule rule;
        Status s = Status::fail("bad limiter line: " + lines[i]);
        if (kind == "global") {
            if (parseRuleFields(in, rule)) s = next.setGlobalRule(rule);
        } else if (kind == "class") {
            std::string name;
            AttrClass cls;
            if ((in >> name) && parseClass(name, cls) &&
                parseRuleFields(in, rule))
                s = next.setClassRule(cls, rule);
        } else if (kind == "param") {
            std::string idTok;
            long id = 0;
            if ((in >> idTok) && parseInt(idTok, id) &&
                parseRuleFields(in, rule))
                s = next.setParamRule(static_cast<ParamId>(id), rule);
        }
        if (!s) return s;
    }
    global_ = next.global_;
    classRules_ = next.classRules_;
    paramRules_ = next.paramRules_;
    return Status::success();
}

// --------------------------------------------------------- standby preview
StandbyPreview previewNext(const Sequence& seq, long currentIndex,
                           const StandbyOptions& opts) {
    StandbyPreview pv;
    const long nextIdx = currentIndex + 1;
    if (nextIdx < 0 || nextIdx >= static_cast<long>(seq.cues.size())) {
        pv.warnings.push_back("no next cue");
        return pv;
    }
    const Cue& cue = seq.cues[static_cast<std::size_t>(nextIdx)];
    pv.valid = true;
    pv.cueNumber = cue.number;
    pv.name = cue.name;
    pv.settleSec = settleSeconds(cue);

    ValueMap from = currentIndex >= 0
                        ? seq.trackedValues(static_cast<std::size_t>(currentIndex))
                        : ValueMap{};
    ValueMap to = seq.trackedValues(static_cast<std::size_t>(nextIdx));

    auto litFor = [&](ParamId p) {
        auto it = opts.intensityOf.find(p);
        if (it != opts.intensityOf.end()) {
            double a = getOpt(from, it->second).value_or(ParamValue{}).value;
            double b = getOpt(to, it->second).value_or(ParamValue{}).value;
            return std::max(a, b) > opts.litThreshold;
        }
        for (const auto& m : {from, to})
            for (const auto& [q, v] : m) {
                (void)q;
                if (v.cls == AttrClass::Intensity &&
                    v.value > opts.litThreshold)
                    return true;
            }
        return false;
    };

    std::set<ParamId> params;
    for (const auto& [p, v] : from) { (void)v; params.insert(p); }
    for (const auto& [p, v] : to) { (void)v; params.insert(p); }
    for (ParamId p : params) {
        auto a = getOpt(from, p), b = getOpt(to, p);
        if (valueEq(a, b, opts.epsilon)) continue;
        StandbyChange ch;
        ch.param = p;
        ch.cls = b ? b->cls : a->cls;
        if (a) ch.from = a->value;
        if (b) ch.to = b->value;
        ch.delta = ch.to.value_or(0.0) - ch.from.value_or(0.0);
        ch.visibleRisk = ch.cls != AttrClass::Intensity && litFor(p);
        pv.changes.push_back(ch);
        ++pv.changesByClass[ch.cls];
        if (ch.cls == AttrClass::Intensity &&
            std::abs(ch.delta) >= opts.bigJumpWarn)
            pv.warnings.push_back("intensity param " + std::to_string(p) +
                                  " jumps " + fmt(ch.delta, "%+.2f"));
    }
    std::sort(pv.changes.begin(), pv.changes.end(),
              [](const StandbyChange& x, const StandbyChange& y) {
                  if (std::abs(x.delta) != std::abs(y.delta))
                      return std::abs(x.delta) > std::abs(y.delta);
                  return x.param < y.param;
              });
    if (pv.changes.empty())
        pv.warnings.push_back("next cue changes nothing");
    if (pv.visibleRisks() > 0)
        pv.warnings.push_back(std::to_string(pv.visibleRisks()) +
                              " non-intensity move(s) while lit");
    return pv;
}

int StandbyPreview::visibleRisks() const {
    int n = 0;
    for (const auto& c : changes) if (c.visibleRisk) ++n;
    return n;
}

std::string StandbyPreview::describe() const {
    if (!valid) return "standby: no next cue";
    std::ostringstream out;
    out << "standby cue " << fmt(cueNumber, "%g");
    if (!name.empty()) out << " \"" << name << "\"";
    out << ": " << changes.size() << " changes, settle " << fmt(settleSec) << "s";
    for (const auto& [cls, n] : changesByClass)
        out << ", " << n << " " << className(cls);
    for (const auto& w : warnings) out << "\n  warning: " << w;
    return out.str();
}

void StandbyClock::arm(double cueNumber, double expectedAtSec,
                       double warnBeforeSec, double graceSec) {
    armed_ = true;
    cue_ = cueNumber;
    expected_ = expectedAtSec;
    warnBefore_ = std::max(0.0, warnBeforeSec);
    grace_ = std::max(0.0, graceSec);
}
void StandbyClock::cancel() { armed_ = false; }
void StandbyClock::snooze(double extraSec) {
    if (armed_) expected_ += std::max(0.0, extraSec);
}
StandbyState StandbyClock::poll(double now) const {
    if (!armed_) return StandbyState::Idle;
    if (now < expected_ - warnBefore_) return StandbyState::Waiting;
    if (now < expected_) return StandbyState::Standby;
    if (now <= expected_ + grace_) return StandbyState::Due;
    return StandbyState::Overdue;
}
double StandbyClock::remaining(double now) const {
    return armed_ ? expected_ - now : 0.0;
}
double StandbyClock::markFired(double now) {
    if (!armed_) return 0.0;
    double dev = now - expected_;
    ++fired_;
    sumAbsDev_ += std::abs(dev);
    armed_ = false;
    return dev;
}
double StandbyClock::meanAbsDeviation() const {
    return fired_ > 0 ? sumAbsDev_ / fired_ : 0.0;
}

// ---------------------------------------------------------- section repeats
RepeatExpansion expandRepeats(const Sequence& seq,
                              const std::vector<RepeatMark>& marks,
                              std::size_t maxSteps) {
    RepeatExpansion exp;
    const auto& cues = seq.cues;
    if (cues.empty()) {
        exp.warnings.push_back("sequence has no cues");
        return exp;
    }
    auto indexOf = [&](double number) -> long {
        for (std::size_t i = 0; i < cues.size(); ++i)
            if (nearEq(cues[i].number, number, 1e-9))
                return static_cast<long>(i);
        return -1;
    };
    std::map<long, const RepeatMark*> byAtIndex;
    for (const auto& m : marks) {
        long at = indexOf(m.atCue), to = indexOf(m.jumpToCue);
        if (at < 0 || to < 0) {
            exp.warnings.push_back("repeat mark references a missing cue");
            return exp;
        }
        if (to > at) {
            exp.warnings.push_back("repeat mark jumps forward");
            return exp;
        }
        if (m.times < 0) {
            exp.warnings.push_back("repeat mark has negative times");
            return exp;
        }
        if (byAtIndex.count(at)) {
            exp.warnings.push_back("two repeat marks on the same cue");
            return exp;
        }
        byAtIndex[at] = &m;
    }

    std::map<long, int> jumpsTaken;
    long idx = 0;
    const long last = static_cast<long>(cues.size()) - 1;
    while (idx <= last) {
        if (exp.order.size() >= maxSteps) {
            exp.warnings.push_back("expansion truncated at step cap");
            return exp;  // ok stays false
        }
        exp.order.push_back(cues[static_cast<std::size_t>(idx)].number);
        ++exp.plays[cues[static_cast<std::size_t>(idx)].number];

        auto it = byAtIndex.find(idx);
        if (it != byAtIndex.end() && jumpsTaken[idx] < it->second->times) {
            ++jumpsTaken[idx];
            long target = indexOf(it->second->jumpToCue);
            // Inner marks reset so they run again on this new pass.
            for (auto& [atIdx, taken] : jumpsTaken)
                if (atIdx != idx && atIdx >= target && atIdx < idx) taken = 0;
            idx = target;
        } else {
            ++idx;
        }
    }
    exp.ok = true;
    return exp;
}

double expansionDurationSec(const Sequence& seq, const RepeatExpansion& exp,
                            double dwellSec) {
    double total = 0.0;
    for (std::size_t i = 0; i < exp.order.size(); ++i) {
        const Cue* cue = seq.cue(exp.order[i]);
        if (!cue) continue;
        total += settleSeconds(*cue);
        if (i + 1 < exp.order.size()) total += std::max(0.0, dwellSec);
    }
    return total;
}

std::string RepeatExpansion::describe() const {
    std::ostringstream out;
    out << "repeat expansion: " << order.size() << " cue plays"
        << (ok ? "" : " (incomplete)");
    for (const auto& w : warnings) out << "\n  warning: " << w;
    return out.str();
}

std::string serializeMarks(const std::vector<RepeatMark>& marks) {
    std::ostringstream out;
    out << "lumen-play5-marks 1\n";
    for (const auto& m : marks)
        out << "mark at=" << fmt(m.atCue, "%.6g")
            << " to=" << fmt(m.jumpToCue, "%.6g")
            << " times=" << m.times << "\n";
    return out.str();
}

Status parseMarks(const std::string& text, std::vector<RepeatMark>& out) {
    auto lines = splitLines(text);
    if (lines.empty() || lines[0] != "lumen-play5-marks 1")
        return Status::fail("bad marks header");
    std::vector<RepeatMark> parsed;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        std::istringstream in(lines[i]);
        std::string kind, tok;
        if (!(in >> kind) || kind != "mark")
            return Status::fail("bad marks line: " + lines[i]);
        RepeatMark m;
        bool sawAt = false, sawTo = false, sawTimes = false;
        while (in >> tok) {
            auto eq = tok.find('=');
            if (eq == std::string::npos)
                return Status::fail("bad marks token: " + tok);
            std::string key = tok.substr(0, eq), val = tok.substr(eq + 1);
            double d = 0.0;
            long n = 0;
            if (key == "at" && parseDouble(val, d)) { m.atCue = d; sawAt = true; }
            else if (key == "to" && parseDouble(val, d)) { m.jumpToCue = d; sawTo = true; }
            else if (key == "times" && parseInt(val, n)) {
                m.times = static_cast<int>(n); sawTimes = true;
            } else {
                return Status::fail("bad marks token: " + tok);
            }
        }
        if (!sawAt || !sawTo || !sawTimes)
            return Status::fail("incomplete mark: " + lines[i]);
        parsed.push_back(m);
    }
    out = std::move(parsed);
    return Status::success();
}

// ------------------------------------------------------------ take compare
namespace {
bool timingEq(const pb::CueTiming& a, const pb::CueTiming& b, double eps) {
    if (!nearEq(a.delayIn, b.delayIn, eps) || !nearEq(a.fadeIn, b.fadeIn, eps) ||
        !nearEq(a.delayOut, b.delayOut, eps) ||
        !nearEq(a.fadeOut, b.fadeOut, eps) ||
        !nearEq(a.followTime, b.followTime, eps) ||
        !nearEq(a.timecodeSec, b.timecodeSec, eps) || a.trigger != b.trigger ||
        a.assertOnFollow != b.assertOnFollow)
        return false;
    if (a.perClass.size() != b.perClass.size()) return false;
    for (const auto& [cls, ct] : a.perClass) {
        auto it = b.perClass.find(cls);
        if (it == b.perClass.end()) return false;
        auto optEq = [&](const std::optional<double>& x,
                         const std::optional<double>& y) {
            if (x.has_value() != y.has_value()) return false;
            return !x || nearEq(*x, *y, eps);
        };
        if (!optEq(ct.delayIn, it->second.delayIn) ||
            !optEq(ct.fadeIn, it->second.fadeIn) ||
            !optEq(ct.delayOut, it->second.delayOut) ||
            !optEq(ct.fadeOut, it->second.fadeOut))
            return false;
    }
    return true;
}
}  // namespace

SequenceDiff diffSequences(const Sequence& a, const Sequence& b, double epsilon) {
    SequenceDiff diff;
    std::set<double> numbers;
    for (const auto& c : a.cues) numbers.insert(c.number);
    for (const auto& c : b.cues) numbers.insert(c.number);
    for (double n : numbers) {
        const Cue* ca = a.cue(n);
        const Cue* cb = b.cue(n);
        CueDiff cd;
        cd.cueNumber = n;
        if (!ca || !cb) {
            cd.kind = ca ? CueDiffKind::Removed : CueDiffKind::Added;
            const Cue& src = ca ? *ca : *cb;
            for (const auto& [p, v] : src.values)
                cd.values.push_back({p, ca ? std::optional<ParamValue>(v)
                                           : std::nullopt,
                                     cb ? std::optional<ParamValue>(v)
                                        : std::nullopt});
            if (ca) ++diff.removed; else ++diff.added;
            diff.cues.push_back(std::move(cd));
            continue;
        }
        std::set<ParamId> params;
        for (const auto& [p, v] : ca->values) { (void)v; params.insert(p); }
        for (const auto& [p, v] : cb->values) { (void)v; params.insert(p); }
        for (ParamId p : params) {
            auto va = getOpt(ca->values, p), vb = getOpt(cb->values, p);
            if (!valueEq(va, vb, epsilon)) cd.values.push_back({p, va, vb});
        }
        cd.timingChanged = !timingEq(ca->timing, cb->timing, epsilon);
        cd.nameChanged = ca->name != cb->name;
        if (cd.values.empty() && !cd.timingChanged && !cd.nameChanged) {
            cd.kind = CueDiffKind::Unchanged;
            ++diff.unchanged;
        } else {
            cd.kind = CueDiffKind::Changed;
            ++diff.changed;
        }
        diff.cues.push_back(std::move(cd));
    }
    const std::size_t total = diff.cues.size();
    diff.similarity = total == 0 ? 1.0
                                 : static_cast<double>(diff.unchanged) /
                                       static_cast<double>(total);
    return diff;
}

std::string SequenceDiff::describe() const {
    std::ostringstream out;
    out << "sequence diff: " << unchanged << " unchanged, " << changed
        << " changed, " << added << " added, " << removed
        << " removed (similarity " << fmt(similarity) << ")";
    return out.str();
}

TakeMerge mergeTakes(const Sequence& a, const Sequence& b,
                     const std::map<double, TakeChoice>& picks) {
    TakeMerge result;
    result.sequence.id = a.id;
    result.sequence.name = a.name;
    result.sequence.tracking = a.tracking;
    result.sequence.loop = a.loop;
    result.sequence.chase = a.chase;

    std::set<double> numbers;
    for (const auto& c : a.cues) numbers.insert(c.number);
    for (const auto& c : b.cues) numbers.insert(c.number);
    for (const auto& [n, choice] : picks) {
        (void)choice;
        if (!numbers.count(n))
            result.warnings.push_back("pick for missing cue " + fmt(n, "%g") +
                                      " ignored");
    }
    for (double n : numbers) {
        TakeChoice choice = TakeChoice::A;
        if (auto it = picks.find(n); it != picks.end()) choice = it->second;
        const Cue* primary = (choice == TakeChoice::A ? a : b).cue(n);
        const Cue* fallback = (choice == TakeChoice::A ? b : a).cue(n);
        const Cue* chosen = primary ? primary : fallback;
        if (chosen) result.sequence.cues.push_back(*chosen);
    }
    return result;
}

}  // namespace lumen::play5
