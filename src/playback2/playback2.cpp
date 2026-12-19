// LUMEN playback2 implementation. See playback2.hpp for the model and the
// arbitration rules. Deterministic: all time is caller-supplied.
#include "lumen/playback2/playback2.hpp"

#include <iterator>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <set>
#include <sstream>

namespace lumen::playback2 {
namespace {

bool finite(double v) { return std::isfinite(v); }
double clamp01(double v) { return finite(v) ? std::clamp(v, 0.0, 1.0) : 0.0; }
double nonNeg(double v) { return finite(v) ? std::max(0.0, v) : 0.0; }
constexpr double kEps = 1e-9;

std::string fmt(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}
std::string esc(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-')
            out += static_cast<char>(c);
        else {
            char buf[4];
            std::snprintf(buf, sizeof buf, "%%%02X", c);
            out += buf;
        }
    }
    return out.empty() ? std::string("%00") : out;
}
bool unesc(const std::string& s, std::string& out) {
    out.clear();
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%') {
            if (i + 2 >= s.size()) return false;
            int v = 0;
            if (std::sscanf(s.c_str() + i + 1, "%2x", &v) != 1) return false;
            if (v != 0) out += static_cast<char>(v);
            i += 2;
        } else out += s[i];
    }
    return true;
}

struct ResolvedTiming { double delay, fade; Curve curve; };
ResolvedTiming classTiming(const CueTiming& t, AttrClass cls, bool leaving) {
    ResolvedTiming r{leaving ? t.delayOut : t.delayIn,
                     leaving ? t.fadeOut : t.fadeIn,
                     leaving ? t.curveOut : t.curveIn};
    auto it = t.perClass.find(cls);
    if (it != t.perClass.end()) {
        const ClassTiming& c = it->second;
        if (leaving) {
            if (c.delayOut) r.delay = *c.delayOut;
            if (c.fadeOut) r.fade = *c.fadeOut;
            if (c.curveOut) r.curve = *c.curveOut;
        } else {
            if (c.delayIn) r.delay = *c.delayIn;
            if (c.fadeIn) r.fade = *c.fadeIn;
            if (c.curveIn) r.curve = *c.curveIn;
        }
    }
    r.delay = nonNeg(r.delay);
    r.fade = nonNeg(r.fade);
    return r;
}

double progressAt(double start, const ResolvedTiming& t, double now) {
    double elapsed = now - start - t.delay;
    if (elapsed < 0) return 0.0;
    if (t.fade <= kEps) return 1.0;
    return clamp01(elapsed / t.fade);
}

// Interpolate from -> target. Intensity fades from/to 0 when absent on one
// side; other classes snap in after their delay and hold until fade end
// when leaving (position/colour should not sweep through zero).
ValueMap interpolate(const ValueMap& from, const ValueMap& target,
                     double start, const CueTiming& timing, double now) {
    ValueMap out;
    std::set<ParamId> keys;
    for (auto& [k, v] : from) keys.insert(k);
    for (auto& [k, v] : target) keys.insert(k);
    for (ParamId k : keys) {
        auto fi = from.find(k), ti = target.find(k);
        bool hasF = fi != from.end(), hasT = ti != target.end();
        AttrClass cls = hasT ? ti->second.cls : fi->second.cls;
        ResolvedTiming rt = classTiming(timing, cls, !hasT);
        double p = progressAt(start, rt, now);
        double e = rt.curve.sample(p);
        if (hasF && hasT) {
            out[k] = {fi->second.value + (ti->second.value - fi->second.value) * e, cls};
        } else if (hasT) {
            if (cls == AttrClass::Intensity)
                out[k] = {ti->second.value * e, cls};
            else if (p > 0.0 || rt.delay <= kEps)
                out[k] = ti->second;
        } else {  // leaving
            if (p >= 1.0) continue;
            if (cls == AttrClass::Intensity)
                out[k] = {fi->second.value * (1.0 - e), cls};
            else
                out[k] = fi->second;
        }
    }
    return out;
}

ValueMap blendMaps(const ValueMap& a, const ValueMap& b, double t, const Curve& curve) {
    double e = curve.sample(clamp01(t));
    ValueMap out;
    std::set<ParamId> keys;
    for (auto& [k, v] : a) keys.insert(k);
    for (auto& [k, v] : b) keys.insert(k);
    for (ParamId k : keys) {
        auto ai = a.find(k), bi = b.find(k);
        bool hasA = ai != a.end(), hasB = bi != b.end();
        AttrClass cls = hasB ? bi->second.cls : ai->second.cls;
        double va = hasA ? ai->second.value : 0.0;
        double vb = hasB ? bi->second.value : 0.0;
        if (cls != AttrClass::Intensity && !hasA && e <= 0.0) continue;
        if (cls != AttrClass::Intensity && !hasB && e >= 1.0) continue;
        out[k] = {va + (vb - va) * e, cls};
    }
    return out;
}

Status checkTiming(const CueTiming& t) {
    for (double v : {t.delayIn, t.fadeIn, t.delayOut, t.fadeOut})
        if (!finite(v) || v < 0) return Status::fail("cue timing must be finite and >= 0");
    std::string why;
    if (!t.curveIn.valid(&why) || !t.curveOut.valid(&why)) return Status::fail(why);
    for (auto& [cls, c] : t.perClass) {
        (void)cls;
        for (auto v : {c.delayIn, c.fadeIn, c.delayOut, c.fadeOut})
            if (v && (!finite(*v) || *v < 0))
                return Status::fail("per-class timing must be finite and >= 0");
        if (c.curveIn && !c.curveIn->valid(&why)) return Status::fail(why);
        if (c.curveOut && !c.curveOut->valid(&why)) return Status::fail(why);
    }
    if (t.trigger == TriggerMode::Timecode && (!finite(t.timecodeSec) || t.timecodeSec < 0))
        return Status::fail("timecode cue needs timecodeSec >= 0");
    return Status::success();
}

Status checkChase(const ChaseConfig& c) {
    if (!finite(c.bpm) || c.bpm <= 0) return Status::fail("chase bpm must be > 0");
    if (!finite(c.beatDivision) || c.beatDivision <= 0)
        return Status::fail("chase beatDivision must be > 0");
    if (!finite(c.fadeRatio) || c.fadeRatio < 0)
        return Status::fail("chase fadeRatio must be >= 0");
    std::string why;
    if (!c.curve.valid(&why)) return Status::fail(why);
    return Status::success();
}

}  // namespace

// ------------------------------------------------------------------ curves
bool Curve::valid(std::string* why) const {
    if (kind == CurveKind::Bezier) {
        if (!finite(x1) || !finite(y1) || !finite(x2) || !finite(y2) ||
            x1 < 0 || x1 > 1 || x2 < 0 || x2 > 1) {
            if (why) *why = "bezier x control points must be in [0,1]";
            return false;
        }
    }
    return true;
}

double Curve::sample(double t01) const {
    double t = clamp01(t01);
    switch (kind) {
        case CurveKind::Linear: return t;
        case CurveKind::EaseIn: return t * t;
        case CurveKind::EaseOut: return 1.0 - (1.0 - t) * (1.0 - t);
        case CurveKind::EaseInOut: return t * t * (3.0 - 2.0 * t);
        case CurveKind::Sine: return 0.5 - 0.5 * std::cos(t * 3.141592653589793);
        case CurveKind::Exponential: return t <= 0 ? 0.0 : (std::exp(3.0 * t) - 1.0) / (std::exp(3.0) - 1.0);
        case CurveKind::Logarithmic: return std::log1p(3.0 * t) / std::log(4.0);
        case CurveKind::SnapEnd: return t >= 1.0 ? 1.0 : 0.0;
        case CurveKind::SnapStart: return t > 0.0 ? 1.0 : 0.0;
        case CurveKind::Bezier: {
            // Solve x(u)=t (monotonic for x1,x2 in [0,1]) by bisection.
            auto bez = [](double u, double a, double b) {
                double v = 1.0 - u;
                return 3 * v * v * u * a + 3 * v * u * u * b + u * u * u;
            };
            double lo = 0.0, hi = 1.0, u = t;
            for (int i = 0; i < 40; ++i) {
                u = 0.5 * (lo + hi);
                if (bez(u, x1, x2) < t) lo = u; else hi = u;
            }
            return clamp01(bez(u, y1, y2));
        }
    }
    return t;
}

double ChaseConfig::stepSeconds() const {
    if (!finite(bpm) || bpm <= 0 || !finite(beatDivision) || beatDivision <= 0) return 0.0;
    return 60.0 / bpm / beatDivision;
}

const Cue* Sequence::cue(double number) const {
    for (auto& c : cues) if (std::abs(c.number - number) < 1e-9) return &c;
    return nullptr;
}

ValueMap Sequence::trackedValues(std::size_t index) const {
    ValueMap out;
    if (index >= cues.size()) return out;
    if (!tracking) return cues[index].values;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= index; ++i)
        if (cues[i].block) start = i;  // block cue restarts tracking
    for (std::size_t i = start; i <= index; ++i)
        for (auto& [k, v] : cues[i].values) out[k] = v;
    return out;
}

// ------------------------------------------------------------------ tap
void TapSync::tap(double now) {
    if (!finite(now)) return;
    if (!taps_.empty() && (now - taps_.back() > timeoutSec || now <= taps_.back())) {
        taps_.clear();
        bpmOverride_ = 0.0;
        phaseShift_ = 0.0;
    }
    taps_.push_back(now);
    if (taps_.size() > 8) taps_.erase(taps_.begin());
    bpmOverride_ = 0.0;
}
void TapSync::reset() { taps_.clear(); bpmOverride_ = 0.0; phaseShift_ = 0.0; }
double TapSync::bpm() const {
    if (bpmOverride_ > 0) return bpmOverride_;
    if (taps_.size() < 2) return 0.0;
    std::vector<double> intervals;
    for (std::size_t i = 1; i < taps_.size(); ++i) intervals.push_back(taps_[i] - taps_[i - 1]);
    std::sort(intervals.begin(), intervals.end());
    double median = intervals[intervals.size() / 2];
    // Reject outliers (>25% from median), average the rest.
    double sum = 0; int n = 0;
    for (double d : intervals)
        if (std::abs(d - median) <= 0.25 * median) { sum += d; ++n; }
    if (n == 0 || sum <= 0) return 0.0;
    return std::clamp(60.0 / (sum / n), minBpm, maxBpm);
}
double TapSync::nextBeat(double now) const {
    double b = bpm();
    if (b <= 0 || taps_.empty()) return now;
    double period = 60.0 / b;
    double anchor = taps_.back() + phaseShift_;
    if (now <= anchor) return anchor;
    double k = std::ceil((now - anchor) / period - 1e-9);
    return anchor + k * period;
}
void TapSync::doubleTempo() {
    double b = bpm();
    if (b > 0) bpmOverride_ = std::clamp(b * 2.0, minBpm, maxBpm);
}
void TapSync::halfTempo() {
    double b = bpm();
    if (b > 0) bpmOverride_ = std::clamp(b / 2.0, minBpm, maxBpm);
}
void TapSync::nudge(double seconds) { if (finite(seconds)) phaseShift_ += seconds; }

