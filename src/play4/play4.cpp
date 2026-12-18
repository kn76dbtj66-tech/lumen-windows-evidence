// LUMEN play4 implementation. See include/lumen/play4/play4.hpp.
#include "lumen/play4/play4.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <functional>
#include <limits>
#include <sstream>

namespace lumen::play4 {
namespace {

std::string num(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}
bool parseNum(const std::string& s, double& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    out = std::strtod(s.c_str(), &end);
    return end && *end == '\0' && std::isfinite(out);
}
bool parseInt(const std::string& s, long long& out) {
    double d;
    if (!parseNum(s, d) || std::floor(d) != d ||
        d < -9e15 || d > 9e15) return false;
    out = static_cast<long long>(d);
    return true;
}
std::string esc(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '\\') o += "\\\\";
        else if (c == '\t') o += "\\t";
        else if (c == '\n') o += "\\n";
        else o += c;
    }
    return o;
}
bool unesc(const std::string& s, std::string& out) {
    out.clear();
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\\') { out += s[i]; continue; }
        if (++i >= s.size()) return false;
        if (s[i] == '\\') out += '\\';
        else if (s[i] == 't') out += '\t';
        else if (s[i] == 'n') out += '\n';
        else return false;
    }
    return true;
}
std::vector<std::string> splitTabs(const std::string& line) {
    std::vector<std::string> f;
    std::size_t start = 0;
    while (true) {
        auto pos = line.find('\t', start);
        if (pos == std::string::npos) { f.push_back(line.substr(start)); break; }
        f.push_back(line.substr(start, pos - start));
        start = pos + 1;
    }
    return f;
}
std::vector<std::string> lines(const std::string& text) {
    std::vector<std::string> ls;
    std::istringstream in(text);
    std::string l;
    while (std::getline(in, l)) {
        if (!l.empty() && l.back() == '\r') l.pop_back();
        if (!l.empty()) ls.push_back(l);
    }
    return ls;
}
std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower((unsigned char)c));
    return s;
}
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }

}  // namespace

bool finiteIn(double v, double lo, double hi) {
    return std::isfinite(v) && v >= lo && v <= hi;
}
std::string fmtCue(double number) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.4f", number);
    std::string s = buf;
    while (!s.empty() && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
    return s.empty() ? "0" : s;
}

// ---------------------------------------------------------- mark / MIB
std::vector<ParamId> changedNonIntensity(const ValueMap& from,
                                         const ValueMap& to, double epsilon) {
    std::vector<ParamId> out;
    for (const auto& [id, v] : to) {
        if (v.cls == AttrClass::Intensity) continue;
        auto it = from.find(id);
        if (it == from.end() || std::abs(it->second.value - v.value) > epsilon)
            out.push_back(id);
    }
    return out;
}

std::string MarkEntry::describe() const {
    std::ostringstream o;
    o << "mark " << fmtCue(markNumber) << " -> cue " << fmtCue(forCue)
      << ": " << preset.size() << " preset, " << visibleParams.size()
      << " visible, fade " << fadeSec << "s";
    return o.str();
}
std::size_t MarkPlan::darkMarks() const {
    return std::count_if(entries.begin(), entries.end(),
                         [](const MarkEntry& e) {
                             return !e.preset.empty() &&
                                    !e.presetIncludesVisible;
                         });
}
std::size_t MarkPlan::visibleMoves() const {
    std::size_t n = 0;
    for (const auto& e : entries) n += e.visibleParams.size();
    return n;
}
double MarkPlan::totalMarkFadeSec() const {
    double t = 0;
    for (const auto& e : entries) if (!e.preset.empty()) t += e.fadeSec;
    return t;
}
std::string MarkPlan::describe() const {
    std::ostringstream o;
    o << "mark plan: " << darkMarks() << " dark marks, " << visibleMoves()
      << " visible moves, " << totalMarkFadeSec() << "s total mark fade";
    for (const auto& e : entries) o << "\n  " << e.describe();
    for (const auto& w : warnings) o << "\n  ! " << w;
    return o.str();
}

MarkPlan planMarks(const Sequence& seq, const MarkOptions& opts) {
    MarkPlan plan;
    if (!finiteIn(opts.darkThreshold, 0.0, 1.0))
        plan.warnings.push_back("darkThreshold outside 0..1");
    if (seq.cues.size() < 2) return plan;
    std::vector<Cue> cues = seq.cues;
    std::sort(cues.begin(), cues.end(),
              [](const Cue& a, const Cue& b) { return a.number < b.number; });
    // trackedValues indexes seq.cues as stored; rebuild a sorted sequence
    // so indices line up regardless of caller ordering.
    Sequence sorted = seq;
    sorted.cues = cues;
    for (std::size_t i = 1; i < cues.size(); ++i) {
        ValueMap prev = sorted.trackedValues(i - 1);
        ValueMap cur = sorted.trackedValues(i);
        auto changed = changedNonIntensity(prev, cur, opts.epsilon);
        if (changed.empty()) continue;
        bool allDark = true;
        for (const auto& [id, v] : prev)
            if (v.cls == AttrClass::Intensity && v.value > opts.darkThreshold)
                allDark = false;
        MarkEntry e;
        e.forCue = cues[i].number;
        e.markNumber = (cues[i - 1].number + cues[i].number) / 2.0;
        if (cues[i].number - cues[i - 1].number < 1e-6)
            plan.warnings.push_back("cues " + fmtCue(cues[i - 1].number) +
                                    "/" + fmtCue(cues[i].number) +
                                    " too close for a mark number");
        for (ParamId id : changed) {
            bool dark = allDark;
            auto gi = opts.intensityOf.find(id);
            if (gi != opts.intensityOf.end()) {
                auto iv = prev.find(gi->second);
                dark = iv == prev.end() ||
                       iv->second.value <= opts.darkThreshold;
            }
            if (dark || !opts.onlyDark) {
                if (!dark) e.presetIncludesVisible = true;
                e.preset[id] = cur.at(id);
                auto cf = opts.classFade.find(cur.at(id).cls);
                double fade = cf == opts.classFade.end() ? 1.0 : cf->second;
                e.fadeSec = std::max(e.fadeSec, std::max(0.0, fade));
            }
            if (!dark) e.visibleParams.push_back(id);
        }
        if (!e.visibleParams.empty())
            plan.warnings.push_back(
                "cue " + fmtCue(e.forCue) + ": " +
                std::to_string(e.visibleParams.size()) +
                " param(s) move while lit (visible)");
        plan.entries.push_back(std::move(e));
    }
    return plan;
}

Sequence applyMarks(const Sequence& seq, const MarkPlan& plan,
                    bool forceVisible) {
    Sequence out = seq;
    std::sort(out.cues.begin(), out.cues.end(),
              [](const Cue& a, const Cue& b) { return a.number < b.number; });
    std::vector<Cue> result;
    for (std::size_t i = 0; i < out.cues.size(); ++i) {
        for (const auto& e : plan.entries) {
            if (e.forCue != out.cues[i].number || e.preset.empty()) continue;
            if (e.presetIncludesVisible && !forceVisible) continue;
            if (seq.cue(e.markNumber)) continue;  // number taken
            Cue mark;
            mark.number = e.markNumber;
            mark.name = "Mark -> " + fmtCue(e.forCue);
            mark.values = e.preset;
            if (i > 0) {  // pin intensities: light output must not change
                Sequence sorted = out;
                for (const auto& [id, v] : sorted.trackedValues(i - 1))
                    if (v.cls == AttrClass::Intensity) mark.values[id] = v;
            }
            mark.timing.fadeIn = e.fadeSec;
            mark.timing.fadeOut = 0.0;
            result.push_back(std::move(mark));
        }
        result.push_back(out.cues[i]);
    }
    out.cues = std::move(result);
    return out;
}

// ------------------------------------------------------------- timecode
double nominalFps(FrameRate r) noexcept {
    switch (r) {
        case FrameRate::Fps24: return 24;
        case FrameRate::Fps25: return 25;
        case FrameRate::Fps2997Drop: return 30;
        case FrameRate::Fps30: return 30;
    }
    return 25;
}
double realFps(FrameRate r) noexcept {
    return r == FrameRate::Fps2997Drop ? 30000.0 / 1001.0 : nominalFps(r);
}
std::string_view frameRateName(FrameRate r) noexcept {
    switch (r) {
        case FrameRate::Fps24: return "24";
        case FrameRate::Fps25: return "25";
        case FrameRate::Fps2997Drop: return "29.97DF";
        case FrameRate::Fps30: return "30";
    }
    return "25";
}
bool frameRateFromName(std::string_view name, FrameRate& out) {
    for (auto r : {FrameRate::Fps24, FrameRate::Fps25,
                   FrameRate::Fps2997Drop, FrameRate::Fps30})
        if (frameRateName(r) == name) { out = r; return true; }
    return false;
}
bool validTimecode(Timecode tc, FrameRate r) noexcept {
    if (tc.h < 0 || tc.h > 23 || tc.m < 0 || tc.m > 59 || tc.s < 0 ||
        tc.s > 59 || tc.f < 0 || tc.f >= nominalFps(r)) return false;
    // Dropped frame numbers do not exist.
    if (r == FrameRate::Fps2997Drop && tc.s == 0 && tc.f < 2 && tc.m % 10 != 0)
        return false;
    return true;
}
std::int64_t tcToFrames(Timecode tc, FrameRate r) noexcept {
    std::int64_t fps = static_cast<std::int64_t>(nominalFps(r));
    std::int64_t frames = ((tc.h * 3600LL + tc.m * 60LL + tc.s) * fps) + tc.f;
    if (r == FrameRate::Fps2997Drop) {
        std::int64_t totalMinutes = tc.h * 60LL + tc.m;
        frames -= 2 * (totalMinutes - totalMinutes / 10);
    }
    return frames;
}
Timecode framesToTc(std::int64_t frames, FrameRate r) noexcept {
    std::int64_t fps = static_cast<std::int64_t>(nominalFps(r));
    std::int64_t day = 24LL * 3600 * fps;
    if (r == FrameRate::Fps2997Drop) day -= 2 * (24 * 60 - 24 * 6);
    frames %= day;
    if (frames < 0) frames += day;
    std::int64_t nominal = frames;
    if (r == FrameRate::Fps2997Drop) {
        // 17982 frames per 10 min, 1798 per dropped minute.
        std::int64_t d = frames / 17982;
        std::int64_t rem = frames % 17982;
        nominal = frames + 18 * d +
                  (rem >= 2 ? 2 * ((rem - 2) / 1798) : 0);
    }
    Timecode tc;
    tc.f = static_cast<int>(nominal % fps);
    std::int64_t sec = nominal / fps;
    tc.s = static_cast<int>(sec % 60);
    tc.m = static_cast<int>((sec / 60) % 60);
    tc.h = static_cast<int>(sec / 3600);
    return tc;
}
double tcToSeconds(Timecode tc, FrameRate r) noexcept {
    return static_cast<double>(tcToFrames(tc, r)) / realFps(r);
}
Timecode secondsToTc(double sec, FrameRate r) noexcept {
    if (!std::isfinite(sec) || sec < 0) sec = 0;
    return framesToTc(static_cast<std::int64_t>(std::llround(sec * realFps(r))), r);
}
Timecode addFrames(Timecode tc, std::int64_t delta, FrameRate r) {
    return framesToTc(tcToFrames(tc, r) + delta, r);
}
std::string formatTc(Timecode tc, FrameRate r) {
    char buf[24];
    std::snprintf(buf, sizeof buf, "%02d:%02d:%02d%c%02d", tc.h, tc.m, tc.s,
                  r == FrameRate::Fps2997Drop ? ';' : ':', tc.f);
    return buf;
}
bool parseTc(std::string_view text, FrameRate r, Timecode& out) {
    // HH:MM:SS:FF or HH:MM:SS;FF, fields 1-2 digits (hours up to 2).
    int vals[4] = {0, 0, 0, 0};
    std::size_t pos = 0;
    for (int i = 0; i < 4; ++i) {
        if (pos >= text.size() || !std::isdigit((unsigned char)text[pos]))
            return false;
        int v = 0, digits = 0;
        while (pos < text.size() && std::isdigit((unsigned char)text[pos]) &&
               digits < 2) {
            v = v * 10 + (text[pos++] - '0');
            ++digits;
        }
        vals[i] = v;
        if (i < 3) {
            if (pos >= text.size() ||
                (text[pos] != ':' && !(i == 2 && text[pos] == ';')))
                return false;
            ++pos;
        }
    }
    if (pos != text.size()) return false;
    Timecode tc{vals[0], vals[1], vals[2], vals[3]};
    if (!validTimecode(tc, r)) return false;
    out = tc;
    return true;
}

// TcLock
void TcLock::reset() { *this = TcLock(cfg_); }
TcLockState TcLock::feed(double tcSec, double wallSec) {
    if (!std::isfinite(tcSec) || !std::isfinite(wallSec))
        return stateAt(wallSec);
    if (have_ && wallSec < lastWall_) return stateAt(wallSec);
    if (!have_) {
        have_ = true;
        lastTc_ = tcSec; lastWall_ = wallSec;
        consistent_ = 1;
        lockStartTc_ = tcSec; lockStartWall_ = wallSec;
        return TcLockState::Locking;
    }
    double predicted = lastTc_ + (wallSec - lastWall_);
    double err = std::abs(tcSec - predicted);
    if (err > cfg_.jumpSec) {  // seek / source restart: relock from here
        ++jumps_;
        locked_ = false;
        consistent_ = 1;
        lockStartTc_ = tcSec; lockStartWall_ = wallSec;
    } else if (err <= cfg_.toleranceSec) {
        if (consistent_ == 0) { lockStartTc_ = tcSec; lockStartWall_ = wallSec; }
        ++consistent_;
        if (consistent_ >= std::max(1, cfg_.lockSamples)) locked_ = true;
    } else {
        consistent_ = 0;
        locked_ = false;
    }
    lastTc_ = tcSec; lastWall_ = wallSec;
    return locked_ ? TcLockState::Locked : TcLockState::Locking;
}
TcLock::Reading TcLock::poll(double wallSec) const {
    Reading r;
    if (!have_) return r;
    double gap = wallSec - lastWall_;
    if (gap < 0) gap = 0;
    r.tcSec = lastTc_ + gap;
    if (locked_) {
        r.state = gap <= cfg_.freewheelSec ? TcLockState::Locked
                 : gap <= cfg_.freewheelSec * 4 ? TcLockState::Freewheel
                                                : TcLockState::Unlocked;
        // Locked only while samples are actually arriving.
        if (gap > std::max(cfg_.toleranceSec, 0.25) &&
            r.state == TcLockState::Locked)
            r.state = TcLockState::Freewheel;
    } else {
        r.state = gap <= cfg_.freewheelSec ? TcLockState::Locking
                                           : TcLockState::Unlocked;
    }
    r.valid = r.state == TcLockState::Locked ||
              r.state == TcLockState::Freewheel;
    return r;
}
double TcLock::driftPpm() const {
    if (!locked_) return 0.0;
    double dw = lastWall_ - lockStartWall_;
    if (dw < 1.0) return 0.0;
    double dtc = lastTc_ - lockStartTc_;
    return (dtc / dw - 1.0) * 1e6;
}
std::string TcLock::describe(double wallSec) const {
    auto r = poll(wallSec);
    std::ostringstream o;
    o << "tc lock: ";
    switch (r.state) {
        case TcLockState::Unlocked: o << "unlocked"; break;
        case TcLockState::Locking: o << "locking (" << consistent_ << ")"; break;
        case TcLockState::Locked: o << "locked"; break;
        case TcLockState::Freewheel: o << "freewheel"; break;
    }
    o << " tc=" << r.tcSec << "s drift=" << driftPpm() << "ppm jumps="
      << jumps_;
    return o.str();
}