// ------------------------------------------------------------------ helpers
PlaybackEngine::Runtime* PlaybackEngine::find(ExecId id) {
    auto it = execs_.find(id);
    return it == execs_.end() ? nullptr : &it->second;
}
const PlaybackEngine::Runtime* PlaybackEngine::find(ExecId id) const {
    auto it = execs_.find(id);
    return it == execs_.end() ? nullptr : &it->second;
}
Status PlaybackEngine::requireExec(ExecId id, Runtime*& out) {
    out = find(id);
    if (!out) return Status::fail("no executor at page " + std::to_string(id.page) +
                                  " slot " + std::to_string(id.slot));
    return Status::success();
}
ChaseConfig PlaybackEngine::chaseOf(const Runtime& r) const {
    if (r.chaseOverride) return *r.chaseOverride;
    if (r.cfg.chase) return *r.cfg.chase;
    auto it = sequences_.find(r.cfg.sequenceId);
    if (it != sequences_.end()) return it->second.chase;
    return ChaseConfig{};
}
double PlaybackEngine::rateOf(const Runtime& r) const {
    double rate = globalRate_;
    if (r.cfg.faderMode == FaderMode::Speed) rate *= r.fader * 2.0;
    else if (r.cfg.faderMode == FaderMode::Rate) rate *= std::pow(4.0, 2.0 * r.fader - 1.0);
    return rate;
}
bool PlaybackEngine::isOn(const Runtime& r) const {
    return r.state != ExecState::Off || r.flash || r.swap || r.tempLevel > kEps ||
           r.tempDirection != 0;
}
double PlaybackEngine::tempLevelAt(const Runtime& r, double now) const {
    double t = r.paused ? r.pausedAt : now;
    if (r.tempDirection == 0) return r.tempLevel;
    double dur = std::max(0.0, r.cfg.releaseFade);
    if (dur <= kEps) return r.tempDirection > 0 ? 1.0 : 0.0;
    return clamp01(r.tempLevel + r.tempDirection * (t - r.tempStamp) / dur);
}
double PlaybackEngine::levelOf(const Runtime& r, double now) const {
    if (r.flash || r.swap) return 1.0;
    if (r.state == ExecState::Releasing) return r.releaseLevel;
    switch (r.cfg.faderMode) {
        case FaderMode::Master:
        case FaderMode::Temp:
            return std::max(r.fader, tempLevelAt(r, now));
        case FaderMode::Crossfade:
        case FaderMode::Speed:
        case FaderMode::Rate:
            return isOn(r) ? 1.0 : 0.0;
        case FaderMode::Inhibit:
        case FaderMode::GrandMaster:
            return r.fader;
    }
    return r.fader;
}

ValueMap PlaybackEngine::rawValues(const Runtime& r, double now) const {
    double t = r.paused ? r.pausedAt : now;
    if (r.cfg.faderMode == FaderMode::Crossfade && r.crossfadeArmed) {
        auto it = sequences_.find(r.cfg.sequenceId);
        if (it == sequences_.end()) return {};
        ValueMap a = r.crossfadeFromIndex >= 0
                         ? it->second.trackedValues(static_cast<std::size_t>(r.crossfadeFromIndex))
                         : ValueMap{};
        ValueMap b = it->second.trackedValues(static_cast<std::size_t>(r.crossfadeToIndex));
        Curve curve = it->second.cues[static_cast<std::size_t>(r.crossfadeToIndex)].timing.curveIn;
        return blendMaps(a, b, r.crossfadeProgress, curve);
    }
    if (r.state == ExecState::Off && !r.flash && !r.swap && r.tempDirection == 0 &&
        r.tempLevel <= kEps)
        return {};
    if (r.state == ExecState::Releasing) {
        CueTiming timing;
        timing.fadeOut = r.releaseDuration;
        timing.curveOut = r.releaseCurve;
        return interpolate(r.fromValues, {}, r.releaseStart, timing, t);
    }
    double end = r.transitionStart;
    auto consider = [&](double delay, double fade) {
        end = std::max(end, r.transitionStart + nonNeg(delay) + nonNeg(fade));
    };
    consider(r.transitionTiming.delayIn, r.transitionTiming.fadeIn);
    consider(r.transitionTiming.delayOut, r.transitionTiming.fadeOut);
    for (auto& [cls, c] : r.transitionTiming.perClass) {
        (void)cls;
        consider(c.delayIn.value_or(r.transitionTiming.delayIn),
                 c.fadeIn.value_or(r.transitionTiming.fadeIn));
        consider(c.delayOut.value_or(r.transitionTiming.delayOut),
                 c.fadeOut.value_or(r.transitionTiming.fadeOut));
    }
    if (t >= end) return r.targetValues;
    return interpolate(r.fromValues, r.targetValues, r.transitionStart,
                       r.transitionTiming, t);
}

namespace {
// Post-fader contribution of one executor.
ValueMap scaledValues(const ValueMap& raw, double level, FaderMode mode,
                      bool tempBlending, const ValueMap& tempFrom, double tempFactor) {
    if (tempBlending) return blendMaps(tempFrom, raw, tempFactor, Curve::linear());
    ValueMap out = raw;
    if (mode == FaderMode::Master || mode == FaderMode::Temp)
        for (auto& [k, v] : out)
            if (v.cls == AttrClass::Intensity) v.value = clamp01(v.value * level);
    return out;
}
}  // namespace

// ---------------------------------------------------------------- structure
Status PlaybackEngine::addSequence(Sequence sequence) {
    if (sequence.id <= 0) return Status::fail("sequence id must be > 0");
    if (auto s = checkChase(sequence.chase); !s) return s;
    std::set<double> seen;
    for (auto& cue : sequence.cues) {
        if (!finite(cue.number) || cue.number <= 0)
            return Status::fail("cue number must be > 0");
        if (!seen.insert(cue.number).second)
            return Status::fail("duplicate cue number " + fmt(cue.number));
        if (auto s = checkTiming(cue.timing); !s) return s;
        for (auto& [k, v] : cue.values) {
            (void)k;
            if (!finite(v.value)) return Status::fail("cue value is not finite");
            v.value = clamp01(v.value);
        }
    }
    std::sort(sequence.cues.begin(), sequence.cues.end(),
              [](const Cue& a, const Cue& b) { return a.number < b.number; });
    sequences_[sequence.id] = std::move(sequence);
    return Status::success();
}
Status PlaybackEngine::removeSequence(int id) {
    if (!sequences_.count(id)) return Status::fail("no such sequence");
    for (auto& [eid, r] : execs_)
        if (r.cfg.sequenceId == id && isOn(r))
            return Status::fail("sequence is playing on an executor");
    sequences_.erase(id);
    return Status::success();
}
const Sequence* PlaybackEngine::sequence(int id) const {
    auto it = sequences_.find(id);
    return it == sequences_.end() ? nullptr : &it->second;
}
std::vector<int> PlaybackEngine::sequenceIds() const {
    std::vector<int> out;
    for (auto& [id, s] : sequences_) { (void)s; out.push_back(id); }
    return out;
}
Status PlaybackEngine::addCue(int sequenceId, Cue cue) {
    auto it = sequences_.find(sequenceId);
    if (it == sequences_.end()) return Status::fail("no such sequence");
    if (!finite(cue.number) || cue.number <= 0) return Status::fail("cue number must be > 0");
    if (auto s = checkTiming(cue.timing); !s) return s;
    for (auto& [k, v] : cue.values) {
        (void)k;
        if (!finite(v.value)) return Status::fail("cue value is not finite");
        v.value = clamp01(v.value);
    }
    auto& cues = it->second.cues;
    for (auto& c : cues) if (std::abs(c.number - cue.number) < 1e-9) { c = std::move(cue); return Status::success(); }
    cues.push_back(std::move(cue));
    std::sort(cues.begin(), cues.end(),
              [](const Cue& a, const Cue& b) { return a.number < b.number; });
    return Status::success();
}
Status PlaybackEngine::removeCue(int sequenceId, double number) {
    auto it = sequences_.find(sequenceId);
    if (it == sequences_.end()) return Status::fail("no such sequence");
    auto& cues = it->second.cues;
    for (std::size_t i = 0; i < cues.size(); ++i)
        if (std::abs(cues[i].number - number) < 1e-9) {
            cues.erase(cues.begin() + static_cast<long>(i));
            return Status::success();
        }
    return Status::fail("no such cue");
}

Status PlaybackEngine::addPage(Page page) {
    if (page.number <= 0) return Status::fail("page number must be > 0");
    pages_[page.number] = std::move(page);
    return Status::success();
}
Status PlaybackEngine::removePage(int number) {
    if (!pages_.count(number)) return Status::fail("no such page");
    if (number == currentPage_) return Status::fail("cannot remove the current page");
    for (auto& [id, r] : execs_)
        if (id.page == number && isOn(r)) return Status::fail("page has active executors");
    for (auto it = execs_.begin(); it != execs_.end();)
        it = it->first.page == number ? execs_.erase(it) : std::next(it);
    pages_.erase(number);
    return Status::success();
}
Status PlaybackEngine::copyPage(int from, int to, bool overwrite) {
    if (!pages_.count(from)) return Status::fail("no such source page");
    if (to <= 0) return Status::fail("page number must be > 0");
    std::vector<ExecutorConfig> copies;
    for (auto& [id, r] : execs_) if (id.page == from) copies.push_back(r.cfg);
    if (!overwrite)
        for (auto& c : copies)
            if (execs_.count({to, c.id.slot}))
                return Status::fail("destination slot occupied (use overwrite)");
    if (!pages_.count(to)) pages_[to] = Page{to, "Page " + std::to_string(to)};
    for (auto c : copies) { c.id.page = to; assign(c); }
    return Status::success();
}
std::vector<Page> PlaybackEngine::pages() const {
    std::vector<Page> out;
    for (auto& [n, p] : pages_) { (void)n; out.push_back(p); }
    return out;
}
Status PlaybackEngine::setPage(int number, double now, PageChangeMode mode) {
    if (!pages_.count(number)) return Status::fail("no such page");
    if (number == currentPage_) return Status::success();
    int old = currentPage_;
    currentPage_ = number;
    for (auto& [id, r] : execs_) {
        if (id.page == number) {
            // Surface faders keep the old page's physical positions.
            const Runtime* prev = find({old, id.slot});
            if (prev) r.physicalFader = prev->physicalFader;
            r.pickupArmed = std::abs(r.physicalFader - r.fader) > 0.01;
            r.pickupFromPhysical = r.physicalFader;
            r.pickupFromLogical = r.fader;
        } else if (mode != PageChangeMode::KeepActive && !r.cfg.fixed && isOn(r)) {
            if (mode == PageChangeMode::FadeNonFixed)
                beginRelease(r, now, ReleaseMode::Fade, std::max(0.1, r.cfg.releaseFade));
            else
                beginRelease(r, now, r.cfg.releaseMode, -1);
        }
    }
    return Status::success();
}
Status PlaybackEngine::nextPage(double now, PageChangeMode mode) {
    auto it = pages_.upper_bound(currentPage_);
    return setPage(it == pages_.end() ? pages_.begin()->first : it->first, now, mode);
}
Status PlaybackEngine::prevPage(double now, PageChangeMode mode) {
    auto it = pages_.lower_bound(currentPage_);
    if (it == pages_.begin()) it = pages_.end();
    --it;
    return setPage(it->first, now, mode);
}

Status PlaybackEngine::assign(ExecutorConfig config) {
    if (config.id.page <= 0 || config.id.slot <= 0)
        return Status::fail("executor page and slot must be > 0");
    if (config.priority < -100 || config.priority > 100)
        return Status::fail("priority must be in [-100,100]");
    if (!finite(config.releaseFade) || config.releaseFade < 0)
        return Status::fail("releaseFade must be >= 0");
    if (config.chase) if (auto s = checkChase(*config.chase); !s) return s;
    if (!pages_.count(config.id.page))
        pages_[config.id.page] = Page{config.id.page, "Page " + std::to_string(config.id.page)};
    Runtime r;
    auto old = execs_.find(config.id);
    if (old != execs_.end() && old->second.cfg.sequenceId == config.sequenceId) {
        r = old->second;  // reconfigure in place, keep playback running
        r.cfg = std::move(config);
    } else {
        r.cfg = std::move(config);
    }
    execs_[r.cfg.id] = std::move(r);
    return Status::success();
}
Status PlaybackEngine::unassign(ExecId id, double now) {
    (void)now;
    if (!execs_.erase(id)) return Status::fail("no such executor");
    return Status::success();
}
Status PlaybackEngine::moveExecutor(ExecId from, ExecId to, bool overwrite) {
    auto it = execs_.find(from);
    if (it == execs_.end()) return Status::fail("no such executor");
    if (to.page <= 0 || to.slot <= 0) return Status::fail("page and slot must be > 0");
    if (execs_.count(to) && !overwrite) return Status::fail("destination occupied");
    Runtime r = it->second;
    execs_.erase(it);
    r.cfg.id = to;
    if (!pages_.count(to.page)) pages_[to.page] = Page{to.page, "Page " + std::to_string(to.page)};
    execs_[to] = std::move(r);
    return Status::success();
}
Status PlaybackEngine::swapExecutors(ExecId a, ExecId b) {
    auto ia = execs_.find(a), ib = execs_.find(b);
    if (ia == execs_.end() || ib == execs_.end()) return Status::fail("no such executor");
    Runtime ra = ia->second, rb = ib->second;
    ra.cfg.id = b; rb.cfg.id = a;
    execs_[a] = rb; execs_[b] = ra;
    return Status::success();
}
std::optional<ExecId> PlaybackEngine::resolveSlot(int slot) const {
    if (execs_.count({currentPage_, slot})) return ExecId{currentPage_, slot};
    for (auto& [id, r] : execs_)
        if (id.slot == slot && r.cfg.fixed) return id;
    return std::nullopt;
}

std::optional<ExecutorView> PlaybackEngine::view(ExecId id, double now) const {
    const Runtime* r = find(id);
    if (!r) return std::nullopt;
    ExecutorView v;
    v.config = r->cfg;
    v.fader = r->fader;
    v.level = levelOf(*r, now);
    v.flash = r->flash; v.swap = r->swap;
    v.chaseRunning = r->chaseRunning;
    v.paused = r->paused;
    v.rate = rateOf(*r);
    v.chaseBpm = chaseOf(*r).bpm;
    v.assertionSeq = r->assertionSeq;
    const Sequence* seq = sequence(r->cfg.sequenceId);
    if (seq && r->cueIndex >= 0 && r->cueIndex < static_cast<int>(seq->cues.size())) {
        v.currentCue = seq->cues[static_cast<std::size_t>(r->cueIndex)].number;
        int nxt = r->cueIndex + 1;
        if (nxt < static_cast<int>(seq->cues.size())) v.nextCue = seq->cues[static_cast<std::size_t>(nxt)].number;
        else if (seq->loop && !seq->cues.empty()) v.nextCue = seq->cues[0].number;
    }
    double t = r->paused ? r->pausedAt : now;
    ResolvedTiming rt = classTiming(r->transitionTiming, AttrClass::Intensity, false);
    v.fadeProgress = r->state == ExecState::Off ? 0.0
                     : r->state == ExecState::Releasing
                         ? clamp01((t - r->releaseStart) / std::max(kEps, r->releaseDuration))
                         : progressAt(r->transitionStart, rt, t);
    v.state = r->paused && isOn(*r) ? ExecState::Paused
              : r->state == ExecState::Off ? ExecState::Off
              : r->state == ExecState::Releasing ? ExecState::Releasing
              : v.fadeProgress < 1.0 ? ExecState::FadingIn : ExecState::Active;
    return v;
}
std::vector<ExecutorView> PlaybackEngine::views(double now) const {
    std::vector<ExecutorView> out;
    for (auto& [id, r] : execs_) { (void)r; if (auto v = view(id, now)) out.push_back(*v); }
    return out;
}

// ---------------------------------------------------------------- transport
void PlaybackEngine::armFollow(Runtime& r, double now) {
    r.followDeadline = -1.0;
    const Sequence* seq = sequence(r.cfg.sequenceId);
    if (!seq || r.cueIndex < 0 || r.cueIndex >= static_cast<int>(seq->cues.size())) return;
    const Cue& cue = seq->cues[static_cast<std::size_t>(r.cueIndex)];
    if (cue.timing.trigger != TriggerMode::Follow || cue.timing.followTime < 0) return;
    double rate = std::max(0.01, rateOf(r));
    ResolvedTiming rt = classTiming(r.transitionTiming, AttrClass::Intensity, false);
    (void)now;
    r.followDeadline = r.transitionStart + rt.delay + rt.fade + cue.timing.followTime / rate;
}

void PlaybackEngine::startTransition(Runtime& r, int cueIndex, double now,
                                     double fadeOverride, const CueTiming* timingOverride) {
    const Sequence* seq = sequence(r.cfg.sequenceId);
    if (!seq || cueIndex < 0 || cueIndex >= static_cast<int>(seq->cues.size())) return;
    r.fromValues = rawValues(r, now);
    r.targetValues = seq->trackedValues(static_cast<std::size_t>(cueIndex));
    r.cueIndex = cueIndex;
    r.state = ExecState::Active;
    r.releasing = false;
    r.releasePendingFaderZero = false;
    r.crossfadeArmed = false;
    r.transitionStart = now;
    CueTiming timing = timingOverride ? *timingOverride
                                      : seq->cues[static_cast<std::size_t>(cueIndex)].timing;
    double fade = fadeOverride >= 0 ? fadeOverride
                  : (!timingOverride && r.cfg.defaultFade >= 0) ? r.cfg.defaultFade : -1.0;
    if (fade >= 0) {
        timing.fadeIn = fade;
        for (auto& [cls, c] : timing.perClass) { (void)cls; c.fadeIn.reset(); }
    }
    double rate = std::max(0.01, rateOf(r));
    timing.delayIn /= rate; timing.fadeIn /= rate;
    timing.delayOut /= rate; timing.fadeOut /= rate;
    for (auto& [cls, c] : timing.perClass) {
        (void)cls;
        if (c.delayIn) *c.delayIn /= rate;
        if (c.fadeIn) *c.fadeIn /= rate;
        if (c.delayOut) *c.delayOut /= rate;
        if (c.fadeOut) *c.fadeOut /= rate;
    }
    r.transitionTiming = timing;
    bump(r);
    armFollow(r, now);
}

Status PlaybackEngine::startPlayback(Runtime& r, double now) {
    const Sequence* seq = sequence(r.cfg.sequenceId);
    if (!seq) return Status::fail("executor has no sequence assigned");
    if (seq->cues.empty()) return Status::fail("sequence has no cues");
    // Exclusive group: release unprotected peers first.
    if (r.cfg.exclusiveGroup != 0)
        for (auto& [id, peer] : execs_)
            if (!(id == r.cfg.id) && peer.cfg.exclusiveGroup == r.cfg.exclusiveGroup &&
                !peer.cfg.killProtect && isOn(peer))
                beginRelease(peer, now, peer.cfg.releaseMode, -1);
    ChaseConfig chase = chaseOf(r);
    int first = (chase.enabled && chase.direction == ChaseDirection::Reverse)
                    ? static_cast<int>(seq->cues.size()) - 1 : 0;
    startTransition(r, first, now, -1, nullptr);
    r.chaseStepsDone = 0;
    r.chaseDirectionSign = 1;
    r.chaseRng = chase.seed ? chase.seed : 1;
    r.lastTimecode = -1.0;
    if (chase.enabled && chase.startOnGo) {
        r.chaseRunning = true;
        double step = chase.stepSeconds();
        double rate = rateOf(r);
        r.chaseNextStep = (step > 0 && rate > kEps) ? now + step / rate : now + 1e9;
    }
    return Status::success();
}

Status PlaybackEngine::go(ExecId id, double now) { return go(id, now, -1.0); }
Status PlaybackEngine::go(ExecId id, double now, double fadeOverride) {
    Runtime* r = nullptr;
    if (auto s = requireExec(id, r); !s) return s;
    const Sequence* seq = sequence(r->cfg.sequenceId);
    if (!seq) return Status::fail("executor has no sequence assigned");
    if (seq->cues.empty()) return Status::fail("sequence has no cues");
    if (r->cfg.faderMode == FaderMode::Crossfade && r->crossfadeArmed) {
        // GO completes an armed manual crossfade immediately.
        r->fader = 1.0; r->physicalFader = 1.0;
        return setFader(id, 1.0, now);
    }
    if (!isOn(*r) || r->cueIndex < 0) return startPlayback(*r, now);
    ChaseConfig chase = chaseOf(*r);
    if (chase.enabled && r->chaseRunning) {  // GO = manual chase step
        chaseAdvance(*r, now, true);
        double step = chase.stepSeconds(), rate = rateOf(*r);
        r->chaseNextStep = (step > 0 && rate > kEps) ? now + step / rate : now + 1e9;
        return Status::success();
    }
    int next = r->cueIndex + 1;
    if (next >= static_cast<int>(seq->cues.size())) {
        if (seq->loop || r->cfg.restartOnGoAtEnd) next = 0;
        else return Status::fail("already at last cue");
    }
    if (r->cfg.faderMode == FaderMode::Crossfade) {
        r->crossfadeArmed = true;
        r->crossfadeFromIndex = r->cueIndex;
        r->crossfadeToIndex = next;
        r->crossfadeProgress = 0.0;
        r->fader = 0.0; r->physicalFader = 0.0;
        bump(*r);
        return Status::success();
    }
    startTransition(*r, next, now, fadeOverride, nullptr);
    return Status::success();
}
Status PlaybackEngine::goBack(ExecId id, double now, double fadeOverride) {
    Runtime* r = nullptr;
    if (auto s = requireExec(id, r); !s) return s;
    if (!isOn(*r) || r->cueIndex < 0) return Status::fail("executor is not playing");
    if (r->cueIndex == 0) { beginRelease(*r, now, r->cfg.releaseMode, -1); return Status::success(); }
    startTransition(*r, r->cueIndex - 1, now, fadeOverride, nullptr);
    return Status::success();
}
Status PlaybackEngine::gotoCue(ExecId id, double cueNumber, double now, double fadeOverride) {
    Runtime* r = nullptr;
    if (auto s = requireExec(id, r); !s) return s;
    const Sequence* seq = sequence(r->cfg.sequenceId);
    if (!seq) return Status::fail("executor has no sequence assigned");
    for (std::size_t i = 0; i < seq->cues.size(); ++i)
        if (std::abs(seq->cues[i].number - cueNumber) < 1e-9) {
            if (!isOn(*r) && r->cfg.exclusiveGroup != 0) {
                // reuse exclusive-group release from startPlayback path
                for (auto& [pid, peer] : execs_)
                    if (!(pid == id) && peer.cfg.exclusiveGroup == r->cfg.exclusiveGroup &&
                        !peer.cfg.killProtect && isOn(peer))
                        beginRelease(peer, now, peer.cfg.releaseMode, -1);
            }
            startTransition(*r, static_cast<int>(i), now, fadeOverride, nullptr);
            return Status::success();
        }
    return Status::fail("no cue " + fmt(cueNumber) + " in sequence");
}
Status PlaybackEngine::assertCue(ExecId id, double now) {
    (void)now;
    Runtime* r = nullptr;
    if (auto s = requireExec(id, r); !s) return s;
    if (!isOn(*r)) return Status::fail("executor is not playing");
    bump(*r);
    return Status::success();
}