// TriggerList
void TriggerList::sortTriggers() {
    std::stable_sort(triggers_.begin(), triggers_.end(),
                     [](const TcTrigger& a, const TcTrigger& b) {
                         return a.fireAt() < b.fireAt();
                     });
}
Status TriggerList::add(TcTrigger t) {
    if (!finiteIn(t.cue, 1e-9, 1e9) || !std::isfinite(t.tcSec) ||
        !std::isfinite(t.offsetSec) || t.fireAt() < 0)
        return Status::fail("trigger: bad cue/timecode");
    for (const auto& x : triggers_)
        if (x.id == t.id) return Status::fail("trigger: duplicate id");
    triggers_.push_back(std::move(t));
    sortTriggers();
    return Status::success();
}
Status TriggerList::remove(int id) {
    auto it = std::find_if(triggers_.begin(), triggers_.end(),
                           [&](const TcTrigger& t) { return t.id == id; });
    if (it == triggers_.end()) return Status::fail("trigger: unknown id");
    triggers_.erase(it);
    fired_.erase(id);
    return Status::success();
}
Status TriggerList::setEnabled(int id, bool on) {
    for (auto& t : triggers_)
        if (t.id == id) { t.enabled = on; return Status::success(); }
    return Status::fail("trigger: unknown id");
}
Status TriggerList::shiftAll(double deltaSec) {
    if (!std::isfinite(deltaSec)) return Status::fail("shift: not finite");
    for (const auto& t : triggers_)
        if (t.fireAt() + deltaSec < 0)
            return Status::fail("shift: would move a trigger before 0");
    for (auto& t : triggers_) t.tcSec += deltaSec;
    sortTriggers();
    return Status::success();
}
Status TriggerList::setOffset(int id, double offsetSec) {
    if (!std::isfinite(offsetSec)) return Status::fail("offset: not finite");
    for (auto& t : triggers_)
        if (t.id == id) {
            if (t.tcSec + offsetSec < 0)
                return Status::fail("offset: fires before 0");
            t.offsetSec = offsetSec;
            sortTriggers();
            return Status::success();
        }
    return Status::fail("trigger: unknown id");
}
void TriggerList::rearmAfter(double tcSec) {
    for (const auto& t : triggers_)
        if (t.fireAt() > tcSec) fired_.erase(t.id);
}
std::vector<TcTrigger> TriggerList::poll(double prevTc, double nowTc,
                                         SeekPolicy policy,
                                         double jumpThresholdSec) {
    std::vector<TcTrigger> out;
    if (!std::isfinite(prevTc) || !std::isfinite(nowTc)) return out;
    if (nowTc < prevTc) {  // seek back: re-arm what lies ahead again
        rearmAfter(nowTc);
        return out;
    }
    bool jumped = (nowTc - prevTc) > std::max(0.0, jumpThresholdSec);
    std::vector<TcTrigger> due;
    for (const auto& t : triggers_) {
        if (!t.enabled || fired_.count(t.id)) continue;
        double at = t.fireAt();
        // Due in (prev, now]; a trigger exactly at prev also fires if it
        // never has (show start at TC 0, or added late).
        if ((at > prevTc && at <= nowTc) || at == prevTc) due.push_back(t);
    }
    if (jumped && policy == SeekPolicy::SkipMissed) {
        for (const auto& t : due) fired_.insert(t.id);  // consumed, not fired
        return out;
    }
    if (jumped && policy == SeekPolicy::FireLatestOnly && due.size() > 1) {
        for (std::size_t i = 0; i + 1 < due.size(); ++i)
            fired_.insert(due[i].id);
        due.erase(due.begin(), due.end() - 1);
    }
    for (const auto& t : due) fired_.insert(t.id);
    return due;
}
std::optional<TcTrigger> TriggerList::next(double nowTc) const {
    for (const auto& t : triggers_)
        if (t.enabled && !fired_.count(t.id) && t.fireAt() >= nowTc)
            return t;
    return std::nullopt;
}
std::vector<TcTrigger> TriggerList::upcoming(double nowTc,
                                             std::size_t max) const {
    std::vector<TcTrigger> out;
    for (const auto& t : triggers_) {
        if (out.size() >= max) break;
        if (t.enabled && !fired_.count(t.id) && t.fireAt() >= nowTc)
            out.push_back(t);
    }
    return out;
}
std::vector<std::string> TriggerList::validate() const {
    std::vector<std::string> w;
    std::set<std::pair<ExecId, double>> seen;
    for (const auto& t : triggers_) {
        if (!seen.insert({t.exec, t.fireAt()}).second)
            w.push_back("duplicate trigger time on one executor (id " +
                        std::to_string(t.id) + ")");
        if (!t.enabled) w.push_back("trigger " + std::to_string(t.id) +
                                    " disabled");
    }
    if (triggers_.empty()) w.push_back("trigger list is empty");
    return w;
}
std::string TriggerList::describe() const {
    std::ostringstream o;
    o << "triggers: " << triggers_.size() << " (" << fired_.size()
      << " fired)";
    for (const auto& t : triggers_)
        o << "\n  #" << t.id << " @" << t.fireAt() << "s exec "
          << t.exec.page << "." << t.exec.slot << " cue " << fmtCue(t.cue)
          << (t.enabled ? "" : " [disabled]")
          << (fired_.count(t.id) ? " [fired]" : "")
          << (t.label.empty() ? "" : " " + t.label);
    return o.str();
}
std::string TriggerList::serialize() const {
    std::ostringstream o;
    o << "LUMEN-PLAY4-TRIGGERS 1\n";
    for (const auto& t : triggers_)
        o << t.id << '\t' << t.exec.page << '\t' << t.exec.slot << '\t'
          << num(t.cue) << '\t' << num(t.tcSec) << '\t' << num(t.offsetSec)
          << '\t' << (t.enabled ? 1 : 0) << '\t' << esc(t.label) << '\n';
    return o.str();
}
Status TriggerList::deserialize(const std::string& text) {
    auto ls = lines(text);
    if (ls.empty() || ls[0] != "LUMEN-PLAY4-TRIGGERS 1")
        return Status::fail("triggers: bad header");
    TriggerList tmp;
    for (std::size_t i = 1; i < ls.size(); ++i) {
        auto f = splitTabs(ls[i]);
        long long id, page, slot, en;
        double cue, tc, off;
        std::string label;
        if (f.size() != 8 || !parseInt(f[0], id) || !parseInt(f[1], page) ||
            !parseInt(f[2], slot) || !parseNum(f[3], cue) ||
            !parseNum(f[4], tc) || !parseNum(f[5], off) ||
            !parseInt(f[6], en) || (en != 0 && en != 1) ||
            !unesc(f[7], label))
            return Status::fail("triggers: bad line " + std::to_string(i + 1));
        TcTrigger t;
        t.id = (int)id; t.exec = {(int)page, (int)slot}; t.cue = cue;
        t.tcSec = tc; t.offsetSec = off; t.enabled = en == 1;
        t.label = label;
        auto st = tmp.add(t);
        if (!st) return st;
    }
    *this = std::move(tmp);
    return Status::success();
}

// ----------------------------------------------------------- cue actions
std::string_view actionKindName(ActionKind k) noexcept {
    switch (k) {
        case ActionKind::Go: return "go";
        case ActionKind::GoBack: return "goback";
        case ActionKind::Release: return "release";
        case ActionKind::GotoCue: return "goto";
        case ActionKind::SetMaster: return "master";
        case ActionKind::PageChange: return "page";
        case ActionKind::Blackout: return "blackout";
        case ActionKind::Wait: return "wait";
        case ActionKind::Note: return "note";
    }
    return "note";
}
bool actionKindFromName(std::string_view name, ActionKind& out) {
    for (auto k : {ActionKind::Go, ActionKind::GoBack, ActionKind::Release,
                   ActionKind::GotoCue, ActionKind::SetMaster,
                   ActionKind::PageChange, ActionKind::Blackout,
                   ActionKind::Wait, ActionKind::Note})
        if (actionKindName(k) == name) { out = k; return true; }
    return false;
}
bool CueAction::requiresConfirm() const noexcept {
    return kind == ActionKind::Blackout || kind == ActionKind::PageChange ||
           kind == ActionKind::Release;
}
std::string CueAction::describe() const {
    std::ostringstream o;
    o << actionKindName(kind);
    switch (kind) {
        case ActionKind::Go: case ActionKind::GoBack:
        case ActionKind::Release:
            o << " exec " << exec.page << "." << exec.slot; break;
        case ActionKind::GotoCue:
            o << " exec " << exec.page << "." << exec.slot << " cue "
              << fmtCue(cue); break;
        case ActionKind::SetMaster: o << " " << target << "=" << value; break;
        case ActionKind::PageChange: o << " " << (int)value; break;
        case ActionKind::Blackout: o << (value > 0.5 ? " on" : " off"); break;
        case ActionKind::Wait: o << " " << value << "s"; break;
        case ActionKind::Note: o << " " << target; break;
    }
    if (delaySec > 0) o << " (delay " << delaySec << "s)";
    return o.str();
}
double ActionExpansion::totalSec() const {
    double t = 0;
    for (const auto& s : steps) t = std::max(t, s.atSec);
    return t;
}
bool ActionExpansion::needsConfirm() const {
    return std::any_of(steps.begin(), steps.end(), [](const ActionStep& s) {
        return s.action.requiresConfirm();
    });
}
std::string ActionExpansion::describe() const {
    std::ostringstream o;
    o << "action expansion: " << steps.size() << " steps over " << totalSec()
      << "s" << (needsConfirm() ? " (needs confirm)" : "");
    for (const auto& s : steps)
        o << "\n  @" << s.atSec << "s seq" << s.sourceSeq << " cue"
          << fmtCue(s.sourceCue) << " d" << s.depth << ": "
          << s.action.describe();
    for (const auto& w : warnings) o << "\n  ! " << w;
    return o.str();
}