void PlaybackEngine::finishRelease(Runtime& r) {
    r.state = ExecState::Off;
    r.releasing = false;
    r.cueIndex = -1;
    r.chaseRunning = false;
    r.flash = r.swap = false;
    r.flashStarted = r.tempStarted = false;
    r.tempLevel = 0.0; r.tempDirection = 0;
    r.crossfadeArmed = false;
    r.followDeadline = -1.0;
    r.releasePendingFaderZero = false;
    r.fromValues.clear(); r.targetValues.clear();
}
void PlaybackEngine::beginRelease(Runtime& r, double now, ReleaseMode mode, double fade,
                                  double levelOverride) {
    if (!isOn(r)) { finishRelease(r); return; }
    if (mode == ReleaseMode::FaderZero && r.fader > 0.001 &&
        r.cfg.faderMode == FaderMode::Master) {
        r.releasePendingFaderZero = true;
        return;
    }
    double duration = 0.0;
    Curve curve;
    if (mode == ReleaseMode::Fade || mode == ReleaseMode::FaderZero) {
        duration = fade >= 0 ? fade : r.cfg.releaseFade;
    } else if (mode == ReleaseMode::CueTiming) {
        const Sequence* seq = sequence(r.cfg.sequenceId);
        if (seq && r.cueIndex >= 0 && r.cueIndex < static_cast<int>(seq->cues.size())) {
            const CueTiming& t = seq->cues[static_cast<std::size_t>(r.cueIndex)].timing;
            ResolvedTiming rt = classTiming(t, AttrClass::Intensity, true);
            duration = rt.delay + rt.fade;
            curve = rt.curve;
        } else duration = r.cfg.releaseFade;
        if (fade >= 0) duration = fade;
    }
    r.releaseLevel = levelOverride >= 0 ? levelOverride : levelOf(r, now);
    r.fromValues = rawValues(r, now);
    r.targetValues.clear();
    r.state = ExecState::Releasing;
    r.releasing = true;
    r.chaseRunning = false;
    r.followDeadline = -1.0;
    r.releaseStart = now;
    r.releaseDuration = nonNeg(duration);
    r.releaseCurve = curve;
    if (r.releaseDuration <= kEps) finishRelease(r);
}
Status PlaybackEngine::release(ExecId id, double now) {
    Runtime* r = nullptr;
    if (auto s = requireExec(id, r); !s) return s;
    beginRelease(*r, now, r->cfg.releaseMode, -1);
    return Status::success();
}
Status PlaybackEngine::release(ExecId id, double now, ReleaseMode mode, double fade) {
    Runtime* r = nullptr;
    if (auto s = requireExec(id, r); !s) return s;
    beginRelease(*r, now, mode, fade);
    return Status::success();
}
int PlaybackEngine::releaseAll(double now, const ReleaseAllOptions& opts) {
    int n = 0;
    for (auto& [id, r] : execs_) {
        (void)id;
        if (!isOn(r)) continue;
        if (r.cfg.fixed && !opts.includeFixed) continue;
        if (r.cfg.killProtect && !opts.includeProtected) continue;
        if (r.cfg.priority > opts.maxPriority) continue;
        beginRelease(r, now, opts.mode.value_or(r.cfg.releaseMode), opts.fade);
        ++n;
    }
    return n;
}
Status PlaybackEngine::killOthers(ExecId id, double now) {
    Runtime* self = nullptr;
    if (auto s = requireExec(id, self); !s) return s;
    for (auto& [pid, peer] : execs_)
        if (!(pid == id) && !peer.cfg.killProtect && isOn(peer) &&
            peer.cfg.priority <= self->cfg.priority)
            beginRelease(peer, now, peer.cfg.releaseMode, -1);
    return Status::success();
}
Status PlaybackEngine::pause(ExecId id, double now, bool paused) {
    Runtime* r = nullptr;
    if (auto s = requireExec(id, r); !s) return s;
    if (paused && !r->paused) { r->paused = true; r->pausedAt = now; }
    else if (!paused && r->paused) {
        double shift = now - r->pausedAt;
        r->paused = false;
        r->transitionStart += shift;
        r->releaseStart += shift;
        r->tempStamp += shift;
        if (r->followDeadline > 0) r->followDeadline += shift;
        if (r->chaseRunning) r->chaseNextStep += shift;
    }
    return Status::success();
}
void PlaybackEngine::pauseAll(double now, bool paused) {
    for (auto& [id, r] : execs_) { (void)r; pause(id, now, paused); }
}

Status PlaybackEngine::setFlash(ExecId id, bool on, double now) {
    Runtime* r = nullptr;
    if (auto s = requireExec(id, r); !s) return s;
    if (on && !r->flash) {
        if (!isOn(*r)) {
            const Sequence* seq = sequence(r->cfg.sequenceId);
            if (!seq || seq->cues.empty()) return Status::fail("nothing to flash");
            r->cueIndex = 0;
            r->targetValues = seq->trackedValues(0);
            r->fromValues = r->targetValues;
            r->transitionStart = now;
            r->transitionTiming = CueTiming{};
            r->flashStarted = true;
        }
        bump(*r);
    }
    r->flash = on;
    if (!on && r->flashStarted && r->state == ExecState::Off && !r->swap) {
        r->flashStarted = false;
        r->cueIndex = -1;
        r->fromValues.clear(); r->targetValues.clear();
    }
    return Status::success();
}
Status PlaybackEngine::setSwap(ExecId id, bool on, double now) {
    Runtime* r = nullptr;
    if (auto s = requireExec(id, r); !s) return s;
    if (on && !r->swap) {
        if (!isOn(*r)) {
            if (auto st = setFlash(id, true, now); !st) return st;
            r->flash = false;  // swap carries its own level
        }
        bump(*r);
    }
    r->swap = on;
    if (!on && r->flashStarted && r->state == ExecState::Off && !r->flash) {
        r->flashStarted = false;
        r->cueIndex = -1;
        r->fromValues.clear(); r->targetValues.clear();
    }
    return Status::success();
}
Status PlaybackEngine::setTemp(ExecId id, bool held, double now) {
    Runtime* r = nullptr;
    if (auto s = requireExec(id, r); !s) return s;
    double current = tempLevelAt(*r, now);
    if (held) {
        if (!isOn(*r)) {
            if (auto st = startPlayback(*r, now); !st) return st;
            r->tempStarted = true;
            r->tempFrom.clear();
            // Temp owns the fade: snap the cue, blend by temp level.
            r->fromValues = r->targetValues;
            r->transitionTiming = CueTiming{};
        } else if (r->tempDirection <= 0 && current <= kEps) {
            r->tempFrom = rawValues(*r, now);
        }
        bump(*r);
    }
    r->tempLevel = current;
    r->tempStamp = now;
    r->tempDirection = held ? 1 : -1;
    if (!held && current <= kEps) r->tempDirection = 0;
    return Status::success();
}

Status PlaybackEngine::setFader(ExecId id, double value01, double now) {
    Runtime* r = nullptr;
    if (auto s = requireExec(id, r); !s) return s;
    if (!finite(value01)) return Status::fail("fader value is not finite");
    double v = clamp01(value01);
    double old = r->fader;
    r->fader = v;
    r->physicalFader = v;
    r->pickupArmed = false;
    switch (r->cfg.faderMode) {
        case FaderMode::GrandMaster:
            grandMaster_ = v;
            return Status::success();
        case FaderMode::Inhibit:
            return Status::success();
        case FaderMode::Crossfade: {
            if (!isOn(*r)) {
                if (v <= kEps) return Status::success();
                if (auto st = startPlayback(*r, now); !st) return st;
                r->fader = v; r->physicalFader = v;
            }
            if (!r->crossfadeArmed) {
                const Sequence* seq = sequence(r->cfg.sequenceId);
                if (!seq) return Status::fail("executor has no sequence assigned");
                int next = r->cueIndex + 1;
                if (next >= static_cast<int>(seq->cues.size())) {
                    if (seq->loop) next = 0;
                    else return Status::fail("already at last cue");
                }
                r->crossfadeArmed = true;
                r->crossfadeFromIndex = r->cueIndex;
                r->crossfadeToIndex = next;
                bump(*r);
            }
            r->crossfadeProgress = v;
            if (v >= 1.0 - kEps) {
                int to = r->crossfadeToIndex;
                r->crossfadeArmed = false;
                r->crossfadeProgress = 0.0;
                r->fader = 0.0; r->physicalFader = 0.0;
                startTransition(*r, to, now, 0.0, nullptr);
                r->fromValues = r->targetValues;  // already there manually
            }
            return Status::success();
        }
        case FaderMode::Speed:
        case FaderMode::Rate:
            if (isOn(*r) && r->chaseRunning) {  // reschedule at the new rate
                ChaseConfig chase = chaseOf(*r);
                double step = chase.stepSeconds(), rate = rateOf(*r);
                r->chaseNextStep = (step > 0 && rate > kEps) ? now + step / rate : now + 1e9;
            }
            return Status::success();
        case FaderMode::Master:
        case FaderMode::Temp:
            if (v > kEps && !isOn(*r) && r->cfg.autoStart) {
                if (auto st = startPlayback(*r, now); !st) return st;
                r->fader = v; r->physicalFader = v;
                if (r->cfg.faderMode == FaderMode::Temp) {
                    r->tempFrom.clear();
                    r->fromValues = r->targetValues;
                    r->transitionTiming = CueTiming{};
                }
            } else if (v <= kEps && isOn(*r)) {
                double lvl = std::max(old, tempLevelAt(*r, now));
                if (r->releasePendingFaderZero)
                    beginRelease(*r, now, ReleaseMode::Fade, -1, lvl);
                else if (r->cfg.autoStop)
                    beginRelease(*r, now, ReleaseMode::Fade, -1, lvl);
            }
            return Status::success();
    }
    return Status::success();
}

Status PlaybackEngine::setFaderPhysical(ExecId id, double value01, double now) {
    Runtime* r = nullptr;
    if (auto s = requireExec(id, r); !s) return s;
    if (!finite(value01)) return Status::fail("fader value is not finite");
    double v = clamp01(value01);
    if (!r->pickupArmed || r->cfg.pickup == PickupMode::Jump)
        return setFader(id, v, now);
    double prevPhysical = r->physicalFader;
    r->physicalFader = v;
    if (r->cfg.pickup == PickupMode::Pickup) {
        bool crossed = (prevPhysical - r->fader) * (v - r->fader) <= 0 ||
                       std::abs(v - r->fader) <= 0.02;
        if (!crossed) return Status::success();  // not caught yet: no jump
        r->pickupArmed = false;
        return setFader(id, v, now);
    }
    // Scale: remaining travel maps onto remaining logical range.
    double logical;
    if (v >= r->pickupFromPhysical) {
        double denom = 1.0 - r->pickupFromPhysical;
        logical = denom <= kEps ? 1.0
                  : r->pickupFromLogical +
                        (v - r->pickupFromPhysical) / denom * (1.0 - r->pickupFromLogical);
    } else {
        double denom = r->pickupFromPhysical;
        logical = denom <= kEps ? 0.0
                  : r->pickupFromLogical * (v / denom);
    }
    if (v <= kEps || v >= 1.0 - kEps) r->pickupArmed = false;
    double physical = v;
    Status st = setFader(id, clamp01(logical), now);
    r->physicalFader = physical;  // setFader synced it; restore surface pos
    if (v > kEps && v < 1.0 - kEps) r->pickupArmed = true;
    return st;
}

Status PlaybackEngine::button(ExecId id, bool pressed, double now) {
    Runtime* r = nullptr;
    if (auto s = requireExec(id, r); !s) return s;
    switch (r->cfg.buttonMode) {
        case ButtonMode::Go: return pressed ? go(id, now) : Status::success();
        case ButtonMode::GoBack: return pressed ? goBack(id, now) : Status::success();
        case ButtonMode::Release: return pressed ? release(id, now) : Status::success();
        case ButtonMode::KillOthers: return pressed ? killOthers(id, now) : Status::success();
        case ButtonMode::Tap: return pressed ? tap(id, now) : Status::success();
        case ButtonMode::Flash: return setFlash(id, pressed, now);
        case ButtonMode::Swap: return setSwap(id, pressed, now);
        case ButtonMode::Temp: return setTemp(id, pressed, now);
        case ButtonMode::Pause:
            return pressed ? pause(id, now, !r->paused) : Status::success();
        case ButtonMode::Toggle:
            if (!pressed) return Status::success();
            if (isOn(*r)) {
                double lvl = levelOf(*r, now);
                r->fader = 0.0; r->physicalFader = 0.0;
                beginRelease(*r, now, r->cfg.releaseMode, -1, lvl);
                return Status::success();
            }
            r->fader = 1.0; r->physicalFader = 1.0;
            return startPlayback(*r, now);
    }
    return Status::success();
}

// ---------------------------------------------------------------- chase/tap
void PlaybackEngine::chaseAdvance(Runtime& r, double now, bool manual) {
    const Sequence* seq = sequence(r.cfg.sequenceId);
    if (!seq || seq->cues.empty()) return;
    ChaseConfig chase = chaseOf(r);
    int n = static_cast<int>(seq->cues.size());
    if (chase.oneShot && !manual) {
        int limit = (chase.direction == ChaseDirection::Forward ||
                     chase.direction == ChaseDirection::Reverse) ? n - 1 : n;
        if (r.chaseStepsDone >= limit) {
            r.chaseRunning = false;
            beginRelease(r, now, ReleaseMode::Fade,
                         chase.stepSeconds() * chase.fadeRatio);
            return;
        }
    }
    int next = r.cueIndex;
    switch (chase.direction) {
        case ChaseDirection::Forward: next = (r.cueIndex + 1) % n; break;
        case ChaseDirection::Reverse: next = (r.cueIndex - 1 + n) % n; break;
        case ChaseDirection::Bounce:
            if (n == 1) next = 0;
            else {
                next = r.cueIndex + r.chaseDirectionSign;
                if (next >= n) { r.chaseDirectionSign = -1; next = n - 2; }
                if (next < 0) { r.chaseDirectionSign = 1; next = 1; }
            }
            break;
        case ChaseDirection::Random:
            if (n == 1) next = 0;
            else {
                do {
                    r.chaseRng = r.chaseRng * 1664525u + 1013904223u;
                    next = static_cast<int>((r.chaseRng >> 16) % static_cast<std::uint32_t>(n));
                } while (next == r.cueIndex);
            }
            break;
    }
    ++r.chaseStepsDone;
    CueTiming timing;
    timing.fadeIn = chase.stepSeconds() * chase.fadeRatio;  // startTransition divides by rate
    timing.curveIn = chase.curve;
    timing.curveOut = chase.curve;
    timing.fadeOut = timing.fadeIn;
    startTransition(r, next, now, -1, &timing);
    r.followDeadline = -1.0;  // chase owns advancement
}
Status PlaybackEngine::setChaseRunning(ExecId id, bool running, double now) {
    Runtime* r = nullptr;
    if (auto s = requireExec(id, r); !s) return s;
    if (!running) { r->chaseRunning = false; return Status::success(); }
    if (!isOn(*r)) if (auto st = startPlayback(*r, now); !st) return st;
    ChaseConfig chase = chaseOf(*r);
    if (!chase.enabled) return Status::fail("chase is not enabled for this executor");
    r->chaseRunning = true;
    double step = chase.stepSeconds(), rate = rateOf(*r);
    r->chaseNextStep = (step > 0 && rate > kEps) ? now + step / rate : now + 1e9;
    return Status::success();
}
Status PlaybackEngine::chaseStep(ExecId id, double now) {
    Runtime* r = nullptr;
    if (auto s = requireExec(id, r); !s) return s;
    if (!isOn(*r)) return Status::fail("executor is not playing");
    chaseAdvance(*r, now, true);
    if (r->chaseRunning) {
        ChaseConfig chase = chaseOf(*r);
        double step = chase.stepSeconds(), rate = rateOf(*r);
        r->chaseNextStep = (step > 0 && rate > kEps) ? now + step / rate : now + 1e9;
    }
    return Status::success();
}
Status PlaybackEngine::tap(ExecId id, double now) {
    Runtime* r = nullptr;
    if (auto s = requireExec(id, r); !s) return s;
    r->tap.tap(now);
    double bpm = r->tap.bpm();
    if (bpm > 0) {
        ChaseConfig chase = chaseOf(*r);
        chase.enabled = true;
        chase.bpm = bpm;
        r->chaseOverride = chase;
        if (r->chaseRunning) {  // align the step grid to the tap
            double step = chase.stepSeconds(), rate = rateOf(*r);
            r->chaseNextStep = (step > 0 && rate > kEps) ? now + step / rate : now + 1e9;
        }
    }
    return Status::success();
}
Status PlaybackEngine::setChaseBpm(ExecId id, double bpm, double now) {
    Runtime* r = nullptr;
    if (auto s = requireExec(id, r); !s) return s;
    if (!finite(bpm) || bpm <= 0) return Status::fail("bpm must be > 0");
    ChaseConfig chase = chaseOf(*r);
    chase.enabled = true;
    chase.bpm = bpm;
    r->chaseOverride = chase;
    if (r->chaseRunning) {
        double step = chase.stepSeconds(), rate = rateOf(*r);
        r->chaseNextStep = (step > 0 && rate > kEps) ? now + step / rate : now + 1e9;
    }
    return Status::success();
}
void PlaybackEngine::tapGlobal(double now) {
    tap_.tap(now);
    if (tap_.bpm() > 0) syncBeat(now, tap_.bpm());
}
void PlaybackEngine::syncBeat(double now, double bpm) {
    if (!finite(bpm) || bpm <= 0) return;
    for (auto& [id, r] : execs_) {
        (void)id;
        if (!r.chaseRunning || r.paused) continue;
        ChaseConfig chase = chaseOf(r);
        chase.bpm = bpm;
        r.chaseOverride = chase;
        double step = chase.stepSeconds(), rate = rateOf(r);
        r.chaseNextStep = (step > 0 && rate > kEps) ? now + step / rate : now + 1e9;
    }
}
void PlaybackEngine::setGlobalRate(double rate) {
    if (finite(rate)) globalRate_ = std::clamp(rate, 0.05, 8.0);
}

// ---------------------------------------------------------------- masters
void PlaybackEngine::setGrandMaster(double v01) { grandMaster_ = clamp01(v01); }
void PlaybackEngine::setBlackout(bool on, double now, double fade) {
    blackoutFrom_ = blackoutLevel(now);
    blackoutOn_ = on;
    blackoutStart_ = now;
    blackoutFade_ = nonNeg(fade);
}
double PlaybackEngine::blackoutLevel(double now) const {
    double target = blackoutOn_ ? 1.0 : 0.0;
    if (blackoutFade_ <= kEps) return target;
    double p = clamp01((now - blackoutStart_) / blackoutFade_);
    return blackoutFrom_ + (target - blackoutFrom_) * p;
}

void PlaybackEngine::tickTimecode(double timecodeSec, double now) {
    if (!finite(timecodeSec)) return;
    for (auto& [id, r] : execs_) {
        if (!isOn(r) || r.paused) continue;
        const Sequence* seq = sequence(r.cfg.sequenceId);
        if (!seq) continue;
        if (timecodeSec < r.lastTimecode) { r.lastTimecode = timecodeSec; continue; }
        const Cue* due = nullptr;
        for (auto& cue : seq->cues)
            if (cue.timing.trigger == TriggerMode::Timecode &&
                cue.timing.timecodeSec <= timecodeSec &&
                cue.timing.timecodeSec > r.lastTimecode)
                if (!due || cue.timing.timecodeSec > due->timing.timecodeSec) due = &cue;
        r.lastTimecode = timecodeSec;
        if (due && (r.cueIndex < 0 ||
                    std::abs(seq->cues[static_cast<std::size_t>(r.cueIndex)].number - due->number) > 1e-9))
            gotoCue(id, due->number, now);
    }
}