Status ActionBook::setActions(int seqId, double cueNumber,
                              std::vector<CueAction> actions) {
    if (seqId <= 0 || !finiteIn(cueNumber, 1e-9, 1e9))
        return Status::fail("actions: bad sequence/cue");
    for (const auto& a : actions) {
        if (!std::isfinite(a.value) || !finiteIn(a.delaySec, 0, 86400))
            return Status::fail("actions: bad value/delay");
        if (a.kind == ActionKind::SetMaster &&
            (a.target.empty() || !finiteIn(a.value, 0, 1)))
            return Status::fail("actions: master needs name and 0..1");
        if (a.kind == ActionKind::GotoCue && !finiteIn(a.cue, 1e-9, 1e9))
            return Status::fail("actions: goto needs a cue");
        if (a.kind == ActionKind::Wait && !finiteIn(a.value, 0, 86400))
            return Status::fail("actions: wait out of range");
        if (a.kind == ActionKind::PageChange &&
            (a.value < 1 || std::floor(a.value) != a.value))
            return Status::fail("actions: page must be a positive integer");
    }
    if (actions.empty()) byCue_.erase({seqId, cueNumber});
    else byCue_[{seqId, cueNumber}] = std::move(actions);
    return Status::success();
}
std::vector<CueAction> ActionBook::actions(int seqId, double cueNumber) const {
    auto it = byCue_.find({seqId, cueNumber});
    return it == byCue_.end() ? std::vector<CueAction>{} : it->second;
}
std::size_t ActionBook::actionCount() const {
    std::size_t n = 0;
    for (const auto& [k, v] : byCue_) n += v.size();
    return n;
}
std::vector<std::string> ActionBook::validate(
    const std::set<ExecId>& knownExecs, const std::set<int>& knownPages,
    const std::set<std::string>& knownMasters) const {
    std::vector<std::string> w;
    for (const auto& [key, acts] : byCue_)
        for (const auto& a : acts) {
            std::string where = "seq" + std::to_string(key.first) + " cue" +
                                fmtCue(key.second) + ": ";
            bool execAction = a.kind == ActionKind::Go ||
                              a.kind == ActionKind::GoBack ||
                              a.kind == ActionKind::Release ||
                              a.kind == ActionKind::GotoCue;
            if (execAction && !knownExecs.empty() && !knownExecs.count(a.exec))
                w.push_back(where + "unknown executor " +
                            std::to_string(a.exec.page) + "." +
                            std::to_string(a.exec.slot));
            if (a.kind == ActionKind::PageChange && !knownPages.empty() &&
                !knownPages.count((int)a.value))
                w.push_back(where + "unknown page " +
                            std::to_string((int)a.value));
            if (a.kind == ActionKind::SetMaster && !knownMasters.empty() &&
                !knownMasters.count(a.target))
                w.push_back(where + "unknown master " + a.target);
            if (a.requiresConfirm())
                w.push_back(where + a.describe() + " requires confirm");
        }
    return w;
}
namespace {
void expandRec(const ActionBook& book, int seqId, double cue, double at,
               int depth, int maxDepth,
               const std::map<ExecId, int>& execToSeq,
               const std::map<int, Sequence>& sequences,
               const std::map<ExecId, double>& current,
               std::vector<std::pair<int, double>>& stack,
               ActionExpansion& out) {
    if (depth > maxDepth) {
        out.warnings.push_back("depth cap at seq" + std::to_string(seqId) +
                               " cue" + fmtCue(cue));
        return;
    }
    if (std::find(stack.begin(), stack.end(),
                  std::make_pair(seqId, cue)) != stack.end()) {
        out.warnings.push_back("action cycle at seq" + std::to_string(seqId) +
                               " cue" + fmtCue(cue));
        return;
    }
    stack.push_back({seqId, cue});
    double t = at;
    for (const auto& a : book.actions(seqId, cue)) {
        t += std::max(0.0, a.delaySec);
        out.steps.push_back({t, a, seqId, cue, depth});
        if (a.kind == ActionKind::Wait) { t += std::max(0.0, a.value); continue; }
        std::optional<std::pair<int, double>> next;
        auto es = execToSeq.find(a.exec);
        if (a.kind == ActionKind::GotoCue) {
            if (es == execToSeq.end())
                out.warnings.push_back("goto: executor not mapped to a sequence");
            else next = {es->second, a.cue};
        } else if (a.kind == ActionKind::Go) {
            auto cur = current.find(a.exec);
            if (es != execToSeq.end() && cur != current.end()) {
                auto sq = sequences.find(es->second);
                if (sq != sequences.end()) {
                    std::optional<double> nxt;
                    for (const auto& c : sq->second.cues)
                        if (c.number > cur->second &&
                            (!nxt || c.number < *nxt)) nxt = c.number;
                    if (nxt) next = {es->second, *nxt};
                    else if (sq->second.loop && !sq->second.cues.empty())
                        next = {es->second, sq->second.cues.front().number};
                }
            }
        }
        if (next)
            expandRec(book, next->first, next->second, t, depth + 1, maxDepth,
                      execToSeq, sequences, current, stack, out);
    }
    stack.pop_back();
}
}  // namespace
ActionExpansion ActionBook::expand(
    int seqId, double cueNumber, const std::map<ExecId, int>& execToSeq,
    const std::map<int, Sequence>& sequences,
    const std::map<ExecId, double>& execCurrentCue, int maxDepth) const {
    ActionExpansion out;
    std::vector<std::pair<int, double>> stack;
    expandRec(*this, seqId, cueNumber, 0.0, 0, std::max(0, maxDepth),
              execToSeq, sequences, execCurrentCue, stack, out);
    std::stable_sort(out.steps.begin(), out.steps.end(),
                     [](const ActionStep& a, const ActionStep& b) {
                         return a.atSec < b.atSec;
                     });
    return out;
}
std::vector<std::string> ActionBook::findCycles(
    const std::map<ExecId, int>& execToSeq) const {
    using Node = std::pair<int, double>;
    std::map<Node, std::vector<Node>> edges;
    for (const auto& [key, acts] : byCue_)
        for (const auto& a : acts)
            if (a.kind == ActionKind::GotoCue) {
                auto es = execToSeq.find(a.exec);
                if (es != execToSeq.end())
                    edges[key].push_back({es->second, a.cue});
            }
    std::vector<std::string> out;
    std::map<Node, int> state;  // 1 = in stack, 2 = done
    std::function<void(const Node&)> dfs = [&](const Node& n) {
        state[n] = 1;
        for (const auto& m : edges[n]) {
            if (state[m] == 1)
                out.push_back("action cycle: seq" + std::to_string(n.first) +
                              " cue" + fmtCue(n.second) + " -> seq" +
                              std::to_string(m.first) + " cue" +
                              fmtCue(m.second));
            else if (state[m] == 0) dfs(m);
        }
        state[n] = 2;
    };
    for (const auto& [n, e] : edges) if (state[n] == 0) dfs(n);
    return out;
}
std::string ActionBook::describe() const {
    std::ostringstream o;
    o << "action book: " << cueCount() << " cues, " << actionCount()
      << " actions";
    for (const auto& [key, acts] : byCue_) {
        o << "\n  seq" << key.first << " cue" << fmtCue(key.second) << ":";
        for (const auto& a : acts) o << " [" << a.describe() << "]";
    }
    return o.str();
}
std::string ActionBook::serialize() const {
    std::ostringstream o;
    o << "LUMEN-PLAY4-ACTIONS 1\n";
    for (const auto& [key, acts] : byCue_)
        for (const auto& a : acts)
            o << key.first << '\t' << num(key.second) << '\t'
              << actionKindName(a.kind) << '\t' << a.exec.page << '\t'
              << a.exec.slot << '\t' << num(a.cue) << '\t' << num(a.value)
              << '\t' << num(a.delaySec) << '\t' << esc(a.target) << '\n';
    return o.str();
}
Status ActionBook::deserialize(const std::string& text) {
    auto ls = lines(text);
    if (ls.empty() || ls[0] != "LUMEN-PLAY4-ACTIONS 1")
        return Status::fail("actions: bad header");
    ActionBook tmp;
    std::map<std::pair<int, double>, std::vector<CueAction>> acc;
    for (std::size_t i = 1; i < ls.size(); ++i) {
        auto f = splitTabs(ls[i]);
        long long seq, page, slot;
        double cueNo, cue, value, delay;
        ActionKind kind;
        std::string target;
        if (f.size() != 9 || !parseInt(f[0], seq) || !parseNum(f[1], cueNo) ||
            !actionKindFromName(f[2], kind) || !parseInt(f[3], page) ||
            !parseInt(f[4], slot) || !parseNum(f[5], cue) ||
            !parseNum(f[6], value) || !parseNum(f[7], delay) ||
            !unesc(f[8], target))
            return Status::fail("actions: bad line " + std::to_string(i + 1));
        CueAction a;
        a.kind = kind; a.exec = {(int)page, (int)slot}; a.cue = cue;
        a.value = value; a.delaySec = delay; a.target = target;
        acc[{(int)seq, cueNo}].push_back(a);
    }
    for (const auto& [key, acts] : acc) {
        auto st = tmp.setActions(key.first, key.second, acts);
        if (!st) return st;
    }
    *this = std::move(tmp);
    return Status::success();
}