void PlaybackEngine::tick(double now) {
    lastTick_ = now;
    for (auto& [id, r] : execs_) {
        (void)id;
        if (r.paused) continue;
        // Temp ramp completion.
        if (r.tempDirection != 0) {
            double lvl = tempLevelAt(r, now);
            if ((r.tempDirection > 0 && lvl >= 1.0) || (r.tempDirection < 0 && lvl <= 0.0)) {
                r.tempLevel = lvl;
                r.tempStamp = now;
                int dir = r.tempDirection;
                r.tempDirection = 0;
                if (dir < 0 && r.tempStarted && r.fader <= kEps &&
                    r.state == ExecState::Active) {
                    r.tempStarted = false;
                    finishRelease(r);
                    continue;
                }
            }
        }
        if (r.state == ExecState::Releasing &&
            now >= r.releaseStart + r.releaseDuration) {
            finishRelease(r);
            continue;
        }
        if (!isOn(r)) continue;
        // Chase steps (catch up, bounded).
        int guard = 0;
        while (r.chaseRunning && r.chaseNextStep <= now && guard++ < 1000) {
            double at = r.chaseNextStep;
            chaseAdvance(r, at, false);
            if (!r.chaseRunning) break;
            ChaseConfig chase = chaseOf(r);
            double step = chase.stepSeconds(), rate = rateOf(r);
            if (step <= 0 || rate <= kEps) { r.chaseNextStep = now + 1e9; break; }
            r.chaseNextStep = at + step / rate;
        }
        // Follow cues (loop: zero-time follows chain within one tick).
        int followGuard = 0;
        while (r.followDeadline > 0 && now >= r.followDeadline && !r.chaseRunning &&
               followGuard++ < 100) {
            double at = r.followDeadline;
            r.followDeadline = -1.0;
            const Sequence* seq = sequence(r.cfg.sequenceId);
            if (seq && r.cueIndex >= 0) {
                int next = r.cueIndex + 1;
                if (next < static_cast<int>(seq->cues.size()))
                    startTransition(r, next, at, -1, nullptr);
                else if (seq->loop && !seq->cues.empty())
                    startTransition(r, 0, at, -1, nullptr);
                // else: hold on the last cue
            }
        }
    }
}

// ------------------------------------------------------------- arbitration
std::map<ParamId, std::vector<PlaybackEngine::Cand>>
PlaybackEngine::collect(double now) const {
    std::map<ParamId, std::vector<Cand>> out;
    for (auto& [id, r] : execs_) {
        (void)id;
        if (!isOn(r)) continue;
        if (r.cfg.faderMode == FaderMode::Inhibit ||
            r.cfg.faderMode == FaderMode::GrandMaster) continue;
        ValueMap raw = rawValues(r, now);
        double lvl = levelOf(r, now);
        bool tempBlending = (r.cfg.faderMode == FaderMode::Temp && isOn(r)) ||
                            r.tempDirection != 0 || r.tempLevel > kEps;
        double tempFactor = r.cfg.faderMode == FaderMode::Temp
                                ? std::max(r.fader, tempLevelAt(r, now))
                                : tempLevelAt(r, now);
        if (r.flash || r.swap) tempBlending = false;
        if (r.state == ExecState::Releasing) tempBlending = false;
        ValueMap scaled = scaledValues(raw, lvl, r.cfg.faderMode,
                                       tempBlending, r.tempFrom, tempFactor);
        for (auto& [param, v] : scaled) {
            auto rawIt = raw.find(param);
            Cand c;
            c.r = &r;
            c.raw = rawIt != raw.end() ? rawIt->second : v;
            c.scaled = v.value;
            out[param].push_back(c);
        }
    }
    return out;
}

ValueMap PlaybackEngine::evaluate(double now) {
    tick(now);
    auto byParam = collect(now);
    // Swap / inhibit context.
    bool anySwap = false;
    int swapPriority = -101;
    std::vector<const Runtime*> inhibits;
    for (auto& [id, r] : execs_) {
        (void)id;
        if (r.swap) { anySwap = true; swapPriority = std::max(swapPriority, r.cfg.priority); }
        if (r.cfg.faderMode == FaderMode::Inhibit) inhibits.push_back(&r);
    }
    double masterScale = grandMaster_ * (1.0 - blackoutLevel(now));
    ValueMap out;
    for (auto& [param, cands] : byParam) {
        AttrClass cls = cands.front().raw.cls;
        std::vector<const Cand*> live;
        for (auto& c : cands) {
            if (cls == AttrClass::Intensity && anySwap && !c.r->swap &&
                c.r->cfg.priority <= swapPriority) continue;
            live.push_back(&c);
        }
        if (live.empty()) continue;  // solo-suppressed: parameter goes dark
        int tier = -101;
        for (auto* c : live) tier = std::max(tier, c->r->cfg.priority);
        const Cand* winner = nullptr;
        for (auto* c : live) {
            if (c->r->cfg.priority != tier) continue;
            if (!winner) { winner = c; continue; }
            if (cls == AttrClass::Intensity) {
                if (c->scaled > winner->scaled + kEps ||
                    (std::abs(c->scaled - winner->scaled) <= kEps &&
                     c->r->assertionSeq > winner->r->assertionSeq))
                    winner = c;
            } else if (c->r->assertionSeq > winner->r->assertionSeq) {
                winner = c;
            }
        }
        double value = winner->scaled;
        if (cls == AttrClass::Intensity) {
            double factor = 1.0;
            for (auto* inh : inhibits)
                if (inh->cfg.priority > tier) factor = std::min(factor, inh->fader);
            value *= factor * masterScale;
        }
        out[param] = {clamp01(value), cls};
    }
    return out;
}

ValueMap PlaybackEngine::contribution(ExecId id, double now) {
    tick(now);
    const Runtime* r = find(id);
    if (!r || !isOn(*r)) return {};
    if (r->cfg.faderMode == FaderMode::Inhibit ||
        r->cfg.faderMode == FaderMode::GrandMaster) return {};
    ValueMap raw = rawValues(*r, now);
    bool tempBlending = ((r->cfg.faderMode == FaderMode::Temp) ||
                         r->tempDirection != 0 || r->tempLevel > kEps) &&
                        !r->flash && !r->swap && r->state != ExecState::Releasing;
    double tempFactor = r->cfg.faderMode == FaderMode::Temp
                            ? std::max(r->fader, tempLevelAt(*r, now))
                            : tempLevelAt(*r, now);
    return scaledValues(raw, levelOf(*r, now), r->cfg.faderMode,
                        tempBlending, r->tempFrom, tempFactor);
}

Explanation PlaybackEngine::explain(ParamId param, double now) const {
    Explanation ex;
    ex.param = param;
    auto byParam = collect(now);
    auto it = byParam.find(param);
    bool anySwap = false;
    int swapPriority = -101;
    std::vector<const Runtime*> inhibits;
    for (auto& [id, r] : execs_) {
        (void)id;
        if (r.swap) { anySwap = true; swapPriority = std::max(swapPriority, r.cfg.priority); }
        if (r.cfg.faderMode == FaderMode::Inhibit) inhibits.push_back(&r);
    }
    if (it == byParam.end() || it->second.empty()) {
        ex.reason = "no active executor contributes this parameter";
        return ex;
    }
    AttrClass cls = it->second.front().raw.cls;
    std::vector<const Cand*> live;
    for (auto& c : it->second) {
        Candidate cand;
        cand.exec = c.r->cfg.id;
        cand.priority = c.r->cfg.priority;
        cand.assertionSeq = c.r->assertionSeq;
        cand.rawValue = c.raw.value;
        cand.scaledValue = c.scaled;
        ex.candidates.push_back(cand);
        if (cls == AttrClass::Intensity && anySwap && !c.r->swap &&
            c.r->cfg.priority <= swapPriority) {
            ex.swapSuppressed = true;
            continue;
        }
        live.push_back(&c);
    }
    std::sort(ex.candidates.begin(), ex.candidates.end(),
              [](const Candidate& a, const Candidate& b) {
                  if (a.priority != b.priority) return a.priority > b.priority;
                  return a.assertionSeq > b.assertionSeq;
              });
    if (live.empty()) {
        ex.reason = "suppressed by swap (solo) executor";
        return ex;
    }
    int tier = -101;
    for (auto* c : live) tier = std::max(tier, c->r->cfg.priority);
    const Cand* winner = nullptr;
    for (auto* c : live) {
        if (c->r->cfg.priority != tier) continue;
        if (!winner) { winner = c; continue; }
        if (cls == AttrClass::Intensity) {
            if (c->scaled > winner->scaled + kEps ||
                (std::abs(c->scaled - winner->scaled) <= kEps &&
                 c->r->assertionSeq > winner->r->assertionSeq))
                winner = c;
        } else if (c->r->assertionSeq > winner->r->assertionSeq) winner = c;
    }
    ex.present = true;
    ex.winner = winner->r->cfg.id;
    ex.value = winner->scaled;
    if (cls == AttrClass::Intensity) {
        double factor = 1.0;
        for (auto* inh : inhibits)
            if (inh->cfg.priority > tier) factor = std::min(factor, inh->fader);
        ex.inhibitFactor = factor;
        ex.value *= factor;
    }
    for (auto& cand : ex.candidates)
        cand.winner = cand.exec == *ex.winner && cand.assertionSeq == winner->r->assertionSeq;
    std::ostringstream rs;
    rs << "executor page " << ex.winner->page << " slot " << ex.winner->slot
       << " wins at priority " << tier << " ("
       << (cls == AttrClass::Intensity ? "HTP within tier" : "LTP within tier") << ")";
    if (ex.candidates.size() > 1) rs << " over " << (ex.candidates.size() - 1) << " other(s)";
    if (ex.inhibitFactor < 1.0) rs << "; inhibit factor " << fmt(ex.inhibitFactor);
    if (ex.swapSuppressed) rs << "; swap suppressed lower/equal intensity";
    ex.reason = rs.str();
    return ex;
}

std::vector<std::string> PlaybackEngine::validate() const {
    std::vector<std::string> warnings;
    for (auto& [id, seq] : sequences_) {
        if (seq.cues.empty())
            warnings.push_back("sequence " + std::to_string(id) + " has no cues");
        if (seq.chase.enabled && seq.cues.size() < 2)
            warnings.push_back("sequence " + std::to_string(id) + " chase needs >= 2 cues");
    }
    std::map<int, int> fixedSlots;
    std::map<int, int> groupMembers;
    for (auto& [id, r] : execs_) {
        std::string where = "executor page " + std::to_string(id.page) +
                            " slot " + std::to_string(id.slot);
        bool master = r.cfg.faderMode == FaderMode::Inhibit ||
                      r.cfg.faderMode == FaderMode::GrandMaster;
        if (!master && r.cfg.sequenceId == 0)
            warnings.push_back(where + " has no sequence assigned");
        else if (!master && !sequences_.count(r.cfg.sequenceId))
            warnings.push_back(where + " references missing sequence " +
                               std::to_string(r.cfg.sequenceId));
        if (r.cfg.faderMode == FaderMode::Crossfade) {
            const Sequence* seq = sequence(r.cfg.sequenceId);
            if (seq && seq->cues.size() < 2)
                warnings.push_back(where + " crossfade needs >= 2 cues");
        }
        if (r.cfg.fixed && ++fixedSlots[id.slot] > 1)
            warnings.push_back("multiple fixed executors on slot " + std::to_string(id.slot));
        if (r.cfg.exclusiveGroup != 0) ++groupMembers[r.cfg.exclusiveGroup];
        ChaseConfig chase = chaseOf(r);
        if (chase.enabled && chase.stepSeconds() <= 0)
            warnings.push_back(where + " chase bpm/division invalid");
    }
    for (auto& [group, n] : groupMembers)
        if (n < 2) warnings.push_back("exclusive group " + std::to_string(group) +
                                      " has a single member");
    return warnings;
}

Diagnostics PlaybackEngine::diagnostics(double now) const {
    Diagnostics d;
    d.sequences = sequences_.size();
    for (auto& [id, seq] : sequences_) { (void)id; d.cues += seq.cues.size(); }
    d.executors = execs_.size();
    d.pages = pages_.size();
    for (auto& [id, r] : execs_) {
        (void)id;
        if (isOn(r)) ++d.activeExecutors;
        if (r.state == ExecState::Releasing) ++d.releasingExecutors;
    }
    for (auto& [param, cands] : collect(now)) {
        (void)param;
        if (cands.size() > 1) ++d.conflictedParams;
    }
    d.warnings = validate();
    return d;
}

std::string PlaybackEngine::describeState(double now) const {
    std::ostringstream out;
    out << "page " << currentPage_ << " grandmaster " << fmt(grandMaster_)
        << " blackout " << (blackoutOn_ ? "on" : "off")
        << " globalRate " << fmt(globalRate_) << "\n";
    for (auto v : views(now)) {
        out << "exec " << v.config.id.page << "." << v.config.id.slot << " \""
            << v.config.name << "\" seq " << v.config.sequenceId
            << " pri " << v.config.priority << " faderMode " << toString(v.config.faderMode)
            << " state " << toString(v.state) << " fader " << fmt(v.fader)
            << " level " << fmt(v.level) << " cue " << fmt(v.currentCue)
            << " next " << fmt(v.nextCue)
            << (v.chaseRunning ? " chase@" + fmt(v.chaseBpm) + "bpm" : "") << "\n";
    }
    Diagnostics d = diagnostics(now);
    out << "active " << d.activeExecutors << "/" << d.executors
        << " conflictedParams " << d.conflictedParams << "\n";
    for (auto& w : d.warnings) out << "warning: " << w << "\n";
    return out.str();
}

PlaybackEngine::Preview PlaybackEngine::previewGo(ExecId id, double now) const {
    Preview preview;
    PlaybackEngine baseline = *this;
    ValueMap before = baseline.evaluate(now);
    PlaybackEngine copy = *this;
    preview.status = copy.go(id, now);
    if (!preview.status) return preview;
    // Settle: advance past the target cue's delay+fade (bounded).
    double settle = 0.0;
    if (auto v = copy.view(id, now)) {
        const Sequence* seq = copy.sequence(v->config.sequenceId);
        if (seq && v->currentCue > 0)
            if (const Cue* cue = seq->cue(v->currentCue))
                settle = std::min(60.0, cue->timing.delayIn + cue->timing.fadeIn);
    }
    preview.output = copy.evaluate(now + settle);
    std::set<ParamId> keys;
    for (auto& [k, v] : before) { (void)v; keys.insert(k); }
    for (auto& [k, v] : preview.output) { (void)v; keys.insert(k); }
    for (ParamId k : keys) {
        auto a = before.find(k), b = preview.output.find(k);
        bool changed = (a == before.end()) != (b == preview.output.end()) ||
                       (a != before.end() && b != preview.output.end() &&
                        std::abs(a->second.value - b->second.value) > 1e-9);
        if (changed) preview.changed.push_back(k);
    }
    return preview;
}

// ------------------------------------------------------------- persistence
namespace {
void writeChase(std::ostringstream& out, const char* tag, const std::string& key,
                const ChaseConfig& c) {
    out << tag << ' ' << key << ' ' << (c.enabled ? 1 : 0) << ' ' << fmt(c.bpm)
        << ' ' << fmt(c.beatDivision) << ' ' << fmt(c.fadeRatio) << ' '
        << static_cast<int>(c.curve.kind) << ' ' << fmt(c.curve.x1) << ' ' << fmt(c.curve.y1)
        << ' ' << fmt(c.curve.x2) << ' ' << fmt(c.curve.y2) << ' '
        << static_cast<int>(c.direction) << ' ' << c.seed << ' '
        << (c.oneShot ? 1 : 0) << ' ' << (c.startOnGo ? 1 : 0) << "\n";
}
bool readChase(std::istringstream& in, ChaseConfig& c) {
    int enabled, kind, direction, oneShot, startOnGo;
    if (!(in >> enabled >> c.bpm >> c.beatDivision >> c.fadeRatio >> kind >>
          c.curve.x1 >> c.curve.y1 >> c.curve.x2 >> c.curve.y2 >> direction >>
          c.seed >> oneShot >> startOnGo)) return false;
    if (kind < 0 || kind > 9 || direction < 0 || direction > 3) return false;
    c.enabled = enabled != 0;
    c.curve.kind = static_cast<CurveKind>(kind);
    c.direction = static_cast<ChaseDirection>(direction);
    c.oneShot = oneShot != 0;
    c.startOnGo = startOnGo != 0;
    return true;
}
}  // namespace

void PlaybackEngine::remapParams(
    const std::map<ParamId, ParamId>& remap) {
    const auto remapValues = [&remap](ValueMap& values) {
        ValueMap remapped;
        // ValueMap iteration is ordered by source ParamId, so the greatest
        // source id wins on collision. Normal slot remaps are bijective.
        for (const auto& [oldParam, value] : values) {
            const auto found = remap.find(oldParam);
            if (found != remap.end()) {
                remapped[found->second] = value;
            }
        }
        values = std::move(remapped);
    };

    for (auto& entry : sequences_) {
        for (Cue& cue : entry.second.cues) {
            remapValues(cue.values);
        }
    }

    for (auto& entry : execs_) {
        Runtime& runtime = entry.second;
        remapValues(runtime.fromValues);
        remapValues(runtime.targetValues);
        remapValues(runtime.tempFrom);
    }
}

std::string PlaybackEngine::serialize() const {
    std::ostringstream out;
    out << "LUMEN-PLAYBACK2 1\n";
    for (auto& [n, page] : pages_) out << "page " << n << ' ' << esc(page.name) << "\n";
    out << "currentpage " << currentPage_ << "\n";
    out << "grandmaster " << fmt(grandMaster_) << "\n";
    out << "globalrate " << fmt(globalRate_) << "\n";
    for (auto& [id, seq] : sequences_) {
        out << "sequence " << id << ' ' << (seq.tracking ? 1 : 0) << ' '
            << (seq.loop ? 1 : 0) << ' ' << esc(seq.name) << "\n";
        writeChase(out, "seqchase", std::to_string(id), seq.chase);
        for (auto& cue : seq.cues) {
            out << "cue " << id << ' ' << fmt(cue.number) << ' ' << (cue.block ? 1 : 0)
                << ' ' << esc(cue.name) << "\n";
            const CueTiming& t = cue.timing;
            out << "timing " << id << ' ' << fmt(cue.number) << ' ' << fmt(t.delayIn)
                << ' ' << fmt(t.fadeIn) << ' ' << fmt(t.delayOut) << ' ' << fmt(t.fadeOut)
                << ' ' << static_cast<int>(t.curveIn.kind) << ' ' << fmt(t.curveIn.x1)
                << ' ' << fmt(t.curveIn.y1) << ' ' << fmt(t.curveIn.x2) << ' ' << fmt(t.curveIn.y2)
                << ' ' << static_cast<int>(t.curveOut.kind) << ' ' << fmt(t.curveOut.x1)
                << ' ' << fmt(t.curveOut.y1) << ' ' << fmt(t.curveOut.x2) << ' ' << fmt(t.curveOut.y2)
                << ' ' << fmt(t.followTime) << ' ' << static_cast<int>(t.trigger)
                << ' ' << fmt(t.timecodeSec) << ' ' << (t.assertOnFollow ? 1 : 0) << "\n";
            for (auto& [cls, c] : t.perClass) {
                auto opt = [](const std::optional<double>& v) { return v ? fmt(*v) : std::string("-1"); };
                out << "classtiming " << id << ' ' << fmt(cue.number) << ' '
                    << static_cast<int>(cls) << ' ' << opt(c.delayIn) << ' ' << opt(c.fadeIn)
                    << ' ' << opt(c.delayOut) << ' ' << opt(c.fadeOut) << ' '
                    << (c.curveIn ? static_cast<int>(c.curveIn->kind) : -1) << ' '
                    << (c.curveOut ? static_cast<int>(c.curveOut->kind) : -1) << "\n";
            }
            for (auto& [param, v] : cue.values)
                out << "value " << id << ' ' << fmt(cue.number) << ' ' << param << ' '
                    << static_cast<int>(v.cls) << ' ' << fmt(v.value) << "\n";
        }
    }
    for (auto& [id, r] : execs_) {
        const ExecutorConfig& c = r.cfg;
        out << "executor " << id.page << ' ' << id.slot << ' ' << c.sequenceId << ' '
            << c.priority << ' ' << static_cast<int>(c.faderMode) << ' '
            << static_cast<int>(c.buttonMode) << ' ' << static_cast<int>(c.releaseMode)
            << ' ' << fmt(c.releaseFade) << ' ' << (c.autoStart ? 1 : 0) << ' '
            << (c.autoStop ? 1 : 0) << ' ' << (c.fixed ? 1 : 0) << ' '
            << (c.killProtect ? 1 : 0) << ' ' << c.exclusiveGroup << ' '
            << (c.restartOnGoAtEnd ? 1 : 0) << ' ' << static_cast<int>(c.pickup) << ' '
            << fmt(c.defaultFade) << ' ' << fmt(r.fader) << ' '
            << (isOn(r) ? 1 : 0) << ' ' << r.cueIndex << ' '
            << (r.chaseRunning ? 1 : 0) << ' ' << esc(c.name) << "\n";
        if (c.chase)
            writeChase(out, "execchase",
                       std::to_string(id.page) + " " + std::to_string(id.slot), *c.chase);
    }
    out << "end\n";
    return out.str();
}