// --------------------------------------------------------- executor guard
std::string_view guardActionName(GuardAction a) noexcept {
    switch (a) {
        case GuardAction::Go: return "go";
        case GuardAction::GoBack: return "goback";
        case GuardAction::Release: return "release";
        case GuardAction::Toggle: return "toggle";
        case GuardAction::FlashOn: return "flash-on";
        case GuardAction::FlashOff: return "flash-off";
        case GuardAction::Blackout: return "blackout";
        case GuardAction::ReleaseAll: return "release-all";
        case GuardAction::KillOthers: return "kill-others";
        case GuardAction::PageChange: return "page";
    }
    return "go";
}
std::string GuardDecision::describe() const {
    std::string k = kind == Kind::Allow ? "allow"
                  : kind == Kind::Deny ? "deny"
                  : kind == Kind::NeedsConfirm ? "needs-confirm" : "queued";
    return k + (reason.empty() ? "" : ": " + reason) +
           (doublePress ? " (double press)" : "");
}
std::string GuardEvent::describe() const {
    std::string k = kind == Kind::FlashAutoRelease ? "flash auto-release"
                  : kind == Kind::QueuedGoReady ? "queued GO ready"
                                                : "confirm expired";
    return k + " exec " + std::to_string(exec.page) + "." +
           std::to_string(exec.slot);
}
Status ExecutorGuard::setConfig(GuardConfig cfg) {
    for (double v : {cfg.debounceSec, cfg.doublePressSec, cfg.longPressSec,
                     cfg.confirmWindowSec, cfg.maxFlashHoldSec,
                     cfg.goLockoutSec})
        if (!finiteIn(v, 0, 3600)) return Status::fail("guard: bad timing");
    if (cfg.auditCapacity == 0) return Status::fail("guard: audit capacity 0");
    cfg_ = std::move(cfg);
    return Status::success();
}
std::vector<std::string> ExecutorGuard::validate() const {
    std::vector<std::string> w;
    if (cfg_.doublePressSec < cfg_.debounceSec)
        w.push_back("double-press window shorter than debounce: doubles "
                    "can never register");
    if (cfg_.maxFlashHoldSec == 0)
        w.push_back("dead-man flash auto-release disabled");
    if (cfg_.confirmActions.empty())
        w.push_back("no actions require confirm");
    return w;
}
GuardDecision ExecutorGuard::decide(GuardDecision::Kind k, GuardAction a,
                                    ExecId e, const std::string& op,
                                    double now, std::string reason, bool dbl) {
    audit_.push_back({now, a, e, op, k, reason});
    while (audit_.size() > cfg_.auditCapacity) audit_.pop_front();
    return {k, std::move(reason), dbl};
}
GuardDecision ExecutorGuard::request(GuardAction action, ExecId exec,
                                     const std::string& operatorId,
                                     double now, double fadeRemainingSec) {
    if (!std::isfinite(now) || operatorId.empty())
        return decide(GuardDecision::Kind::Deny, action, exec, operatorId,
                      now, "bad clock/operator");
    auto own = owners_.find(exec);
    if (own != owners_.end() && own->second != operatorId)
        return decide(GuardDecision::Kind::Deny, action, exec, operatorId,
                      now, "executor owned by " + own->second);
    // Two-step confirm: first request arms, second inside window allows.
    if (cfg_.confirmActions.count(action)) {
        auto key = std::make_pair(exec, action);
        auto arm = confirmArms_.find(key);
        if (arm == confirmArms_.end() || now > arm->second.expiresAt ||
            arm->second.op != operatorId) {
            confirmArms_[key] = {operatorId, now + cfg_.confirmWindowSec};
            return decide(GuardDecision::Kind::NeedsConfirm, action, exec,
                          operatorId, now,
                          "confirm " + std::string(guardActionName(action)) +
                              " within " + num(cfg_.confirmWindowSec) + "s");
        }
        confirmArms_.erase(arm);
        lastAccepted_[key] = now;
        return decide(GuardDecision::Kind::Allow, action, exec, operatorId,
                      now, "confirmed");
    }
    auto key = std::make_pair(exec, action);
    auto last = lastAccepted_.find(key);
    bool dbl = last != lastAccepted_.end() &&
               now - last->second <= cfg_.doublePressSec &&
               now - last->second >= cfg_.debounceSec;
    if (last != lastAccepted_.end() &&
        now - last->second < cfg_.debounceSec &&
        action != GuardAction::FlashOff)
        return decide(GuardDecision::Kind::Deny, action, exec, operatorId,
                      now, "debounced");
    if (action == GuardAction::Go) {
        auto lg = lastGo_.find(exec);
        if (lg != lastGo_.end() && now - lg->second < cfg_.goLockoutSec)
            return decide(GuardDecision::Kind::Deny, action, exec, operatorId,
                          now, "GO lockout");
        if (fadeRemainingSec > 0 && cfg_.queueGoDuringFade) {
            if (queuedGo_.count(exec))
                return decide(GuardDecision::Kind::Deny, action, exec,
                              operatorId, now, "a GO is already queued");
            queuedGo_[exec] = {action, operatorId, now + fadeRemainingSec};
            return decide(GuardDecision::Kind::Queued, action, exec,
                          operatorId, now, "queued until fade completes", dbl);
        }
        lastGo_[exec] = now;
    }
    if (action == GuardAction::FlashOn) flashStart_[exec] = now;
    if (action == GuardAction::FlashOff) {
        auto fs = flashStart_.find(exec);
        if (fs != flashStart_.end()) {
            lastFlashHold_[exec] = now - fs->second;
            flashStart_.erase(fs);
        }
    }
    lastAccepted_[key] = now;
    return decide(GuardDecision::Kind::Allow, action, exec, operatorId, now,
                  "", dbl);
}
GuardDecision ExecutorGuard::confirm(GuardAction action, ExecId exec,
                                     const std::string& operatorId,
                                     double now) {
    auto key = std::make_pair(exec, action);
    auto arm = confirmArms_.find(key);
    if (arm == confirmArms_.end())
        return decide(GuardDecision::Kind::Deny, action, exec, operatorId,
                      now, "nothing armed to confirm");
    if (now > arm->second.expiresAt) {
        confirmArms_.erase(arm);
        return decide(GuardDecision::Kind::Deny, action, exec, operatorId,
                      now, "confirm window expired");
    }
    if (arm->second.op != operatorId)
        return decide(GuardDecision::Kind::Deny, action, exec, operatorId,
                      now, "armed by another operator");
    confirmArms_.erase(arm);
    lastAccepted_[key] = now;
    return decide(GuardDecision::Kind::Allow, action, exec, operatorId, now,
                  "confirmed");
}
void ExecutorGuard::press(ExecId exec, double now) { pressStart_[exec] = now; }
double ExecutorGuard::release(ExecId exec, double now) {
    auto it = pressStart_.find(exec);
    if (it == pressStart_.end()) return -1.0;
    double hold = now - it->second;
    pressStart_.erase(it);
    return hold;
}
bool ExecutorGuard::isLongPress(ExecId exec, double now) const {
    auto it = pressStart_.find(exec);
    return it != pressStart_.end() && now - it->second >= cfg_.longPressSec;
}
bool ExecutorGuard::flashHeld(ExecId exec) const {
    return flashStart_.count(exec) > 0;
}
double ExecutorGuard::lastFlashHoldSec(ExecId exec) const {
    auto it = lastFlashHold_.find(exec);
    return it == lastFlashHold_.end() ? -1.0 : it->second;
}
std::vector<GuardEvent> ExecutorGuard::tick(double now) {
    std::vector<GuardEvent> out;
    if (cfg_.maxFlashHoldSec > 0)
        for (auto it = flashStart_.begin(); it != flashStart_.end();) {
            if (now - it->second >= cfg_.maxFlashHoldSec) {
                lastFlashHold_[it->first] = now - it->second;
                out.push_back({GuardEvent::Kind::FlashAutoRelease, it->first,
                               GuardAction::FlashOff});
                it = flashStart_.erase(it);
            } else ++it;
        }
    for (auto it = queuedGo_.begin(); it != queuedGo_.end();) {
        if (now >= it->second.readyAt) {
            lastGo_[it->first] = now;
            out.push_back({GuardEvent::Kind::QueuedGoReady, it->first,
                           it->second.action});
            it = queuedGo_.erase(it);
        } else ++it;
    }
    for (auto it = confirmArms_.begin(); it != confirmArms_.end();) {
        if (now > it->second.expiresAt) {
            out.push_back({GuardEvent::Kind::ConfirmExpired, it->first.first,
                           it->first.second});
            it = confirmArms_.erase(it);
        } else ++it;
    }
    return out;
}
Status ExecutorGuard::lock(ExecId exec, const std::string& operatorId) {
    if (operatorId.empty()) return Status::fail("lock: empty operator");
    auto it = owners_.find(exec);
    if (it != owners_.end() && it->second != operatorId)
        return Status::fail("lock: owned by " + it->second);
    owners_[exec] = operatorId;
    return Status::success();
}
Status ExecutorGuard::unlock(ExecId exec, const std::string& operatorId) {
    auto it = owners_.find(exec);
    if (it == owners_.end()) return Status::success();
    if (it->second != operatorId)
        return Status::fail("unlock: owned by " + it->second);
    owners_.erase(it);
    return Status::success();
}
Status ExecutorGuard::steal(ExecId exec, const std::string& operatorId,
                            bool force) {
    if (operatorId.empty()) return Status::fail("steal: empty operator");
    auto it = owners_.find(exec);
    if (it != owners_.end() && it->second != operatorId && !force)
        return Status::fail("steal: owned by " + it->second +
                            " (force required)");
    owners_[exec] = operatorId;
    return Status::success();
}
std::optional<std::string> ExecutorGuard::owner(ExecId exec) const {
    auto it = owners_.find(exec);
    if (it == owners_.end()) return std::nullopt;
    return it->second;
}
std::string ExecutorGuard::describe() const {
    std::ostringstream o;
    o << "executor guard: " << owners_.size() << " locked, "
      << queuedGo_.size() << " queued GO, " << flashStart_.size()
      << " flash held, " << confirmArms_.size() << " confirm armed, audit "
      << audit_.size() << "/" << cfg_.auditCapacity;
    for (const auto& w : validate()) o << "\n  ! " << w;
    return o.str();
}

// ---------------------------------------------------- show log / rehearsal
std::string_view logKindName(LogKind k) noexcept {
    switch (k) {
        case LogKind::Go: return "go";
        case LogKind::GoBack: return "goback";
        case LogKind::Goto: return "goto";
        case LogKind::Release: return "release";
        case LogKind::PageChange: return "page";
        case LogKind::Blackout: return "blackout";
        case LogKind::Mark: return "mark";
        case LogKind::Trigger: return "trigger";
        case LogKind::Note: return "note";
    }
    return "go";
}
bool logKindFromName(std::string_view name, LogKind& out) {
    for (auto k : {LogKind::Go, LogKind::GoBack, LogKind::Goto,
                   LogKind::Release, LogKind::PageChange, LogKind::Blackout,
                   LogKind::Mark, LogKind::Trigger, LogKind::Note})
        if (logKindName(k) == name) { out = k; return true; }
    return false;
}
std::string_view noteSeverityName(NoteSeverity s) noexcept {
    switch (s) {
        case NoteSeverity::Info: return "info";
        case NoteSeverity::Fix: return "fix";
        case NoteSeverity::Blocker: return "blocker";
    }
    return "info";
}
Status ShowLog::record(LogEvent ev) {
    if (!std::isfinite(ev.wall) || ev.wall < 0 ||
        !(ev.tcSec == -1.0 || finiteIn(ev.tcSec, 0, 86400)))
        return Status::fail("log: bad time");
    if (!events_.empty() && ev.wall < events_.back().wall)
        return Status::fail("log: wall time went backwards");
    events_.push_back(std::move(ev));
    return Status::success();
}
Status ShowLog::go(ExecId exec, double cue, double wall, double tcSec) {
    if (!finiteIn(cue, 1e-9, 1e9)) return Status::fail("log: bad cue");
    return record({wall, tcSec, LogKind::Go, exec, cue, {}});
}
std::map<double, CueDwellStats> ShowLog::dwellStats(ExecId exec,
                                                    double now) const {
    std::map<double, CueDwellStats> out;
    std::optional<std::pair<double, double>> open;  // cue, since
    auto close = [&](double at) {
        if (!open) return;
        double dwell = std::max(0.0, at - open->second);
        auto& st = out[open->first];
        st.cue = open->first;
        if (st.visits == 0) st.minSec = st.maxSec = dwell;
        st.minSec = std::min(st.minSec, dwell);
        st.maxSec = std::max(st.maxSec, dwell);
        st.totalSec += dwell;
        ++st.visits;
        open.reset();
    };
    for (const auto& e : events_) {
        if (!(e.exec == exec)) continue;
        if (e.kind == LogKind::Go || e.kind == LogKind::Goto) {
            close(e.wall);
            open = {e.cue, e.wall};
        } else if (e.kind == LogKind::Release) {
            close(e.wall);
        }
    }
    if (open && now >= open->second) close(now);
    return out;
}
std::vector<double> ShowLog::missedCues(
    ExecId exec, const std::vector<double>& expected) const {
    std::set<double> seen;
    for (const auto& e : events_)
        if (e.exec == exec &&
            (e.kind == LogKind::Go || e.kind == LogKind::Goto))
            seen.insert(e.cue);
    std::vector<double> out;
    for (double c : expected) if (!seen.count(c)) out.push_back(c);
    return out;
}
std::vector<std::string> ShowLog::orderViolations(ExecId exec) const {
    std::vector<std::string> out;
    std::optional<double> last;
    bool gobackSince = false;
    for (const auto& e : events_) {
        if (!(e.exec == exec)) continue;
        if (e.kind == LogKind::GoBack) gobackSince = true;
        if (e.kind == LogKind::Release) { last.reset(); gobackSince = false; }
        if (e.kind == LogKind::Go) {
            if (last && e.cue <= *last && !gobackSince)
                out.push_back("cue " + fmtCue(e.cue) + " after cue " +
                              fmtCue(*last) + " without go-back at " +
                              num(e.wall) + "s");
            last = e.cue;
            gobackSince = false;
        }
        if (e.kind == LogKind::Goto) { last = e.cue; gobackSince = false; }
    }
    return out;
}
std::vector<PlanDeviation> ShowLog::compareToPlan(
    ExecId exec, const std::vector<std::pair<double, double>>& planned) const {
    std::vector<PlanDeviation> out;
    for (const auto& [cue, tc] : planned) {
        PlanDeviation d;
        d.cue = cue; d.plannedTc = tc;
        for (const auto& e : events_)
            if (e.exec == exec && e.cue == cue && e.tcSec >= 0 &&
                (e.kind == LogKind::Go || e.kind == LogKind::Goto ||
                 e.kind == LogKind::Trigger)) {
                d.actualTc = e.tcSec;
                break;
            }
        out.push_back(d);
    }
    return out;
}
double ShowLog::showDurationSec() const {
    return events_.size() < 2 ? 0.0
                              : events_.back().wall - events_.front().wall;
}
int ShowLog::countKind(LogKind k) const {
    return (int)std::count_if(events_.begin(), events_.end(),
                              [&](const LogEvent& e) { return e.kind == k; });
}
Status ShowLog::addNote(RehearsalNote note) {
    if (!finiteIn(note.cue, 1e-9, 1e9) || note.text.empty() ||
        !std::isfinite(note.wall))
        return Status::fail("note: bad cue/text/time");
    notes_.push_back(std::move(note));
    return Status::success();
}
Status ShowLog::resolveNotes(double cue) {
    bool any = false;
    for (auto& n : notes_)
        if (n.cue == cue && !n.resolved) { n.resolved = true; any = true; }
    return any ? Status::success()
               : Status::fail("note: no open notes on that cue");
}
std::vector<RehearsalNote> ShowLog::notesFor(double cue) const {
    std::vector<RehearsalNote> out;
    for (const auto& n : notes_) if (n.cue == cue) out.push_back(n);
    return out;
}
std::vector<RehearsalNote> ShowLog::openNotes(NoteSeverity minSeverity) const {
    std::vector<RehearsalNote> out;
    for (const auto& n : notes_)
        if (!n.resolved && (int)n.severity >= (int)minSeverity)
            out.push_back(n);
    std::stable_sort(out.begin(), out.end(),
                     [](const RehearsalNote& a, const RehearsalNote& b) {
                         if (a.severity != b.severity)
                             return (int)a.severity > (int)b.severity;
                         return a.cue < b.cue;
                     });
    return out;
}
std::vector<RehearsalNote> ShowLog::searchNotes(std::string_view needle) const {
    std::vector<RehearsalNote> out;
    std::string n = lower(std::string(needle));
    for (const auto& note : notes_)
        if (n.empty() || lower(note.text).find(n) != std::string::npos)
            out.push_back(note);
    return out;
}
std::string ShowLog::describe() const {
    std::ostringstream o;
    o << "show log: " << events_.size() << " events over "
      << showDurationSec() << "s, " << countKind(LogKind::Go) << " GO, "
      << openNotes().size() << " open notes ("
      << openNotes(NoteSeverity::Blocker).size() << " blocker)";
    return o.str();
}
std::string ShowLog::serialize() const {
    std::ostringstream o;
    o << "LUMEN-PLAY4-SHOWLOG 1\n";
    for (const auto& e : events_)
        o << "E\t" << num(e.wall) << '\t' << num(e.tcSec) << '\t'
          << logKindName(e.kind) << '\t' << e.exec.page << '\t' << e.exec.slot
          << '\t' << num(e.cue) << '\t' << esc(e.text) << '\n';
    for (const auto& n : notes_)
        o << "N\t" << num(n.cue) << '\t' << num(n.wall) << '\t'
          << (int)n.severity << '\t' << (n.resolved ? 1 : 0) << '\t'
          << esc(n.text) << '\n';
    return o.str();
}
Status ShowLog::deserialize(const std::string& text) {
    auto ls = lines(text);
    if (ls.empty() || ls[0] != "LUMEN-PLAY4-SHOWLOG 1")
        return Status::fail("showlog: bad header");
    ShowLog tmp;
    for (std::size_t i = 1; i < ls.size(); ++i) {
        auto f = splitTabs(ls[i]);
        if (!f.empty() && f[0] == "E") {
            double wall, tc, cue;
            long long page, slot;
            LogKind kind;
            std::string txt;
            if (f.size() != 8 || !parseNum(f[1], wall) || !parseNum(f[2], tc) ||
                !logKindFromName(f[3], kind) || !parseInt(f[4], page) ||
                !parseInt(f[5], slot) || !parseNum(f[6], cue) ||
                !unesc(f[7], txt))
                return Status::fail("showlog: bad event line " +
                                    std::to_string(i + 1));
            auto st = tmp.record({wall, tc, kind, {(int)page, (int)slot},
                                  cue, txt});
            if (!st) return st;
        } else if (!f.empty() && f[0] == "N") {
            double cue, wall;
            long long sev, res;
            std::string txt;
            if (f.size() != 6 || !parseNum(f[1], cue) ||
                !parseNum(f[2], wall) || !parseInt(f[3], sev) ||
                sev < 0 || sev > 2 || !parseInt(f[4], res) ||
                (res != 0 && res != 1) || !unesc(f[5], txt))
                return Status::fail("showlog: bad note line " +
                                    std::to_string(i + 1));
            auto st = tmp.addNote({cue, wall, (NoteSeverity)sev, txt, res == 1});
            if (!st) return st;
        } else {
            return Status::fail("showlog: unknown line " +
                                std::to_string(i + 1));
        }
    }
    *this = std::move(tmp);
    return Status::success();
}