Status PlaybackEngine::deserialize(const std::string& text) {
    PlaybackEngine tmp;
    std::istringstream lines(text);
    std::string line;
    int lineNo = 0;
    bool header = false, ended = false;
    // Runtime state restored after structure is in place.
    struct Pending { ExecId id; double fader; bool on; int cueIndex; bool chase; };
    std::vector<Pending> pending;
    auto fail = [&](const std::string& what) {
        return Status::fail("line " + std::to_string(lineNo) + ": " + what);
    };
    while (std::getline(lines, line)) {
        ++lineNo;
        if (line.empty()) continue;
        std::istringstream in(line);
        std::string tag;
        in >> tag;
        if (!header) {
            int version = 0;
            if (tag != "LUMEN-PLAYBACK2" || !(in >> version) || version != 1)
                return fail("expected 'LUMEN-PLAYBACK2 1'");
            header = true;
            continue;
        }
        if (tag == "end") { ended = true; break; }
        if (tag == "page") {
            int n; std::string name;
            if (!(in >> n >> name)) return fail("bad page");
            std::string decoded;
            if (!unesc(name, decoded)) return fail("bad page name");
            if (auto s = tmp.addPage({n, decoded}); !s) return fail(s.error);
        } else if (tag == "currentpage") {
            if (!(in >> tmp.currentPage_)) return fail("bad currentpage");
        } else if (tag == "grandmaster") {
            if (!(in >> tmp.grandMaster_)) return fail("bad grandmaster");
            tmp.grandMaster_ = clamp01(tmp.grandMaster_);
        } else if (tag == "globalrate") {
            double v; if (!(in >> v)) return fail("bad globalrate");
            tmp.setGlobalRate(v);
        } else if (tag == "sequence") {
            Sequence seq; int tracking, loop; std::string name;
            if (!(in >> seq.id >> tracking >> loop >> name)) return fail("bad sequence");
            if (!unesc(name, seq.name)) return fail("bad sequence name");
            seq.tracking = tracking != 0; seq.loop = loop != 0;
            if (auto s = tmp.addSequence(seq); !s) return fail(s.error);
        } else if (tag == "seqchase") {
            int id; ChaseConfig c;
            if (!(in >> id) || !readChase(in, c)) return fail("bad seqchase");
            auto it = tmp.sequences_.find(id);
            if (it == tmp.sequences_.end()) return fail("seqchase for missing sequence");
            it->second.chase = c;
        } else if (tag == "cue") {
            int seqId, block; Cue cue; std::string name;
            if (!(in >> seqId >> cue.number >> block >> name)) return fail("bad cue");
            if (!unesc(name, cue.name)) return fail("bad cue name");
            cue.block = block != 0;
            if (auto s = tmp.addCue(seqId, cue); !s) return fail(s.error);
        } else if (tag == "timing") {
            int seqId, kin, kout, trigger, assertFollow; double number;
            CueTiming t;
            if (!(in >> seqId >> number >> t.delayIn >> t.fadeIn >> t.delayOut >> t.fadeOut
                  >> kin >> t.curveIn.x1 >> t.curveIn.y1 >> t.curveIn.x2 >> t.curveIn.y2
                  >> kout >> t.curveOut.x1 >> t.curveOut.y1 >> t.curveOut.x2 >> t.curveOut.y2
                  >> t.followTime >> trigger >> t.timecodeSec >> assertFollow))
                return fail("bad timing");
            if (kin < 0 || kin > 9 || kout < 0 || kout > 9 || trigger < 0 || trigger > 2)
                return fail("timing enum out of range");
            t.curveIn.kind = static_cast<CurveKind>(kin);
            t.curveOut.kind = static_cast<CurveKind>(kout);
            t.trigger = static_cast<TriggerMode>(trigger);
            t.assertOnFollow = assertFollow != 0;
            auto it = tmp.sequences_.find(seqId);
            if (it == tmp.sequences_.end()) return fail("timing for missing sequence");
            bool found = false;
            for (auto& cue : it->second.cues)
                if (std::abs(cue.number - number) < 1e-9) { cue.timing = t; found = true; }
            if (!found) return fail("timing for missing cue");
            if (auto s = checkTiming(t); !s) return fail(s.error);
        } else if (tag == "classtiming") {
            int seqId, cls, kin, kout; double number, di, fi, do_, fo;
            if (!(in >> seqId >> number >> cls >> di >> fi >> do_ >> fo >> kin >> kout))
                return fail("bad classtiming");
            if (cls < 0 || cls > 4) return fail("class out of range");
            auto it = tmp.sequences_.find(seqId);
            if (it == tmp.sequences_.end()) return fail("classtiming for missing sequence");
            bool found = false;
            for (auto& cue : it->second.cues)
                if (std::abs(cue.number - number) < 1e-9) {
                    ClassTiming c;
                    if (di >= 0) c.delayIn = di;
                    if (fi >= 0) c.fadeIn = fi;
                    if (do_ >= 0) c.delayOut = do_;
                    if (fo >= 0) c.fadeOut = fo;
                    if (kin >= 0) { Curve cv; cv.kind = static_cast<CurveKind>(kin); c.curveIn = cv; }
                    if (kout >= 0) { Curve cv; cv.kind = static_cast<CurveKind>(kout); c.curveOut = cv; }
                    cue.timing.perClass[static_cast<AttrClass>(cls)] = c;
                    found = true;
                }
            if (!found) return fail("classtiming for missing cue");
        } else if (tag == "value") {
            int seqId, cls; double number, value; ParamId param;
            if (!(in >> seqId >> number >> param >> cls >> value)) return fail("bad value");
            if (cls < 0 || cls > 4 || !finite(value)) return fail("value out of range");
            auto it = tmp.sequences_.find(seqId);
            if (it == tmp.sequences_.end()) return fail("value for missing sequence");
            bool found = false;
            for (auto& cue : it->second.cues)
                if (std::abs(cue.number - number) < 1e-9) {
                    cue.values[param] = {clamp01(value), static_cast<AttrClass>(cls)};
                    found = true;
                }
            if (!found) return fail("value for missing cue");
        } else if (tag == "executor") {
            ExecutorConfig c;
            int faderMode, buttonMode, releaseMode, pickup;
            int autoStart, autoStop, fixed, protect, restart, on, chaseRunning;
            double fader; int cueIndex; std::string name;
            if (!(in >> c.id.page >> c.id.slot >> c.sequenceId >> c.priority
                  >> faderMode >> buttonMode >> releaseMode >> c.releaseFade
                  >> autoStart >> autoStop >> fixed >> protect >> c.exclusiveGroup
                  >> restart >> pickup >> c.defaultFade >> fader >> on >> cueIndex
                  >> chaseRunning >> name))
                return fail("bad executor");
            if (faderMode < 0 || faderMode > 6 || buttonMode < 0 || buttonMode > 9 ||
                releaseMode < 0 || releaseMode > 3 || pickup < 0 || pickup > 2)
                return fail("executor enum out of range");
            if (!unesc(name, c.name)) return fail("bad executor name");
            c.faderMode = static_cast<FaderMode>(faderMode);
            c.buttonMode = static_cast<ButtonMode>(buttonMode);
            c.releaseMode = static_cast<ReleaseMode>(releaseMode);
            c.pickup = static_cast<PickupMode>(pickup);
            c.autoStart = autoStart != 0; c.autoStop = autoStop != 0;
            c.fixed = fixed != 0; c.killProtect = protect != 0;
            c.restartOnGoAtEnd = restart != 0;
            if (auto s = tmp.assign(c); !s) return fail(s.error);
            pending.push_back({c.id, clamp01(fader), on != 0, cueIndex, chaseRunning != 0});
        } else if (tag == "execchase") {
            int page, slot; ChaseConfig c;
            if (!(in >> page >> slot) || !readChase(in, c)) return fail("bad execchase");
            auto it = tmp.execs_.find({page, slot});
            if (it == tmp.execs_.end()) return fail("execchase for missing executor");
            it->second.cfg.chase = c;
        } else {
            return fail("unknown tag '" + tag + "'");
        }
    }
    if (!header) return Status::fail("empty playback data");
    if (!ended) return Status::fail("missing 'end'");
    if (!tmp.pages_.count(tmp.currentPage_)) tmp.currentPage_ = tmp.pages_.begin()->first;
    for (auto& p : pending) {
        Runtime* r = tmp.find(p.id);
        if (!r) continue;
        r->fader = p.fader;
        r->physicalFader = p.fader;
        const Sequence* seq = tmp.sequence(r->cfg.sequenceId);
        if (p.on && seq && p.cueIndex >= 0 &&
            p.cueIndex < static_cast<int>(seq->cues.size())) {
            r->state = ExecState::Active;
            r->cueIndex = p.cueIndex;
            r->targetValues = seq->trackedValues(static_cast<std::size_t>(p.cueIndex));
            r->fromValues = r->targetValues;
            r->transitionTiming = CueTiming{};
            tmp.bump(*r);
            if (p.chase && tmp.chaseOf(*r).enabled) {
                r->chaseRunning = true;
                double step = tmp.chaseOf(*r).stepSeconds();
                r->chaseNextStep = step > 0 ? step : 1e9;
            }
        }
    }
    *this = std::move(tmp);
    return Status::success();
}

// ------------------------------------------------------------------ strings
const char* toString(AttrClass c) {
    switch (c) {
        case AttrClass::Intensity: return "intensity";
        case AttrClass::Position: return "position";
        case AttrClass::Color: return "color";
        case AttrClass::Beam: return "beam";
        case AttrClass::Other: return "other";
    }
    return "?";
}
const char* toString(FaderMode m) {
    switch (m) {
        case FaderMode::Master: return "master";
        case FaderMode::Crossfade: return "crossfade";
        case FaderMode::Temp: return "temp";
        case FaderMode::Speed: return "speed";
        case FaderMode::Rate: return "rate";
        case FaderMode::Inhibit: return "inhibit";
        case FaderMode::GrandMaster: return "grandmaster";
    }
    return "?";
}
const char* toString(ButtonMode m) {
    switch (m) {
        case ButtonMode::Go: return "go";
        case ButtonMode::Toggle: return "toggle";
        case ButtonMode::Flash: return "flash";
        case ButtonMode::Swap: return "swap";
        case ButtonMode::Temp: return "temp";
        case ButtonMode::Release: return "release";
        case ButtonMode::GoBack: return "goback";
        case ButtonMode::Pause: return "pause";
        case ButtonMode::Tap: return "tap";
        case ButtonMode::KillOthers: return "killothers";
    }
    return "?";
}
const char* toString(ReleaseMode m) {
    switch (m) {
        case ReleaseMode::Instant: return "instant";
        case ReleaseMode::Fade: return "fade";
        case ReleaseMode::CueTiming: return "cuetiming";
        case ReleaseMode::FaderZero: return "faderzero";
    }
    return "?";
}
const char* toString(ExecState s) {
    switch (s) {
        case ExecState::Off: return "off";
        case ExecState::FadingIn: return "fading-in";
        case ExecState::Active: return "active";
        case ExecState::Paused: return "paused";
        case ExecState::Releasing: return "releasing";
    }
    return "?";
}
const char* toString(CurveKind k) {
    switch (k) {
        case CurveKind::Linear: return "linear";
        case CurveKind::EaseIn: return "ease-in";
        case CurveKind::EaseOut: return "ease-out";
        case CurveKind::EaseInOut: return "ease-in-out";
        case CurveKind::Sine: return "sine";
        case CurveKind::Exponential: return "exponential";
        case CurveKind::Logarithmic: return "logarithmic";
        case CurveKind::SnapEnd: return "snap-end";
        case CurveKind::SnapStart: return "snap-start";
        case CurveKind::Bezier: return "bezier";
    }
    return "?";
}

}  // namespace lumen::playback2