namespace {
std::string triggerText(const Cue& c) {
    switch (c.timing.trigger) {
        case pb::TriggerMode::Go: return "GO";
        case pb::TriggerMode::Follow:
            return "follow " + num(std::max(0.0, c.timing.followTime)) + "s";
        case pb::TriggerMode::Timecode:
            return "TC " + num(c.timing.timecodeSec) + "s";
    }
    return "GO";
}
std::string csvCell(const std::string& s) {
    if (s.find_first_of(",\"\n") == std::string::npos) return s;
    std::string o = "\"";
    for (char c : s) { if (c == '"') o += "\"\""; else o += c; }
    return o + "\"";
}
std::vector<Cue> sortedCues(const Sequence& seq) {
    auto cues = seq.cues;
    std::sort(cues.begin(), cues.end(),
              [](const Cue& a, const Cue& b) { return a.number < b.number; });
    return cues;
}
}  // namespace
std::string cueSheet(const Sequence& seq, const ShowLog* log) {
    std::ostringstream o;
    o << "Cue sheet: " << seq.name << " (seq " << seq.id << ", "
      << (seq.tracking ? "tracking" : "cue-only") << ")\n";
    o << "Cue\tName\tDelay\tFadeIn\tFadeOut\tTrigger\tNotes\n";
    for (const auto& c : sortedCues(seq)) {
        o << fmtCue(c.number) << '\t' << c.name << '\t' << c.timing.delayIn
          << '\t' << c.timing.fadeIn << '\t' << c.timing.fadeOut << '\t'
          << triggerText(c) << '\t';
        if (log) {
            bool first = true;
            for (const auto& n : log->notesFor(c.number)) {
                if (n.resolved) continue;
                if (!first) o << "; ";
                o << "[" << noteSeverityName(n.severity) << "] " << n.text;
                first = false;
            }
        }
        o << '\n';
    }
    return o.str();
}
std::string cueSheetCsv(const Sequence& seq, const ShowLog* log) {
    std::ostringstream o;
    o << "cue,name,delay_in,fade_in,fade_out,trigger,block,open_notes\n";
    for (const auto& c : sortedCues(seq)) {
        std::string notes;
        if (log)
            for (const auto& n : log->notesFor(c.number))
                if (!n.resolved) {
                    if (!notes.empty()) notes += "; ";
                    notes += "[" + std::string(noteSeverityName(n.severity)) +
                             "] " + n.text;
                }
        o << fmtCue(c.number) << ',' << csvCell(c.name) << ','
          << num(c.timing.delayIn) << ',' << num(c.timing.fadeIn) << ','
          << num(c.timing.fadeOut) << ',' << csvCell(triggerText(c)) << ','
          << (c.block ? 1 : 0) << ',' << csvCell(notes) << '\n';
    }
    return o.str();
}

// ------------------------------------------------------------ checkpoints
const ExecSnapshot* Checkpoint::find(ExecId id) const {
    for (const auto& e : executors) if (e.id == id) return &e;
    return nullptr;
}
std::vector<std::string> Checkpoint::validate(
    const std::set<ExecId>& knownExecs, const std::set<int>& knownSeqs) const {
    std::vector<std::string> w;
    if (name.empty()) w.push_back("checkpoint has no name");
    if (page < 1) w.push_back("checkpoint page < 1");
    if (!finiteIn(grandMaster, 0, 1)) w.push_back("grand master outside 0..1");
    std::set<ExecId> seen;
    for (const auto& e : executors) {
        std::string where = "exec " + std::to_string(e.id.page) + "." +
                            std::to_string(e.id.slot) + ": ";
        if (!seen.insert(e.id).second) w.push_back(where + "duplicate");
        if (!knownExecs.empty() && !knownExecs.count(e.id))
            w.push_back(where + "unknown executor");
        if (e.seqId != 0 && !knownSeqs.empty() && !knownSeqs.count(e.seqId))
            w.push_back(where + "unknown sequence " +
                        std::to_string(e.seqId));
        if (!finiteIn(e.fader, 0, 1)) w.push_back(where + "fader outside 0..1");
        if (e.active && e.seqId == 0)
            w.push_back(where + "active but unassigned");
        if (e.active && e.cue <= 0) w.push_back(where + "active but no cue");
    }
    return w;
}
std::string Checkpoint::describe() const {
    std::ostringstream o;
    int active = 0;
    for (const auto& e : executors) if (e.active) ++active;
    o << "checkpoint '" << name << "' @" << takenAt << "s page " << page
      << " GM " << grandMaster << (blackout ? " BLACKOUT" : "") << ": "
      << active << "/" << executors.size() << " executors active";
    return o.str();
}
std::vector<CheckpointChange> diffCheckpoints(const Checkpoint& from,
                                              const Checkpoint& to) {
    std::vector<CheckpointChange> out;
    if (from.page != to.page)
        out.push_back({{0, 0}, "page " + std::to_string(from.page) + " -> " +
                                   std::to_string(to.page)});
    if (from.grandMaster != to.grandMaster)
        out.push_back({{0, 0}, "grand master " + num(from.grandMaster) +
                                   " -> " + num(to.grandMaster)});
    if (from.blackout != to.blackout)
        out.push_back({{0, 0}, std::string("blackout ") +
                                   (from.blackout ? "on" : "off") + " -> " +
                                   (to.blackout ? "on" : "off")});
    std::set<ExecId> ids;
    for (const auto& e : from.executors) ids.insert(e.id);
    for (const auto& e : to.executors) ids.insert(e.id);
    for (ExecId id : ids) {
        const auto* a = from.find(id);
        const auto* b = to.find(id);
        ExecSnapshot empty;
        empty.id = id;
        const ExecSnapshot& x = a ? *a : empty;
        const ExecSnapshot& y = b ? *b : empty;
        if (x == y) continue;
        std::ostringstream o;
        o << "seq" << x.seqId << " cue" << fmtCue(x.cue) << " fader "
          << x.fader << (x.active ? " active" : " off") << " -> seq"
          << y.seqId << " cue" << fmtCue(y.cue) << " fader " << y.fader
          << (y.active ? " active" : " off");
        out.push_back({id, o.str()});
    }
    return out;
}
std::string RestoreStep::describe() const {
    std::ostringstream o;
    switch (kind) {
        case RestoreStepKind::PageChange: o << "page " << (int)value; break;
        case RestoreStepKind::Release:
            o << "release exec " << exec.page << "." << exec.slot; break;
        case RestoreStepKind::GotoCue:
            o << "goto exec " << exec.page << "." << exec.slot << " cue "
              << fmtCue(value); break;
        case RestoreStepKind::SetFader:
            o << "fader exec " << exec.page << "." << exec.slot << " = "
              << value; break;
        case RestoreStepKind::GrandMaster: o << "grand master " << value; break;
        case RestoreStepKind::Blackout:
            o << "blackout " << (value > 0.5 ? "on" : "off"); break;
    }
    if (fadeSec > 0) o << " (fade " << fadeSec << "s)";
    return o.str();
}
std::vector<RestoreStep> restorePlan(const Checkpoint& from,
                                     const Checkpoint& to, double fadeSec) {
    std::vector<RestoreStep> steps;
    double fade = finiteIn(fadeSec, 0, 3600) ? fadeSec : 0.0;
    if (from.page != to.page)
        steps.push_back({RestoreStepKind::PageChange, {0, 0},
                         (double)to.page, 0.0});
    std::set<ExecId> ids;
    for (const auto& e : from.executors) ids.insert(e.id);
    for (const auto& e : to.executors) ids.insert(e.id);
    auto snap = [](const Checkpoint& cp, ExecId id) {
        const auto* e = cp.find(id);
        ExecSnapshot empty;
        empty.id = id;
        return e ? *e : empty;
    };
    // 1. Releases first: anything active now that must end dark (or move
    //    to a different sequence) goes out before new looks come in.
    for (ExecId id : ids) {
        auto x = snap(from, id), y = snap(to, id);
        if (x.active && (!y.active || x.seqId != y.seqId))
            steps.push_back({RestoreStepKind::Release, id, 0.0, fade});
    }
    // 2. Gotos for executors that must be active on a (new) cue.
    for (ExecId id : ids) {
        auto x = snap(from, id), y = snap(to, id);
        if (y.active && y.cue > 0 &&
            (!x.active || x.seqId != y.seqId || x.cue != y.cue))
            steps.push_back({RestoreStepKind::GotoCue, id, y.cue, fade});
    }
    // 3. Faders.
    for (ExecId id : ids) {
        auto x = snap(from, id), y = snap(to, id);
        if (x.fader != y.fader)
            steps.push_back({RestoreStepKind::SetFader, id,
                             clamp01(y.fader), fade});
    }
    if (from.grandMaster != to.grandMaster)
        steps.push_back({RestoreStepKind::GrandMaster, {0, 0},
                         clamp01(to.grandMaster), fade});
    if (from.blackout != to.blackout)
        steps.push_back({RestoreStepKind::Blackout, {0, 0},
                         to.blackout ? 1.0 : 0.0, 0.0});
    return steps;
}
Status CheckpointBank::add(Checkpoint cp) {
    if (cp.name.empty()) return Status::fail("checkpoint: empty name");
    auto w = cp.validate();
    // Structural problems (not unknown-ref warnings) block storage.
    for (const auto& s : w)
        if (s.find("outside") != std::string::npos ||
            s.find("duplicate") != std::string::npos ||
            s.find("page < 1") != std::string::npos)
            return Status::fail("checkpoint: " + s);
    byName_[cp.name] = std::move(cp);
    return Status::success();
}
Status CheckpointBank::remove(const std::string& name) {
    return byName_.erase(name) ? Status::success()
                               : Status::fail("checkpoint: unknown name");
}
const Checkpoint* CheckpointBank::get(const std::string& name) const {
    auto it = byName_.find(name);
    return it == byName_.end() ? nullptr : &it->second;
}
std::vector<std::string> CheckpointBank::names() const {
    std::vector<std::string> out;
    for (const auto& [n, cp] : byName_) out.push_back(n);
    return out;
}
std::string CheckpointBank::describe() const {
    std::ostringstream o;
    o << "checkpoints: " << byName_.size();
    for (const auto& [n, cp] : byName_) o << "\n  " << cp.describe();
    return o.str();
}
std::string CheckpointBank::serialize() const {
    std::ostringstream o;
    o << "LUMEN-PLAY4-CHECKPOINTS 1\n";
    for (const auto& [n, cp] : byName_) {
        o << "C\t" << esc(cp.name) << '\t' << num(cp.takenAt) << '\t'
          << cp.page << '\t' << num(cp.grandMaster) << '\t'
          << (cp.blackout ? 1 : 0) << '\n';
        for (const auto& e : cp.executors)
            o << "X\t" << esc(cp.name) << '\t' << e.id.page << '\t'
              << e.id.slot << '\t' << e.seqId << '\t' << num(e.cue) << '\t'
              << num(e.fader) << '\t' << (e.active ? 1 : 0) << '\t'
              << e.priority << '\n';
    }
    return o.str();
}
Status CheckpointBank::deserialize(const std::string& text) {
    auto ls = lines(text);
    if (ls.empty() || ls[0] != "LUMEN-PLAY4-CHECKPOINTS 1")
        return Status::fail("checkpoints: bad header");
    CheckpointBank tmp;
    std::map<std::string, Checkpoint> acc;
    for (std::size_t i = 1; i < ls.size(); ++i) {
        auto f = splitTabs(ls[i]);
        if (!f.empty() && f[0] == "C") {
            std::string name;
            double taken, gm;
            long long page, blackout;
            if (f.size() != 6 || !unesc(f[1], name) || name.empty() ||
                !parseNum(f[2], taken) || !parseInt(f[3], page) ||
                !parseNum(f[4], gm) || !parseInt(f[5], blackout) ||
                (blackout != 0 && blackout != 1) || acc.count(name))
                return Status::fail("checkpoints: bad line " +
                                    std::to_string(i + 1));
            Checkpoint cp;
            cp.name = name; cp.takenAt = taken; cp.page = (int)page;
            cp.grandMaster = gm; cp.blackout = blackout == 1;
            acc[name] = cp;
        } else if (!f.empty() && f[0] == "X") {
            std::string name;
            long long page, slot, seq, active, prio;
            double cue, fader;
            if (f.size() != 9 || !unesc(f[1], name) || !acc.count(name) ||
                !parseInt(f[2], page) || !parseInt(f[3], slot) ||
                !parseInt(f[4], seq) || !parseNum(f[5], cue) ||
                !parseNum(f[6], fader) || !parseInt(f[7], active) ||
                (active != 0 && active != 1) || !parseInt(f[8], prio))
                return Status::fail("checkpoints: bad line " +
                                    std::to_string(i + 1));
            ExecSnapshot e;
            e.id = {(int)page, (int)slot}; e.seqId = (int)seq; e.cue = cue;
            e.fader = fader; e.active = active == 1; e.priority = (int)prio;
            acc[name].executors.push_back(e);
        } else {
            return Status::fail("checkpoints: unknown line " +
                                std::to_string(i + 1));
        }
    }
    for (auto& [n, cp] : acc) {
        auto st = tmp.add(std::move(cp));
        if (!st) return st;
    }
    *this = std::move(tmp);
    return Status::success();
}

}  // namespace lumen::play4
