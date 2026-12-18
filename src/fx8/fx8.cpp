// LUMEN fx8 — effect performance layer (depth 8). See fx8.hpp.
// Demo-safe model code: no output paths, deterministic, allocation-free
// CookedShow8::evaluate() (all scratch preallocated at cook).
#include "lumen/fx8/fx8.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <limits>
#include <set>
#include <sstream>

namespace lumen::fx8 {
namespace {

double clamp01(double v) noexcept {
    if (std::isnan(v)) return 0.0;
    return std::clamp(v, 0.0, 1.0);
}
bool finite(double v) noexcept { return std::isfinite(v); }
std::string lower(std::string_view s) {
    std::string r(s);
    for (char& c : r) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return r;
}
bool containsCi(std::string_view hay, std::string_view needle) {
    return lower(hay).find(lower(needle)) != std::string::npos;
}
std::string fmt(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}
std::string quote(std::string_view s) {
    std::string r = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') r += '\\';
        if (c == '\n') { r += "\\n"; continue; }
        r += c;
    }
    r += '"';
    return r;
}
// Split a line into tokens honouring "quoted strings" (with \" \\ \n).
bool tokenize(std::string_view line, std::vector<std::string>& out) {
    out.clear();
    std::size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && std::isspace(static_cast<unsigned char>(line[i]))) ++i;
        if (i >= line.size()) break;
        std::string tok;
        while (i < line.size() && !std::isspace(static_cast<unsigned char>(line[i]))) {
            if (line[i] == '"') {
                ++i;
                bool closed = false;
                while (i < line.size()) {
                    char c = line[i++];
                    if (c == '\\' && i < line.size()) {
                        char e = line[i++];
                        tok += (e == 'n' ? '\n' : e);
                    } else if (c == '"') { closed = true; break; }
                    else tok += c;
                }
                if (!closed) return false;
            } else {
                tok += line[i++];
            }
        }
        out.push_back(std::move(tok));
    }
    return true;
}
struct Kv {
    std::map<std::string, std::string> m;
    bool has(std::string_view k) const { return m.count(std::string(k)) != 0; }
    std::string str(std::string_view k, std::string_view dflt = "") const {
        auto it = m.find(std::string(k));
        return it == m.end() ? std::string(dflt) : it->second;
    }
    double num(std::string_view k, double dflt = 0) const {
        auto it = m.find(std::string(k));
        if (it == m.end()) return dflt;
        try { return std::stod(it->second); } catch (...) { return dflt; }
    }
    long long integer(std::string_view k, long long dflt = 0) const {
        return static_cast<long long>(num(k, static_cast<double>(dflt)));
    }
    bool boolean(std::string_view k, bool dflt = false) const {
        auto it = m.find(std::string(k));
        if (it == m.end()) return dflt;
        return it->second == "1" || it->second == "true";
    }
};
bool parseKv(const std::vector<std::string>& toks, std::size_t from, Kv& kv) {
    for (std::size_t i = from; i < toks.size(); ++i) {
        auto eq = toks[i].find('=');
        if (eq == std::string::npos || eq == 0) return false;
        kv.m[toks[i].substr(0, eq)] = toks[i].substr(eq + 1);
    }
    return true;
}
std::vector<int> parseIntList(std::string_view s) {
    std::vector<int> r;
    std::stringstream ss{std::string(s)};
    std::string part;
    while (std::getline(ss, part, ','))
        if (!part.empty()) { try { r.push_back(std::stoi(part)); } catch (...) {} }
    return r;
}
std::string joinInts(const std::vector<int>& v) {
    std::string r;
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (i) r += ',';
        r += std::to_string(v[i]);
    }
    return r;
}
template <typename T>
std::string joinNums(const std::vector<T>& v) {
    std::string r;
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (i) r += ',';
        r += std::to_string(static_cast<long long>(v[i]));
    }
    return r;
}

} // namespace

// ------------------------------------------------------------------ helpers
std::string_view fadeCurveName(FadeCurve c) noexcept {
    switch (c) {
        case FadeCurve::Linear: return "linear";
        case FadeCurve::Smooth: return "smooth";
        case FadeCurve::Exponential: return "exponential";
        case FadeCurve::SCurve: return "scurve";
        case FadeCurve::Step: return "step";
        case FadeCurve::Log: return "log";
    }
    return "linear";
}
bool fadeCurveFromName(std::string_view name, FadeCurve& out) noexcept {
    for (auto c : {FadeCurve::Linear, FadeCurve::Smooth, FadeCurve::Exponential,
                   FadeCurve::SCurve, FadeCurve::Step, FadeCurve::Log})
        if (fadeCurveName(c) == name) { out = c; return true; }
    return false;
}
double fadeCurveValue(FadeCurve c, double t) noexcept {
    t = clamp01(t);
    switch (c) {
        case FadeCurve::Linear: return t;
        case FadeCurve::Smooth: return t * t * (3.0 - 2.0 * t);
        case FadeCurve::Exponential: return t * t * t;
        case FadeCurve::SCurve: { // smootherstep
            return t * t * t * (t * (t * 6.0 - 15.0) + 10.0);
        }
        case FadeCurve::Step: return t >= 1.0 ? 1.0 : 0.0;
        case FadeCurve::Log: return std::sqrt(t);
    }
    return t;
}
double quantizeBeat(double beat, double quantum) noexcept {
    if (!(quantum > 0) || !finite(beat)) return beat;
    double q = std::ceil(beat / quantum - 1e-9) * quantum;
    return q < beat ? beat : q;
}
bool isIntensityAttr(AttributeId a) noexcept {
    return a == attr::Dimmer || a == attr::Red || a == attr::Green ||
           a == attr::Blue || a == attr::White || a == attr::Amber ||
           a == attr::Uv;
}
std::string_view releaseModeName(ReleaseMode m) noexcept {
    switch (m) {
        case ReleaseMode::Fade: return "fade";
        case ReleaseMode::Stomp: return "stomp";
        case ReleaseMode::Hold: return "hold";
    }
    return "fade";
}
bool releaseModeFromName(std::string_view name, ReleaseMode& out) noexcept {
    for (auto m : {ReleaseMode::Fade, ReleaseMode::Stomp, ReleaseMode::Hold})
        if (releaseModeName(m) == name) { out = m; return true; }
    return false;
}
std::string_view maskModeName(MaskMode8 m) noexcept {
    switch (m) {
        case MaskMode8::All: return "all";
        case MaskMode8::Odd: return "odd";
        case MaskMode8::Even: return "even";
        case MaskMode8::EveryN: return "everyn";
        case MaskMode8::Range: return "range";
        case MaskMode8::Group: return "group";
        case MaskMode8::ExplicitIds: return "explicit";
    }
    return "all";
}
bool maskModeFromName(std::string_view name, MaskMode8& out) noexcept {
    for (auto m : {MaskMode8::All, MaskMode8::Odd, MaskMode8::Even,
                   MaskMode8::EveryN, MaskMode8::Range, MaskMode8::Group,
                   MaskMode8::ExplicitIds})
        if (maskModeName(m) == name) { out = m; return true; }
    return false;
}
std::string_view arbitrationName(Arbitration a) noexcept {
    switch (a) {
        case Arbitration::Priority: return "priority";
        case Arbitration::Ltp: return "ltp";
        case Arbitration::Htp: return "htp";
    }
    return "priority";
}
bool arbitrationFromName(std::string_view name, Arbitration& out) noexcept {
    for (auto a : {Arbitration::Priority, Arbitration::Ltp, Arbitration::Htp})
        if (arbitrationName(a) == name) { out = a; return true; }
    return false;
}
std::string_view instanceStateName(InstanceState s) noexcept {
    switch (s) {
        case InstanceState::Idle: return "idle";
        case InstanceState::DelayIn: return "delayin";
        case InstanceState::FadingIn: return "fadingin";
        case InstanceState::Running: return "running";
        case InstanceState::Paused: return "paused";
        case InstanceState::DelayOut: return "delayout";
        case InstanceState::FadingOut: return "fadingout";
    }
    return "idle";
}
std::string_view commandName(CommandKind c) noexcept {
    switch (c) {
        case CommandKind::Go: return "go";
        case CommandKind::Release: return "release";
        case CommandKind::Stomp: return "stomp";
        case CommandKind::Toggle: return "toggle";
        case CommandKind::Pause: return "pause";
        case CommandKind::Resume: return "resume";
        case CommandKind::Restart: return "restart";
        case CommandKind::FlashOn: return "flashon";
        case CommandKind::FlashOff: return "flashoff";
        case CommandKind::KillOthers: return "killothers";
        case CommandKind::ReleaseAll: return "releaseall";
    }
    return "go";
}
bool commandFromName(std::string_view name, CommandKind& out) noexcept {
    for (auto c : {CommandKind::Go, CommandKind::Release, CommandKind::Stomp,
                   CommandKind::Toggle, CommandKind::Pause, CommandKind::Resume,
                   CommandKind::Restart, CommandKind::FlashOn, CommandKind::FlashOff,
                   CommandKind::KillOthers, CommandKind::ReleaseAll})
        if (commandName(c) == name) { out = c; return true; }
    return false;
}

// ------------------------------------------------------------------ timeline
int Timeline8::addClip(Clip8 c) {
    if (clips.size() >= kMaxClips) return -1;
    clips.push_back(std::move(c));
    return static_cast<int>(clips.size()) - 1;
}
bool Timeline8::removeClip(std::size_t i) {
    if (i >= clips.size() || clips[i].locked) return false;
    clips.erase(clips.begin() + static_cast<long>(i));
    return true;
}
int Timeline8::duplicateClip(std::size_t i, double offsetBeats) {
    if (i >= clips.size() || clips.size() >= kMaxClips) return -1;
    Clip8 c = clips[i];
    c.startBeat += offsetBeats;
    c.locked = false;
    clips.push_back(std::move(c));
    return static_cast<int>(clips.size()) - 1;
}
bool Timeline8::moveClip(std::size_t i, double startBeat, int track) {
    if (i >= clips.size() || clips[i].locked || !finite(startBeat)) return false;
    clips[i].startBeat = std::max(0.0, startBeat);
    clips[i].track = std::max(0, track);
    return true;
}
bool Timeline8::trimClip(std::size_t i, double startBeat, double lengthBeats) {
    if (i >= clips.size() || clips[i].locked) return false;
    if (!finite(startBeat) || !finite(lengthBeats) || lengthBeats <= 0) return false;
    clips[i].startBeat = std::max(0.0, startBeat);
    clips[i].lengthBeats = lengthBeats;
    return true;
}
int Timeline8::splitClip(std::size_t i, double atBeat) {
    if (i >= clips.size() || clips[i].locked || clips.size() >= kMaxClips) return -1;
    Clip8& c = clips[i];
    if (!(atBeat > c.startBeat && atBeat < c.startBeat + c.lengthBeats)) return -1;
    Clip8 tail = c;
    tail.startBeat = atBeat;
    tail.lengthBeats = c.startBeat + c.lengthBeats - atBeat;
    tail.fadeInBeats = 0;
    c.lengthBeats = atBeat - c.startBeat;
    c.fadeOutBeats = 0;
    clips.push_back(std::move(tail));
    return static_cast<int>(clips.size()) - 1;
}
int Timeline8::addMarker(Marker8 m) {
    markers.push_back(m);
    std::stable_sort(markers.begin(), markers.end(),
                     [](const Marker8& a, const Marker8& b) { return a.beat < b.beat; });
    for (std::size_t i = 0; i < markers.size(); ++i)
        if (markers[i].beat == m.beat && markers[i].name == m.name &&
            markers[i].section == m.section)
            return static_cast<int>(i);
    return static_cast<int>(markers.size()) - 1;
}
bool Timeline8::removeMarker(std::size_t i) {
    if (i >= markers.size()) return false;
    markers.erase(markers.begin() + static_cast<long>(i));
    return true;
}
void Timeline8::setTempo(std::vector<TempoSegment> segs) {
    if (segs.empty()) segs.push_back({0, 120});
    std::stable_sort(segs.begin(), segs.end(),
                     [](const TempoSegment& a, const TempoSegment& b) {
                         return a.startBeat < b.startBeat;
                     });
    for (auto& s : segs) {
        s.startBeat = std::max(0.0, finite(s.startBeat) ? s.startBeat : 0.0);
        s.bpm = std::clamp(finite(s.bpm) ? s.bpm : 120.0, 20.0, 400.0);
    }
    if (segs.front().startBeat > 0) segs.insert(segs.begin(), {0, segs.front().bpm});
    tempo = std::move(segs);
}
double Timeline8::bpmAt(double beat) const noexcept {
    double bpm = tempo.empty() ? 120.0 : tempo.front().bpm;
    for (const auto& s : tempo)
        if (beat >= s.startBeat) bpm = s.bpm;
    return std::clamp(bpm, 20.0, 400.0);
}
double Timeline8::beatToSec(double beat) const noexcept {
    if (beat <= 0) return 0;
    double sec = 0, prevBeat = 0, prevBpm = bpmAt(0);
    for (const auto& s : tempo) {
        if (s.startBeat <= 0) { prevBpm = s.bpm; continue; }
        if (beat <= s.startBeat) break;
        sec += (s.startBeat - prevBeat) * 60.0 / prevBpm;
        prevBeat = s.startBeat;
        prevBpm = s.bpm;
    }
    sec += (beat - prevBeat) * 60.0 / prevBpm;
    return sec;
}
double Timeline8::secToBeat(double sec) const noexcept {
    if (sec <= 0) return 0;
    double remain = sec, prevBeat = 0, prevBpm = bpmAt(0);
    for (const auto& s : tempo) {
        if (s.startBeat <= 0) { prevBpm = s.bpm; continue; }
        double segSec = (s.startBeat - prevBeat) * 60.0 / prevBpm;
        if (remain <= segSec) return prevBeat + remain * prevBpm / 60.0;
        remain -= segSec;
        prevBeat = s.startBeat;
        prevBpm = s.bpm;
    }
    return prevBeat + remain * prevBpm / 60.0;
}
double Timeline8::durationBeats() const noexcept {
    double d = 0;
    for (const auto& c : clips) d = std::max(d, c.startBeat + c.lengthBeats);
    for (const auto& m : markers) d = std::max(d, m.beat);
    return d;
}
std::vector<std::size_t> Timeline8::activeAt(double beat) const {
    std::vector<std::size_t> r;
    for (std::size_t i = 0; i < clips.size(); ++i) {
        const Clip8& c = clips[i];
        if (c.enabled && beat >= c.startBeat && beat < c.startBeat + c.lengthBeats)
            r.push_back(i);
    }
    return r;
}
double Timeline8::clipLevelAt(const Clip8& c, double beat) const noexcept {
    if (!c.enabled || beat < c.startBeat || beat >= c.startBeat + c.lengthBeats)
        return 0;
    double lvl = clamp01(c.level);
    if (c.fadeInBeats > 0)
        lvl *= clamp01((beat - c.startBeat) / c.fadeInBeats);
    if (c.fadeOutBeats > 0)
        lvl *= clamp01((c.startBeat + c.lengthBeats - beat) / c.fadeOutBeats);
    return lvl;
}
std::vector<TimelineEvent> Timeline8::eventsBetween(double b0, double b1) const {
    std::vector<TimelineEvent> r;
    if (!(b1 > b0)) return r;
    for (std::size_t i = 0; i < clips.size(); ++i) {
        const Clip8& c = clips[i];
        if (!c.enabled) continue;
        if (c.startBeat > b0 && c.startBeat <= b1)
            r.push_back({c.startBeat, TimelineEventKind::ClipEnter, i});
        double end = c.startBeat + c.lengthBeats;
        if (end > b0 && end <= b1)
            r.push_back({end, TimelineEventKind::ClipExit, i});
    }
    for (std::size_t i = 0; i < markers.size(); ++i)
        if (markers[i].beat > b0 && markers[i].beat <= b1)
            r.push_back({markers[i].beat, TimelineEventKind::Marker, i});
    std::stable_sort(r.begin(), r.end(), [](const TimelineEvent& a, const TimelineEvent& b) {
        if (a.beat != b.beat) return a.beat < b.beat;
        return static_cast<int>(a.kind) < static_cast<int>(b.kind);
    });
    return r;
}
const Marker8* Timeline8::markerAtOrBefore(double beat) const noexcept {
    const Marker8* best = nullptr;
    for (const auto& m : markers)
        if (m.beat <= beat && (!best || m.beat >= best->beat)) best = &m;
    return best;
}
std::vector<Issue> Timeline8::validate(std::size_t instanceCount) const {
    std::vector<Issue> r;
    for (std::size_t i = 0; i < clips.size(); ++i) {
        const Clip8& c = clips[i];
        std::string p = "clip " + std::to_string(i) + " '" + c.name + "': ";
        if (c.instance < 0 || static_cast<std::size_t>(c.instance) >= instanceCount)
            r.push_back({true, p + "instance index out of range"});
        if (!finite(c.startBeat) || c.startBeat < 0)
            r.push_back({true, p + "negative start beat"});
        if (!finite(c.lengthBeats) || c.lengthBeats <= 0)
            r.push_back({true, p + "non-positive length"});
        if (c.fadeInBeats < 0 || c.fadeOutBeats < 0 ||
            c.fadeInBeats + c.fadeOutBeats > c.lengthBeats)
            r.push_back({false, p + "fades exceed clip length"});
        if (c.level < 0 || c.level > 1)
            r.push_back({false, p + "level outside 0..1"});
    }
    if (loopEnabled && !(loopEndBeat > loopStartBeat))
        r.push_back({true, "loop region empty"});
    for (const auto& s : tempo)
        if (!finite(s.bpm) || s.bpm < 20 || s.bpm > 400)
            r.push_back({true, "tempo bpm outside 20..400"});
    return r;
}
bool Timeline8::operator==(const Timeline8& o) const {
    return clips == o.clips && markers == o.markers && tempo == o.tempo &&
           loopEnabled == o.loopEnabled && loopStartBeat == o.loopStartBeat &&
           loopEndBeat == o.loopEndBeat;
}

// ------------------------------------------------------------------ instances
std::vector<Issue> InstanceDef::validate() const {
    std::vector<Issue> r;
    std::string p = "instance '" + name + "': ";
    if (name.empty()) r.push_back({true, p + "empty name"});
    for (auto [v, what] : {std::pair{delayInSec, "delayInSec"},
                           {fadeInSec, "fadeInSec"}, {delayOutSec, "delayOutSec"},
                           {fadeOutSec, "fadeOutSec"}})
        if (!finite(v) || v < 0) r.push_back({true, p + what + " negative/non-finite"});
    if (flashLevel < 0 || flashLevel > 1)
        r.push_back({false, p + "flashLevel outside 0..1"});
    if (!finite(rateScale) || rateScale <= 0)
        r.push_back({true, p + "rateScale must be > 0"});
    if (!finite(sizeScale) || sizeScale < 0)
        r.push_back({true, p + "sizeScale must be >= 0"});
    if (mask == MaskMode8::EveryN && maskEveryN < 1)
        r.push_back({true, p + "maskEveryN must be >= 1"});
    if (mask == MaskMode8::Range && maskEnd >= 0 && maskEnd < maskBegin)
        r.push_back({true, p + "mask range inverted"});
    if (mask == MaskMode8::ExplicitIds && explicitIds.empty())
        r.push_back({false, p + "explicit mask with no ids drives nothing"});
    if (autoReleaseSec == 0)
        r.push_back({false, p + "autoReleaseSec=0 releases immediately"});
    return r;
}
InstanceDef makeInstance(std::string name, std::string sourceRef) {
    InstanceDef d;
    d.name = std::move(name);
    d.sourceRef = std::move(sourceRef);
    return d;
}

// ------------------------------------------------------------------ show
int Show8::add(InstanceDef d) {
    if (instances.size() >= kMaxInstances) return -1;
    instances.push_back(std::move(d));
    return static_cast<int>(instances.size()) - 1;
}
bool Show8::remove(std::size_t i) {
    if (i >= instances.size()) return false;
    instances.erase(instances.begin() + static_cast<long>(i));
    for (auto& c : timeline.clips) { // keep clip references pointing right
        if (c.instance == static_cast<int>(i)) c.enabled = false;
        else if (c.instance > static_cast<int>(i)) --c.instance;
    }
    return true;
}
int Show8::duplicate(std::size_t i) {
    if (i >= instances.size() || instances.size() >= kMaxInstances) return -1;
    InstanceDef d = instances[i];
    d.name += " copy";
    instances.push_back(std::move(d));
    return static_cast<int>(instances.size()) - 1;
}
bool Show8::move(std::size_t from, std::size_t to) {
    if (from >= instances.size() || to >= instances.size() || from == to) return false;
    InstanceDef d = std::move(instances[from]);
    instances.erase(instances.begin() + static_cast<long>(from));
    instances.insert(instances.begin() + static_cast<long>(to), std::move(d));
    for (auto& c : timeline.clips) {
        if (c.instance == static_cast<int>(from)) c.instance = static_cast<int>(to);
        else if (from < to && c.instance > static_cast<int>(from) &&
                 c.instance <= static_cast<int>(to)) --c.instance;
        else if (to < from && c.instance >= static_cast<int>(to) &&
                 c.instance < static_cast<int>(from)) ++c.instance;
    }
    return true;
}
InstanceDef* Show8::at(std::size_t i) noexcept {
    return i < instances.size() ? &instances[i] : nullptr;
}
const InstanceDef* Show8::at(std::size_t i) const noexcept {
    return i < instances.size() ? &instances[i] : nullptr;
}
std::vector<std::size_t> Show8::search(std::string_view query) const {
    std::vector<std::size_t> r;
    for (std::size_t i = 0; i < instances.size(); ++i)
        if (query.empty() || containsCi(instances[i].name, query) ||
            containsCi(instances[i].sourceRef, query))
            r.push_back(i);
    return r;
}
std::size_t Show8::setEnabledForPriority(int priority, bool on) {
    std::size_t n = 0;
    for (auto& d : instances)
        if (d.priority == priority && d.enabled != on) { d.enabled = on; ++n; }
    return n;
}
void Show8::setAttrMode(AttributeId a, Arbitration m) {
    for (auto& [id, mode] : attrModes)
        if (id == a) { mode = m; return; }
    attrModes.push_back({a, m});
}
Arbitration Show8::attrMode(AttributeId a) const noexcept {
    for (const auto& [id, mode] : attrModes)
        if (id == a) return mode;
    return Arbitration::Priority;
}
std::vector<Issue> Show8::validate() const {
    std::vector<Issue> r;
    if (name.empty()) r.push_back({true, "show: empty name"});
    if (instances.size() > kMaxInstances) r.push_back({true, "show: too many instances"});
    std::set<std::string> names;
    for (const auto& d : instances) {
        auto v = d.validate();
        r.insert(r.end(), v.begin(), v.end());
        if (!names.insert(lower(d.name)).second)
            r.push_back({false, "show: duplicate instance name '" + d.name + "'"});
    }
    auto tv = timeline.validate(instances.size());
    r.insert(r.end(), tv.begin(), tv.end());
    if (masters.grand < 0 || masters.grand > 1)
        r.push_back({false, "masters: grand outside 0..1"});
    if (masters.inhibitive < 0 || masters.inhibitive > 1)
        r.push_back({false, "masters: inhibitive outside 0..1"});
    if (safety.maxFlashesPerSec <= 0)
        r.push_back({true, "safety: maxFlashesPerSec must be > 0"});
    if (safety.flashThreshold <= 0 || safety.flashThreshold > 1)
        r.push_back({true, "safety: flashThreshold outside (0,1]"});
    return r;
}
bool Show8::operator==(const Show8& o) const {
    return name == o.name && category == o.category && tags == o.tags &&
           instances == o.instances && timeline == o.timeline &&
           masters == o.masters && safety == o.safety && attrModes == o.attrModes;
}

void ShowHistory8::push(Show8 state) {
    undo_.push_back(std::move(state));
    if (undo_.size() > capacity) undo_.erase(undo_.begin());
    redo_.clear();
}
bool ShowHistory8::undo(Show8& current) {
    if (undo_.empty()) return false;
    redo_.push_back(current);
    current = std::move(undo_.back());
    undo_.pop_back();
    return true;
}
bool ShowHistory8::redo(Show8& current) {
    if (redo_.empty()) return false;
    undo_.push_back(current);
    current = std::move(redo_.back());
    redo_.pop_back();
    return true;
}

// ------------------------------------------------------------------ text
std::string showToText(const Show8& s) {
    std::ostringstream o;
    o << "lumen-fx8-show 1\n";
    o << "show name=" << quote(s.name) << " category=" << quote(s.category);
    if (!s.tags.empty()) {
        o << " tags=";
        for (std::size_t i = 0; i < s.tags.size(); ++i) {
            if (i) o << ',';
            o << s.tags[i];
        }
    }
    o << "\n";
    o << "masters grand=" << fmt(s.masters.grand)
      << " blackout=" << (s.masters.blackout ? 1 : 0)
      << " blackoutFade=" << fmt(s.masters.blackoutFadeSec)
      << " inhibitive=" << fmt(s.masters.inhibitive)
      << " rate=" << fmt(s.masters.rateMaster);
    for (const auto& [g, v] : s.masters.groupMasters)
        o << " group" << g << "=" << fmt(v);
    o << "\n";
    o << "safety strobeLimit=" << (s.safety.strobeLimit ? 1 : 0)
      << " maxFlashes=" << fmt(s.safety.maxFlashesPerSec)
      << " threshold=" << fmt(s.safety.flashThreshold)
      << " safeLevel=" << fmt(s.safety.safeLevel)
      << " slew=" << fmt(s.safety.slewPerSec)
      << " slewAttrs=" << joinNums(s.safety.slewAttrs) << "\n";
    for (const auto& [a, m] : s.attrModes)
        o << "attrmode attr=" << a << " mode=" << arbitrationName(m) << "\n";
    for (const auto& d : s.instances) {
        o << "instance name=" << quote(d.name) << " source=" << quote(d.sourceRef)
          << " priority=" << d.priority
          << " blend=" << fx3::blendName(d.blend)
          << " enabled=" << (d.enabled ? 1 : 0)
          << " protect=" << (d.protect ? 1 : 0)
          << " mask=" << maskModeName(d.mask)
          << " everyN=" << d.maskEveryN << " offset=" << d.maskOffset
          << " begin=" << d.maskBegin << " end=" << d.maskEnd
          << " group=" << d.maskGroup
          << " ids=" << joinInts(d.explicitIds)
          << " attrs=" << joinNums(d.attributes)
          << " delayIn=" << fmt(d.delayInSec) << " fadeIn=" << fmt(d.fadeInSec)
          << " delayOut=" << fmt(d.delayOutSec) << " fadeOut=" << fmt(d.fadeOutSec)
          << " curveIn=" << fadeCurveName(d.fadeInCurve)
          << " curveOut=" << fadeCurveName(d.fadeOutCurve)
          << " release=" << releaseModeName(d.releaseMode)
          << " autoRelease=" << fmt(d.autoReleaseSec)
          << " flash=" << fmt(d.flashLevel)
          << " killOthers=" << (d.killOthersOnGo ? 1 : 0)
          << " killGroup=" << d.killGroup
          << " masterGroup=" << d.masterGroup
          << " inhibitive=" << (d.inhibitiveApplies ? 1 : 0)
          << " rate=" << fmt(d.rateScale) << " size=" << fmt(d.sizeScale) << "\n";
    }
    for (const auto& seg : s.timeline.tempo)
        o << "tempo beat=" << fmt(seg.startBeat) << " bpm=" << fmt(seg.bpm) << "\n";
    o << "loop enabled=" << (s.timeline.loopEnabled ? 1 : 0)
      << " start=" << fmt(s.timeline.loopStartBeat)
      << " end=" << fmt(s.timeline.loopEndBeat) << "\n";
    for (const auto& c : s.timeline.clips)
        o << "clip name=" << quote(c.name) << " instance=" << c.instance
          << " track=" << c.track << " start=" << fmt(c.startBeat)
          << " length=" << fmt(c.lengthBeats)
          << " fadeIn=" << fmt(c.fadeInBeats) << " fadeOut=" << fmt(c.fadeOutBeats)
          << " level=" << fmt(c.level)
          << " enabled=" << (c.enabled ? 1 : 0)
          << " locked=" << (c.locked ? 1 : 0) << "\n";
    for (const auto& m : s.timeline.markers)
        o << "marker name=" << quote(m.name) << " section=" << quote(m.section)
          << " beat=" << fmt(m.beat) << "\n";
    o << "end\n";
    return o.str();
}

bool showFromText(std::string_view text, Show8& out, std::string* error) {
    auto fail = [&](std::string msg) {
        if (error) *error = std::move(msg);
        return false;
    };
    Show8 s;
    s.timeline.tempo.clear();
    bool sawHeader = false, sawEnd = false;
    std::istringstream in{std::string(text)};
    std::string line;
    int lineNo = 0;
    while (std::getline(in, line)) {
        ++lineNo;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        std::vector<std::string> toks;
        if (!tokenize(line, toks) || toks.empty())
            return fail("line " + std::to_string(lineNo) + ": bad quoting");
        const std::string& kw = toks[0];
        if (!sawHeader) {
            if (kw != "lumen-fx8-show" || toks.size() < 2 || toks[1] != "1")
                return fail("missing lumen-fx8-show 1 header");
            sawHeader = true;
            continue;
        }
        if (kw == "end") { sawEnd = true; break; }
        Kv kv;
        if (!parseKv(toks, 1, kv))
            return fail("line " + std::to_string(lineNo) + ": expected key=value");
        if (kw == "show") {
            s.name = kv.str("name", "Show");
            s.category = kv.str("category");
            if (kv.has("tags")) {
                std::stringstream ss(kv.str("tags"));
                std::string t;
                while (std::getline(ss, t, ',')) if (!t.empty()) s.tags.push_back(t);
            }
        } else if (kw == "masters") {
            s.masters.grand = kv.num("grand", 1);
            s.masters.blackout = kv.boolean("blackout");
            s.masters.blackoutFadeSec = kv.num("blackoutFade", 0.5);
            s.masters.inhibitive = kv.num("inhibitive", 1);
            s.masters.rateMaster = kv.num("rate", 1);
            for (const auto& [k, v] : kv.m)
                if (k.rfind("group", 0) == 0 && k.size() > 5) {
                    try {
                        s.masters.groupMasters[std::stoi(k.substr(5))] = std::stod(v);
                    } catch (...) { return fail("bad group master"); }
                }
        } else if (kw == "safety") {
            s.safety.strobeLimit = kv.boolean("strobeLimit", true);
            s.safety.maxFlashesPerSec = kv.num("maxFlashes", 3);
            s.safety.flashThreshold = kv.num("threshold", 0.5);
            s.safety.safeLevel = kv.num("safeLevel", 0.2);
            s.safety.slewPerSec = kv.num("slew", 0);
            s.safety.slewAttrs.clear();
            for (int a : parseIntList(kv.str("slewAttrs")))
                s.safety.slewAttrs.push_back(static_cast<AttributeId>(a));
        } else if (kw == "attrmode") {
            Arbitration m;
            if (!arbitrationFromName(kv.str("mode"), m)) return fail("bad attrmode");
            s.setAttrMode(static_cast<AttributeId>(kv.integer("attr")), m);
        } else if (kw == "instance") {
            InstanceDef d;
            d.name = kv.str("name", "Effect");
            d.sourceRef = kv.str("source");
            d.priority = static_cast<int>(kv.integer("priority"));
            if (!fx3::blendFromName(kv.str("blend", "replace"), d.blend))
                return fail("bad blend mode");
            d.enabled = kv.boolean("enabled", true);
            d.protect = kv.boolean("protect");
            if (!maskModeFromName(kv.str("mask", "all"), d.mask))
                return fail("bad mask mode");
            d.maskEveryN = static_cast<int>(kv.integer("everyN", 2));
            d.maskOffset = static_cast<int>(kv.integer("offset"));
            d.maskBegin = static_cast<int>(kv.integer("begin"));
            d.maskEnd = static_cast<int>(kv.integer("end", -1));
            d.maskGroup = static_cast<int>(kv.integer("group"));
            d.explicitIds = parseIntList(kv.str("ids"));
            for (int a : parseIntList(kv.str("attrs")))
                d.attributes.push_back(static_cast<AttributeId>(a));
            d.delayInSec = kv.num("delayIn"); d.fadeInSec = kv.num("fadeIn", 1);
            d.delayOutSec = kv.num("delayOut"); d.fadeOutSec = kv.num("fadeOut", 1);
            if (!fadeCurveFromName(kv.str("curveIn", "smooth"), d.fadeInCurve) ||
                !fadeCurveFromName(kv.str("curveOut", "smooth"), d.fadeOutCurve))
                return fail("bad fade curve");
            if (!releaseModeFromName(kv.str("release", "fade"), d.releaseMode))
                return fail("bad release mode");
            d.autoReleaseSec = kv.num("autoRelease", -1);
            d.flashLevel = kv.num("flash", 1);
            d.killOthersOnGo = kv.boolean("killOthers");
            d.killGroup = static_cast<int>(kv.integer("killGroup", -1));
            d.masterGroup = static_cast<int>(kv.integer("masterGroup", -1));
            d.inhibitiveApplies = kv.boolean("inhibitive", true);
            d.rateScale = kv.num("rate", 1);
            d.sizeScale = kv.num("size", 1);
            if (s.add(std::move(d)) < 0) return fail("too many instances");
        } else if (kw == "tempo") {
            s.timeline.tempo.push_back({kv.num("beat"), kv.num("bpm", 120)});
        } else if (kw == "loop") {
            s.timeline.loopEnabled = kv.boolean("enabled");
            s.timeline.loopStartBeat = kv.num("start");
            s.timeline.loopEndBeat = kv.num("end", 16);
        } else if (kw == "clip") {
            Clip8 c;
            c.name = kv.str("name");
            c.instance = static_cast<int>(kv.integer("instance", -1));
            c.track = static_cast<int>(kv.integer("track"));
            c.startBeat = kv.num("start");
            c.lengthBeats = kv.num("length", 4);
            c.fadeInBeats = kv.num("fadeIn");
            c.fadeOutBeats = kv.num("fadeOut");
            c.level = kv.num("level", 1);
            c.enabled = kv.boolean("enabled", true);
            c.locked = kv.boolean("locked");
            if (s.timeline.addClip(std::move(c)) < 0) return fail("too many clips");
        } else if (kw == "marker") {
            s.timeline.markers.push_back(
                {kv.str("name"), kv.str("section"), kv.num("beat")});
        } else {
            return fail("line " + std::to_string(lineNo) + ": unknown '" + kw + "'");
        }
    }
    if (!sawHeader) return fail("empty input");
    if (!sawEnd) return fail("missing end");
    if (s.timeline.tempo.empty()) s.timeline.tempo.push_back({0, 120});
    std::stable_sort(s.timeline.markers.begin(), s.timeline.markers.end(),
                     [](const Marker8& a, const Marker8& b) { return a.beat < b.beat; });
    auto issues = s.validate();
    if (fx2::hasErrors(issues)) {
        for (const auto& i : issues) if (i.error) return fail(i.message);
    }
    out = std::move(s);
    return true;
}

// ------------------------------------------------------------------ runtime
namespace {
bool maskPasses(const InstanceDef& d, int fixture, int group) noexcept {
    switch (d.mask) {
        case MaskMode8::All: return true;
        case MaskMode8::Odd: return fixture % 2 == 0;   // 1st, 3rd, ...
        case MaskMode8::Even: return fixture % 2 == 1;
        case MaskMode8::EveryN: {
            int n = std::max(1, d.maskEveryN);
            int off = ((d.maskOffset % n) + n) % n;
            return fixture % n == off;
        }
        case MaskMode8::Range:
            return fixture >= d.maskBegin && (d.maskEnd < 0 || fixture <= d.maskEnd);
        case MaskMode8::Group: return group == d.maskGroup;
        case MaskMode8::ExplicitIds:
            return std::find(d.explicitIds.begin(), d.explicitIds.end(), fixture) !=
                   d.explicitIds.end();
    }
    return true;
}
} // namespace

CookResult8 cook(const Show8& s, const CookContext8& ctx) {
    CookResult8 res;
    if (ctx.fixtureCount <= 0) {
        res.issues.push_back({true, "cook: fixtureCount must be > 0"});
        return res;
    }
    if (ctx.attributes.empty()) {
        res.issues.push_back({true, "cook: no attributes"});
        return res;
    }
    auto showIssues = s.validate();
    bool anyError = fx2::hasErrors(showIssues);
    res.issues.insert(res.issues.end(), showIssues.begin(), showIssues.end());
    if (ctx.strict && anyError) return res;

    CookedShow8& c = res.cooked;
    c.fixtureCount_ = ctx.fixtureCount;
    c.attrs_ = ctx.attributes;
    c.masters_ = s.masters;
    c.safety_ = s.safety;
    c.timeline_ = s.timeline;
    c.blackoutFactor_ = s.masters.blackout ? 0.0 : 1.0;
    const std::size_t cols = c.attrs_.size();
    c.colMode_.assign(cols, Arbitration::Priority);
    c.colIntensity_.assign(cols, 0);
    c.colSlew_.assign(cols, 0);
    for (std::size_t j = 0; j < cols; ++j) {
        c.colMode_[j] = s.attrMode(c.attrs_[j]);
        c.colIntensity_[j] = isIntensityAttr(c.attrs_[j]) ? 1 : 0;
        c.colSlew_[j] =
            std::find(s.safety.slewAttrs.begin(), s.safety.slewAttrs.end(),
                      c.attrs_[j]) != s.safety.slewAttrs.end() ? 1 : 0;
        if (c.attrs_[j] == attr::Dimmer) c.dimmerCol_ = static_cast<int>(j);
    }
    // Map authored instance index -> cooked index (-1 = dropped).
    std::vector<int> remap(s.instances.size(), -1);
    for (std::size_t i = 0; i < s.instances.size(); ++i) {
        const InstanceDef& d = s.instances[i];
        if (fx2::hasErrors(d.validate())) {
            res.issues.push_back({true, "cook: dropped invalid instance '" +
                                            d.name + "'"});
            continue;
        }
        CookedShow8::Runtime rt;
        rt.def = d;
        rt.mask.assign(static_cast<std::size_t>(ctx.fixtureCount), 0);
        for (int f = 0; f < ctx.fixtureCount; ++f) {
            int g = f < static_cast<int>(ctx.fixtureGroups.size())
                        ? ctx.fixtureGroups[static_cast<std::size_t>(f)] : 0;
            rt.mask[static_cast<std::size_t>(f)] = maskPasses(d, f, g) ? 1 : 0;
        }
        rt.attrPass.assign(cols, 0);
        for (std::size_t j = 0; j < cols; ++j)
            rt.attrPass[j] =
                (d.attributes.empty() ||
                 std::find(d.attributes.begin(), d.attributes.end(), c.attrs_[j]) !=
                     d.attributes.end()) ? 1 : 0;
        remap[i] = static_cast<int>(c.rt_.size());
        c.rt_.push_back(std::move(rt));
    }
    for (auto& clip : c.timeline_.clips) {
        if (clip.instance < 0 ||
            clip.instance >= static_cast<int>(remap.size()) ||
            remap[static_cast<std::size_t>(clip.instance)] < 0)
            clip.enabled = false;
        else
            clip.instance = remap[static_cast<std::size_t>(clip.instance)];
    }
    const std::size_t cells =
        static_cast<std::size_t>(ctx.fixtureCount) * cols;
    c.order_.resize(c.rt_.size());
    for (std::size_t i = 0; i < c.order_.size(); ++i) c.order_[i] = i;
    c.scratch_.assign(cells, 0);
    c.cellPrio_.assign(cells, 0);
    c.cellCount_.assign(cells, 0);
    c.cellDriven_.assign(cells, 0);
    c.cellExempt_.assign(cells, 0);
    c.prevOut_.assign(cells, 0);
    c.prevAbove_.assign(static_cast<std::size_t>(ctx.fixtureCount), 0);
    c.flashTimes_.assign(static_cast<std::size_t>(ctx.fixtureCount) *
                             CookedShow8::kFlashRing, -1e18);
    c.flashHead_.assign(static_cast<std::size_t>(ctx.fixtureCount), 0);
    c.flashCount_.assign(static_cast<std::size_t>(ctx.fixtureCount), 0);
    c.clipActive_.assign(c.timeline_.clips.size(), 0);
    res.ok = true;
    return res;
}

double CookedShow8::rawLevel(const Runtime& r) const noexcept {
    double lvl = r.envelope;
    if (r.flashing) lvl = std::max(lvl, clamp01(r.def.flashLevel));
    if (r.temp >= 0) lvl = std::max(lvl, clamp01(r.temp));
    lvl *= clamp01(r.clipCap);
    if (r.def.masterGroup >= 0) {
        auto it = masters_.groupMasters.find(r.def.masterGroup);
        if (it != masters_.groupMasters.end()) lvl *= clamp01(it->second);
    }
    if (!r.def.enabled) lvl = 0;
    return clamp01(lvl);
}
double CookedShow8::level(std::size_t i) const noexcept {
    return i < rt_.size() ? rawLevel(rt_[i]) : 0.0;
}
InstanceState CookedShow8::state(std::size_t i) const noexcept {
    return i < rt_.size() ? rt_[i].state : InstanceState::Idle;
}
bool CookedShow8::isFlashing(std::size_t i) const noexcept {
    return i < rt_.size() && rt_[i].flashing;
}
double CookedShow8::effectiveRate(std::size_t i) const noexcept {
    if (i >= rt_.size()) return 0;
    return rt_[i].def.rateScale * std::max(0.0, masters_.rateMaster);
}
double CookedShow8::effectiveSize(std::size_t i) const noexcept {
    return i < rt_.size() ? rt_[i].def.sizeScale : 0.0;
}

void CookedShow8::beginFade(Runtime& r, double to, double dur, FadeCurve curve,
                            InstanceState during) noexcept {
    r.fadeFrom = r.envelope;
    r.fadeTo = clamp01(to);
    r.fadeT = 0;
    // Re-go / release mid-fade takes proportionally less time (the fade
    // rate stays constant); Step curves keep the full duration.
    double span = std::abs(r.fadeTo - r.fadeFrom);
    r.fadeDur = std::max(0.0, dur) * (curve == FadeCurve::Step ? 1.0 : span);
    r.fadeCurve = curve;
    r.state = during;
    if (r.fadeDur <= 0) {
        r.envelope = r.fadeTo;
        r.state = r.fadeTo > 0 ? InstanceState::Running : InstanceState::Idle;
        if (r.state == InstanceState::Running) r.runTime = 0;
    }
}
bool CookedShow8::go(std::size_t i) noexcept {
    if (i >= rt_.size() || !rt_[i].def.enabled) return false;
    Runtime& r = rt_[i];
    if (r.state == InstanceState::Running || r.state == InstanceState::FadingIn ||
        r.state == InstanceState::DelayIn)
        return false;
    r.seq = ++seqCounter_;
    r.morphFrom = -1;
    if (r.def.killOthersOnGo) killOthers(i);
    if (r.def.delayInSec > 0 && r.envelope <= 0) {
        r.state = InstanceState::DelayIn;
        r.delayT = 0;
    } else {
        beginFade(r, 1.0, r.def.fadeInSec, r.def.fadeInCurve,
                  InstanceState::FadingIn);
    }
    return true;
}
bool CookedShow8::release(std::size_t i) noexcept {
    if (i >= rt_.size()) return false;
    Runtime& r = rt_[i];
    if (r.state == InstanceState::Idle || r.state == InstanceState::FadingOut ||
        r.state == InstanceState::DelayOut)
        return false;
    if (r.def.releaseMode == ReleaseMode::Hold) return false;
    if (r.def.releaseMode == ReleaseMode::Stomp) return stomp(i);
    r.morphFrom = -1;
    if (r.def.delayOutSec > 0) {
        r.state = InstanceState::DelayOut;
        r.delayT = 0;
    } else {
        beginFade(r, 0.0, r.def.fadeOutSec, r.def.fadeOutCurve,
                  InstanceState::FadingOut);
    }
    return true;
}
bool CookedShow8::stomp(std::size_t i) noexcept {
    if (i >= rt_.size()) return false;
    Runtime& r = rt_[i];
    bool was = r.state != InstanceState::Idle || r.envelope > 0 || r.flashing;
    r.state = InstanceState::Idle;
    r.envelope = 0;
    r.flashing = false;
    r.temp = -1;
    r.morphFrom = -1;
    r.runTime = 0;
    return was;
}
bool CookedShow8::toggle(std::size_t i) noexcept {
    if (i >= rt_.size()) return false;
    InstanceState s = rt_[i].state;
    if (s == InstanceState::Idle || s == InstanceState::FadingOut ||
        s == InstanceState::DelayOut)
        return go(i);
    return release(i);
}
bool CookedShow8::pause(std::size_t i) noexcept {
    if (i >= rt_.size() || rt_[i].state == InstanceState::Idle ||
        rt_[i].state == InstanceState::Paused)
        return false;
    rt_[i].pausedFrom = rt_[i].state;
    rt_[i].state = InstanceState::Paused;
    return true;
}
bool CookedShow8::resume(std::size_t i) noexcept {
    if (i >= rt_.size() || rt_[i].state != InstanceState::Paused) return false;
    rt_[i].state = rt_[i].pausedFrom;
    return true;
}
bool CookedShow8::restart(std::size_t i) noexcept {
    if (i >= rt_.size() || !rt_[i].def.enabled) return false;
    stomp(i);
    return go(i);
}
bool CookedShow8::flash(std::size_t i, bool on) noexcept {
    if (i >= rt_.size() || !rt_[i].def.enabled) return false;
    if (rt_[i].flashing == on) return false;
    rt_[i].flashing = on;
    if (on) rt_[i].seq = ++seqCounter_;
    return true;
}
bool CookedShow8::setTemp(std::size_t i, double lvl) noexcept {
    if (i >= rt_.size()) return false;
    rt_[i].temp = lvl < 0 ? -1 : clamp01(lvl);
    return true;
}
bool CookedShow8::killOthers(std::size_t i) noexcept {
    if (i >= rt_.size()) return false;
    bool any = false;
    for (std::size_t j = 0; j < rt_.size(); ++j) {
        if (j == i || rt_[j].def.protect) continue;
        if (rt_[i].def.killGroup >= 0 &&
            rt_[j].def.killGroup != rt_[i].def.killGroup)
            continue;
        if (rt_[j].state != InstanceState::Idle) any = release(j) || any;
    }
    return any;
}
std::size_t CookedShow8::releaseAll(bool includeProtected) noexcept {
    std::size_t n = 0;
    for (std::size_t i = 0; i < rt_.size(); ++i)
        if ((includeProtected || !rt_[i].def.protect) && release(i)) ++n;
    return n;
}
std::size_t CookedShow8::stompAll(bool includeProtected) noexcept {
    std::size_t n = 0;
    for (std::size_t i = 0; i < rt_.size(); ++i)
        if ((includeProtected || !rt_[i].def.protect) && stomp(i)) ++n;
    return n;
}
bool CookedShow8::command(CommandKind kind, std::size_t i) noexcept {
    switch (kind) {
        case CommandKind::Go: return go(i);
        case CommandKind::Release: return release(i);
        case CommandKind::Stomp: return stomp(i);
        case CommandKind::Toggle: return toggle(i);
        case CommandKind::Pause: return pause(i);
        case CommandKind::Resume: return resume(i);
        case CommandKind::Restart: return restart(i);
        case CommandKind::FlashOn: return flash(i, true);
        case CommandKind::FlashOff: return flash(i, false);
        case CommandKind::KillOthers: return killOthers(i);
        case CommandKind::ReleaseAll: return releaseAll() > 0;
    }
    return false;
}
void CookedShow8::schedule(double atBeat, CommandKind kind, int instance) {
    schedule_.push_back({atBeat, kind, instance, false});
}
void CookedShow8::scheduleQuantized(double currentBeat, double quantum,
                                    CommandKind kind, int instance) {
    schedule(quantizeBeat(currentBeat, quantum), kind, instance);
}
void CookedShow8::fireScheduled(double beatPosition) noexcept {
    for (auto& sc : schedule_) {
        if (sc.fired || beatPosition < sc.atBeat) continue;
        sc.fired = true;
        if (sc.kind == CommandKind::ReleaseAll) releaseAll();
        else if (sc.instance >= 0) command(sc.kind, static_cast<std::size_t>(sc.instance));
    }
}

void CookedShow8::setGrandMaster(double v) noexcept { masters_.grand = clamp01(v); }
void CookedShow8::setBlackout(bool on) noexcept { masters_.blackout = on; }
void CookedShow8::setInhibitive(double v) noexcept { masters_.inhibitive = clamp01(v); }
void CookedShow8::setRateMaster(double v) noexcept {
    masters_.rateMaster = std::max(0.0, finite(v) ? v : 1.0);
}
void CookedShow8::setGroupMaster(int group, double v) noexcept {
    masters_.groupMasters[group] = clamp01(v); // may allocate: not in evaluate
}

void CookedShow8::advanceInstance(Runtime& r, double dt) noexcept {
    switch (r.state) {
        case InstanceState::DelayIn:
            r.delayT += dt;
            if (r.delayT >= r.def.delayInSec)
                beginFade(r, 1.0, r.def.fadeInSec, r.def.fadeInCurve,
                          InstanceState::FadingIn);
            break;
        case InstanceState::DelayOut:
            r.delayT += dt;
            if (r.delayT >= r.def.delayOutSec)
                beginFade(r, 0.0, r.def.fadeOutSec, r.def.fadeOutCurve,
                          InstanceState::FadingOut);
            break;
        case InstanceState::FadingIn:
        case InstanceState::FadingOut: {
            r.fadeT += dt;
            double t = r.fadeDur > 0 ? r.fadeT / r.fadeDur : 1.0;
            double shaped = fadeCurveValue(r.fadeCurve, t);
            r.envelope = clamp01(r.fadeFrom + (r.fadeTo - r.fadeFrom) * shaped);
            if (t >= 1.0 - 1e-9) {
                r.envelope = r.fadeTo;
                r.state = r.fadeTo > 0 ? InstanceState::Running : InstanceState::Idle;
                if (r.state == InstanceState::Running) r.runTime = 0;
            }
            break;
        }
        case InstanceState::Running:
            r.runTime += dt;
            if (r.def.autoReleaseSec > 0 && r.runTime >= r.def.autoReleaseSec) {
                // Release self: find index by pointer arithmetic.
                release(static_cast<std::size_t>(&r - rt_.data()));
            }
            break;
        case InstanceState::Idle:
        case InstanceState::Paused:
            break;
    }
    if (r.morphFrom >= 0) {
        r.morphT += dt;
        double t = r.morphDur > 0 ? clamp01(r.morphT / r.morphDur) : 1.0;
        r.envelope = clamp01(r.morphFrom + (r.morphTo - r.morphFrom) *
                                               fadeCurveValue(FadeCurve::Smooth, t));
        if (t >= 1.0) {
            r.envelope = r.morphTo;
            r.morphFrom = -1;
            if (r.envelope <= 0) r.state = InstanceState::Idle;
            else if (r.state == InstanceState::Idle) r.state = InstanceState::Running;
        }
    }
}

void CookedShow8::applyClipCaps() noexcept {
    for (auto& r : rt_) r.clipCap = 1.0;
    // Cap = max over active clips for that instance; instances with an
    // active clip start from 0 so a low cap is not masked by the default.
    for (std::size_t i = 0; i < timeline_.clips.size(); ++i) {
        const Clip8& c = timeline_.clips[i];
        if (clipActive_[i] && c.instance >= 0 &&
            c.instance < static_cast<int>(rt_.size()))
            rt_[static_cast<std::size_t>(c.instance)].clipCap = 0.0;
    }
    for (std::size_t i = 0; i < timeline_.clips.size(); ++i) {
        const Clip8& c = timeline_.clips[i];
        if (!clipActive_[i] || c.instance < 0 ||
            c.instance >= static_cast<int>(rt_.size()))
            continue;
        Runtime& r = rt_[static_cast<std::size_t>(c.instance)];
        r.clipCap = std::max(r.clipCap, timeline_.clipLevelAt(c, playhead_));
    }
}
void CookedShow8::seekTimeline(double beat) noexcept {
    playhead_ = std::max(0.0, beat);
    for (std::size_t i = 0; i < timeline_.clips.size(); ++i) {
        const Clip8& c = timeline_.clips[i];
        bool active = c.enabled && playhead_ >= c.startBeat &&
                      playhead_ < c.startBeat + c.lengthBeats;
        if (active && !clipActive_[i] && c.instance >= 0)
            go(static_cast<std::size_t>(c.instance));
        if (!active && clipActive_[i] && c.instance >= 0)
            release(static_cast<std::size_t>(c.instance));
        clipActive_[i] = active ? 1 : 0;
    }
    applyClipCaps();
}
void CookedShow8::advanceTimeline(double dt) noexcept {
    double bpm = timeline_.bpmAt(playhead_);
    playhead_ += dt * bpm / 60.0;
    if (timeline_.loopEnabled && playhead_ >= timeline_.loopEndBeat) {
        double len = timeline_.loopEndBeat - timeline_.loopStartBeat;
        if (len > 0) {
            playhead_ = timeline_.loopStartBeat +
                        std::fmod(playhead_ - timeline_.loopStartBeat, len);
            // Recompute active set from scratch after the wrap.
            for (std::size_t i = 0; i < clipActive_.size(); ++i) clipActive_[i] = 0;
            seekTimeline(playhead_);
            return;
        }
    }
    seekTimeline(playhead_);
}
const Marker8* CookedShow8::currentMarker() const noexcept {
    return timeline_.markerAtOrBefore(playhead_);
}

Snapshot8 CookedShow8::snapshot() const {
    Snapshot8 s;
    s.grand = masters_.grand;
    for (const auto& r : rt_) {
        s.levels.push_back(r.envelope);
        s.states.push_back(static_cast<int>(r.state));
    }
    return s;
}
void CookedShow8::applySnapshot(const Snapshot8& snap, double fadeSec) noexcept {
    setGrandMaster(snap.grand);
    std::size_t n = std::min(rt_.size(), snap.levels.size());
    for (std::size_t i = 0; i < n; ++i) {
        Runtime& r = rt_[i];
        double target = clamp01(snap.levels[i]);
        if (target > 0 && r.state == InstanceState::Idle) {
            r.state = InstanceState::Running;
            r.seq = ++seqCounter_;
        }
        if (fadeSec <= 0) {
            r.envelope = target;
            r.morphFrom = -1;
            r.state = target > 0 ? InstanceState::Running : InstanceState::Idle;
        } else {
            r.morphFrom = r.envelope;
            r.morphTo = target;
            r.morphT = 0;
            r.morphDur = fadeSec;
        }
    }
}
void CookedShow8::reset() noexcept {
    for (auto& r : rt_) {
        r.state = InstanceState::Idle;
        r.envelope = 0;
        r.flashing = false;
        r.temp = -1;
        r.clipCap = 1.0;
        r.runTime = 0;
        r.morphFrom = -1;
    }
    for (auto& sc : schedule_) sc.fired = false;
    for (std::size_t i = 0; i < clipActive_.size(); ++i) clipActive_[i] = 0;
    playhead_ = 0;
    elapsed_ = 0;
    havePrev_ = false;
    blackoutFactor_ = masters_.blackout ? 0.0 : 1.0;
    std::fill(prevAbove_.begin(), prevAbove_.end(), 0);
    std::fill(flashTimes_.begin(), flashTimes_.end(), -1e18);
    std::fill(flashHead_.begin(), flashHead_.end(), 0);
    std::fill(flashCount_.begin(), flashCount_.end(), 0);
    stats_ = {};
    totalLimiterHits_ = 0;
}

void CookedShow8::evaluate(std::span<const double> base,
                           std::span<const double> contributions,
                           std::span<double> out, const EvalInput8& in) noexcept {
    const std::size_t cols = attrs_.size();
    const std::size_t cells = static_cast<std::size_t>(fixtureCount_) * cols;
    if (out.size() < cells || cells == 0) return;
    const double dt = std::clamp(finite(in.dtSec) ? in.dtSec : 0.0, 0.0, 1.0);
    elapsed_ += dt;

    fireScheduled(in.beatPosition);
    if (timelineOn_) advanceTimeline(dt);
    for (auto& r : rt_) advanceInstance(r, dt);

    // Blackout factor slews toward its target.
    {
        double target = masters_.blackout ? 0.0 : 1.0;
        if (masters_.blackoutFadeSec <= 0) blackoutFactor_ = target;
        else {
            double step = dt / masters_.blackoutFadeSec;
            blackoutFactor_ += std::clamp(target - blackoutFactor_, -step, step);
        }
    }

    // Sanitised base copy (alias-safe), then composite over it.
    for (std::size_t k = 0; k < cells; ++k)
        scratch_[k] = k < base.size() ? clamp01(base[k]) : 0.0;
    for (std::size_t k = 0; k < cells; ++k) {
        out[k] = scratch_[k];
        cellCount_[k] = 0;
        cellDriven_[k] = 0;
        cellExempt_[k] = 0;
        cellPrio_[k] = std::numeric_limits<int>::min();
    }

    // Order: priority ascending, activation sequence ascending (LTP wins
    // ties because it is applied last). std::sort on preallocated buffer.
    for (std::size_t i = 0; i < order_.size(); ++i) order_[i] = i;
    std::sort(order_.begin(), order_.end(), [&](std::size_t a, std::size_t b) {
        if (rt_[a].def.priority != rt_[b].def.priority)
            return rt_[a].def.priority < rt_[b].def.priority;
        return rt_[a].seq < rt_[b].seq;
    });

    stats_ = {};
    double levelSum = 0;
    // Two passes: Priority/Htp columns first (priority order), then Ltp
    // columns in pure activation order (priority ignored there).
    for (int pass = 0; pass < 2; ++pass) {
        if (pass == 1)
            std::sort(order_.begin(), order_.end(),
                      [&](std::size_t a, std::size_t b) {
                          return rt_[a].seq < rt_[b].seq;
                      });
        for (std::size_t oi : order_) {
            Runtime& r = rt_[oi];
            double lvl = rawLevel(r);
            if (pass == 0) {
                if (lvl > 0) { ++stats_.activeInstances; levelSum += lvl; }
            }
            if (lvl <= 0) continue;
            const std::size_t instBase = oi * cells;
            if (instBase >= contributions.size()) continue;
            for (int f = 0; f < fixtureCount_; ++f) {
                if (!r.mask[static_cast<std::size_t>(f)]) continue;
                const std::size_t rowBase =
                    instBase + static_cast<std::size_t>(f) * cols;
                const std::size_t outBase = static_cast<std::size_t>(f) * cols;
                for (std::size_t j = 0; j < cols; ++j) {
                    Arbitration mode = colMode_[j];
                    if (pass == 0 && mode == Arbitration::Ltp) continue;
                    if (pass == 1 && mode != Arbitration::Ltp) continue;
                    if (!r.attrPass[j]) continue;
                    std::size_t src = rowBase + j;
                    if (src >= contributions.size()) continue;
                    double v = contributions[src];
                    if (std::isnan(v)) continue; // not driven
                    v = clamp01(v);
                    std::size_t cell = outBase + j;
                    if (mode == Arbitration::Htp) {
                        double cand = fx3::blendValue(scratch_[cell], v,
                                                      r.def.blend, lvl);
                        out[cell] = std::max(out[cell], cand);
                    } else {
                        out[cell] = fx3::blendValue(out[cell], v, r.def.blend, lvl);
                    }
                    if (pass == 0) {
                        if (cellCount_[cell] > 0 &&
                            cellPrio_[cell] == r.def.priority)
                            ++stats_.conflicts;
                        cellPrio_[cell] = r.def.priority;
                        ++cellCount_[cell];
                        if (!r.def.inhibitiveApplies &&
                            static_cast<int>(j) == dimmerCol_)
                            cellExempt_[cell] = 1;
                        if (!cellDriven_[cell]) {
                            cellDriven_[cell] = 1;
                            ++stats_.drivenCells;
                        }
                    }
                }
            }
        }
    }
    stats_.meanLevel = stats_.activeInstances > 0
                           ? levelSum / stats_.activeInstances : 0.0;

    // Masters: grand + blackout scale intensity; inhibitive caps dimmer.
    const double intensityScale = clamp01(masters_.grand) * blackoutFactor_;
    for (int f = 0; f < fixtureCount_; ++f) {
        const std::size_t outBase = static_cast<std::size_t>(f) * cols;
        for (std::size_t j = 0; j < cols; ++j) {
            double& v = out[outBase + j];
            if (colIntensity_[j]) v *= intensityScale;
            v = clamp01(v);
        }
        if (dimmerCol_ >= 0) {
            std::size_t cell = outBase + static_cast<std::size_t>(dimmerCol_);
            if (!cellExempt_[cell])
                out[cell] = std::min(out[cell], clamp01(masters_.inhibitive));
        }
    }

    // Safety: slew limiting (mechanical attributes), then strobe limiter.
    if (safety_.slewPerSec > 0 && havePrev_) {
        const double maxDelta = safety_.slewPerSec * dt;
        for (std::size_t k = 0; k < cells; ++k) {
            if (!colSlew_[k % cols]) continue;
            double delta = out[k] - prevOut_[k];
            if (std::abs(delta) > maxDelta) {
                out[k] = prevOut_[k] + std::copysign(maxDelta, delta);
                ++stats_.limiterHits;
            }
        }
    }
    if (safety_.strobeLimit && dimmerCol_ >= 0) {
        const double thr = safety_.flashThreshold;
        for (int f = 0; f < fixtureCount_; ++f) {
            std::size_t cell = static_cast<std::size_t>(f) * cols +
                               static_cast<std::size_t>(dimmerCol_);
            bool above = out[cell] >= thr;
            if (above && !prevAbove_[static_cast<std::size_t>(f)]) {
                // Count flashes inside the rolling 1 s window.
                std::size_t ringBase = static_cast<std::size_t>(f) * kFlashRing;
                int recent = 0;
                for (int t = 0; t < kFlashRing; ++t)
                    if (elapsed_ - flashTimes_[ringBase + static_cast<std::size_t>(t)] < 1.0)
                        ++recent;
                if (recent >= safety_.maxFlashesPerSec) {
                    out[cell] = std::min(out[cell], clamp01(safety_.safeLevel));
                    ++stats_.limiterHits;
                    above = out[cell] >= thr;
                } else {
                    int head = flashHead_[static_cast<std::size_t>(f)];
                    flashTimes_[ringBase + static_cast<std::size_t>(head)] = elapsed_;
                    flashHead_[static_cast<std::size_t>(f)] = (head + 1) % kFlashRing;
                    ++flashCount_[static_cast<std::size_t>(f)];
                }
            }
            prevAbove_[static_cast<std::size_t>(f)] = above ? 1 : 0;
        }
    }
    totalLimiterHits_ += stats_.limiterHits;

    double peak = 0;
    for (std::size_t k = 0; k < cells; ++k) {
        out[k] = clamp01(out[k]);
        peak = std::max(peak, out[k]);
        prevOut_[k] = out[k];
    }
    stats_.peak = peak;
    havePrev_ = true;
}

// ------------------------------------------------------------------ analysis
ShowAnalysis8 analyze(const Show8& s) {
    ShowAnalysis8 a;
    a.instances = static_cast<int>(s.instances.size());
    std::set<AttributeId> driven;
    bool first = true;
    for (const auto& d : s.instances) {
        if (d.enabled) ++a.enabled;
        if (d.protect) ++a.protectedCount;
        if (first) {
            a.minPriority = a.maxPriority = d.priority;
            first = false;
        }
        a.minPriority = std::min(a.minPriority, d.priority);
        a.maxPriority = std::max(a.maxPriority, d.priority);
        if (d.attributes.empty()) a.drivesAllAttributes = true;
        for (AttributeId at : d.attributes) driven.insert(at);
        bool strobe = std::find(d.attributes.begin(), d.attributes.end(),
                                attr::Strobe) != d.attributes.end();
        if (strobe || d.flashLevel > 0.9) ++a.strobeRisk;
        if (d.fadeInSec == 0 && d.fadeOutSec == 0 && d.releaseMode == ReleaseMode::Fade)
            a.warnings.push_back("instance '" + d.name +
                                 "' snaps in/out (zero fades)");
    }
    a.drivenAttributes.assign(driven.begin(), driven.end());
    for (std::size_t i = 0; i < s.instances.size(); ++i)
        for (std::size_t j = i + 1; j < s.instances.size(); ++j) {
            const auto& x = s.instances[i];
            const auto& y = s.instances[j];
            if (x.priority != y.priority || !x.enabled || !y.enabled) continue;
            bool attrOverlap = x.attributes.empty() || y.attributes.empty();
            if (!attrOverlap)
                for (AttributeId at : x.attributes)
                    if (std::find(y.attributes.begin(), y.attributes.end(), at) !=
                        y.attributes.end())
                        attrOverlap = true;
            bool maskOverlap = x.mask == MaskMode8::All || y.mask == MaskMode8::All ||
                               x.mask == y.mask;
            if (attrOverlap && maskOverlap) ++a.potentialConflicts;
        }
    if (a.potentialConflicts > 0)
        a.warnings.push_back(std::to_string(a.potentialConflicts) +
                             " same-priority instance pair(s) may conflict; "
                             "LTP tiebreak applies");
    if (a.strobeRisk > 0 && !s.safety.strobeLimit)
        a.warnings.push_back("strobe-capable instances with strobe limiter OFF");
    a.timelineBeats = s.timeline.durationBeats();
    a.timelineSec = s.timeline.beatToSec(a.timelineBeats);
    if (!s.timeline.clips.empty() && s.timeline.markers.empty())
        a.warnings.push_back("timeline has clips but no markers/sections");
    return a;
}

// ------------------------------------------------------------------ library
int ShowLibrary8::store(ShowEntry8 entry, bool overwriteSameName) {
    if (entry.category.empty()) entry.category = entry.show.category;
    if (entry.tags.empty()) entry.tags = entry.show.tags;
    if (overwriteSameName)
        for (auto& e : entries_)
            if (lower(e.show.name) == lower(entry.show.name) &&
                lower(e.category) == lower(entry.category)) {
                int id = e.id;
                e = std::move(entry);
                e.id = id;
                return id;
            }
    entry.id = nextId_++;
    entries_.push_back(std::move(entry));
    return entries_.back().id;
}
const ShowEntry8* ShowLibrary8::recall(int id) const noexcept {
    for (const auto& e : entries_) if (e.id == id) return &e;
    return nullptr;
}
const ShowEntry8* ShowLibrary8::recallByName(std::string_view name) const noexcept {
    for (const auto& e : entries_)
        if (lower(e.show.name) == lower(name)) return &e;
    return nullptr;
}
bool ShowLibrary8::remove(int id) {
    for (std::size_t i = 0; i < entries_.size(); ++i)
        if (entries_[i].id == id) {
            entries_.erase(entries_.begin() + static_cast<long>(i));
            return true;
        }
    return false;
}
int ShowLibrary8::duplicate(int id) {
    const ShowEntry8* e = recall(id);
    if (!e) return -1;
    ShowEntry8 copy = *e;
    copy.show.name += " copy";
    copy.useCount = 0;
    return store(std::move(copy), false);
}
bool ShowLibrary8::rename(int id, std::string name) {
    for (auto& e : entries_)
        if (e.id == id) { e.show.name = std::move(name); return true; }
    return false;
}
bool ShowLibrary8::setFavorite(int id, bool fav) {
    for (auto& e : entries_)
        if (e.id == id) { e.favorite = fav; return true; }
    return false;
}
bool ShowLibrary8::setRating(int id, double rating) {
    for (auto& e : entries_)
        if (e.id == id) { e.rating = std::clamp(rating, 0.0, 5.0); return true; }
    return false;
}
void ShowLibrary8::noteUse(int id) {
    for (auto& e : entries_) if (e.id == id) ++e.useCount;
}
std::vector<const ShowEntry8*> ShowLibrary8::search(std::string_view query) const {
    std::vector<const ShowEntry8*> r;
    for (const auto& e : entries_) {
        bool hit = query.empty() || containsCi(e.show.name, query) ||
                   containsCi(e.category, query);
        for (const auto& t : e.tags) hit = hit || containsCi(t, query);
        if (hit) r.push_back(&e);
    }
    return r;
}
std::vector<const ShowEntry8*> ShowLibrary8::filter(std::string_view category,
                                                    bool favoritesOnly) const {
    std::vector<const ShowEntry8*> r;
    for (const auto& e : entries_)
        if ((category.empty() || lower(e.category) == lower(category)) &&
            (!favoritesOnly || e.favorite))
            r.push_back(&e);
    return r;
}
std::vector<const ShowEntry8*> ShowLibrary8::sorted(ShowSort8 by) const {
    std::vector<const ShowEntry8*> r;
    for (const auto& e : entries_) r.push_back(&e);
    std::stable_sort(r.begin(), r.end(), [&](const ShowEntry8* a, const ShowEntry8* b) {
        switch (by) {
            case ShowSort8::Name: return lower(a->show.name) < lower(b->show.name);
            case ShowSort8::Category: return lower(a->category) < lower(b->category);
            case ShowSort8::MostUsed: return a->useCount > b->useCount;
            case ShowSort8::Rating: return a->rating > b->rating;
            case ShowSort8::FavoritesFirst: return a->favorite > b->favorite;
        }
        return false;
    });
    return r;
}
std::size_t ShowLibrary8::merge(const ShowLibrary8& other, bool overwrite) {
    std::size_t n = 0;
    for (const auto& e : other.entries_) {
        if (!overwrite && recallByName(e.show.name)) continue;
        store(e, overwrite);
        ++n;
    }
    return n;
}
std::vector<Issue> ShowLibrary8::validateAll() const {
    std::vector<Issue> r;
    for (const auto& e : entries_) {
        auto v = e.show.validate();
        r.insert(r.end(), v.begin(), v.end());
    }
    return r;
}
std::string ShowLibrary8::exportText() const {
    std::ostringstream o;
    o << "lumen-fx8-library 1\n";
    for (const auto& e : entries_) {
        o << "entry category=" << quote(e.category)
          << " favorite=" << (e.favorite ? 1 : 0)
          << " rating=" << fmt(e.rating) << " uses=" << e.useCount << " tags=";
        for (std::size_t i = 0; i < e.tags.size(); ++i) {
            if (i) o << ',';
            o << e.tags[i];
        }
        o << "\n" << showToText(e.show);
    }
    o << "end-library\n";
    return o.str();
}
int ShowLibrary8::importText(std::string_view text, std::string* error) {
    auto fail = [&](std::string msg) {
        if (error) *error = std::move(msg);
        return -1;
    };
    // Split into entry blocks, parse into a temp library (atomic).
    std::vector<std::string> lines;
    {
        std::istringstream in{std::string(text)};
        std::string line;
        while (std::getline(in, line)) lines.push_back(line);
    }
    if (lines.empty() || lines[0].rfind("lumen-fx8-library 1", 0) != 0)
        return fail("missing lumen-fx8-library 1 header");
    ShowLibrary8 tmp;
    std::size_t i = 1;
    int imported = 0;
    while (i < lines.size()) {
        if (lines[i].empty()) { ++i; continue; }
        if (lines[i] == "end-library") break;
        if (lines[i].rfind("entry ", 0) != 0 && lines[i] != "entry")
            return fail("expected entry, got: " + lines[i]);
        std::vector<std::string> toks;
        if (!tokenize(lines[i], toks)) return fail("bad entry line");
        Kv kv;
        if (!parseKv(toks, 1, kv)) return fail("bad entry line");
        ++i;
        std::string block;
        while (i < lines.size()) {
            block += lines[i] + "\n";
            bool done = lines[i] == "end";
            ++i;
            if (done) break;
        }
        Show8 show;
        std::string err;
        if (!showFromText(block, show, &err)) return fail(err);
        ShowEntry8 e;
        e.show = std::move(show);
        e.category = kv.str("category");
        e.favorite = kv.boolean("favorite");
        e.rating = kv.num("rating");
        e.useCount = static_cast<int>(kv.integer("uses"));
        std::stringstream ss(kv.str("tags"));
        std::string t;
        while (std::getline(ss, t, ',')) if (!t.empty()) e.tags.push_back(t);
        tmp.store(std::move(e), false);
        ++imported;
    }
    *this = std::move(tmp);
    return imported;
}

namespace {
InstanceDef inst(std::string name, std::string src, int prio, double fadeIn,
                 double fadeOut) {
    InstanceDef d = makeInstance(std::move(name), std::move(src));
    d.priority = prio;
    d.fadeInSec = fadeIn;
    d.fadeOutSec = fadeOut;
    return d;
}
} // namespace

ShowLibrary8 ShowLibrary8::factory() {
    ShowLibrary8 lib;
    {   // Club night: base wash protected, drop hits kill each other.
        Show8 s;
        s.name = "Club Night";
        s.category = "club";
        s.tags = {"techno", "drop", "strobe"};
        auto wash = inst("Base Wash", "fx7:Aurora Field", 0, 4, 4);
        wash.protect = true;
        wash.attributes = {attr::Dimmer, attr::Red, attr::Green, attr::Blue};
        s.add(wash);
        auto chase = inst("Beat Chase", "fx7:Techno Euclid", 10, 0.5, 0.5);
        chase.killOthersOnGo = true; chase.killGroup = 1;
        s.add(chase);
        auto strobe = inst("Strobe Hits", "fx4:strobe pulse", 20, 0, 0);
        strobe.releaseMode = ReleaseMode::Stomp;
        strobe.killOthersOnGo = true; strobe.killGroup = 1;
        strobe.attributes = {attr::Dimmer, attr::Strobe};
        s.add(strobe);
        auto mover = inst("Mover Orbit", "fx7:Vortex Orbit", 5, 2, 2);
        mover.attributes = {attr::Pan, attr::Tilt};
        mover.masterGroup = 0;
        s.add(mover);
        s.setAttrMode(attr::Dimmer, Arbitration::Htp);
        s.timeline.setTempo({{0, 128}});
        s.timeline.addMarker({"Intro", "intro", 0});
        s.timeline.addMarker({"Drop", "drop", 32});
        s.timeline.addMarker({"Break", "break", 64});
        s.timeline.addClip({"Wash", 0, 0, 0, 96, 8, 8, 1, true, false});
        s.timeline.addClip({"Chase", 1, 1, 16, 48, 0, 0, 1, true, false});
        s.timeline.addClip({"Strobe", 2, 2, 32, 16, 0, 0, 0.9, true, false});
        s.timeline.addClip({"Orbit", 3, 3, 8, 80, 4, 4, 1, true, false});
        ShowEntry8 e; e.show = s; e.favorite = true; e.rating = 4.5;
        lib.store(std::move(e));
    }
    {   // Theatre: slow crossfades, hold house light, LTP colour.
        Show8 s;
        s.name = "Theatre Act";
        s.category = "theatre";
        s.tags = {"slow", "crossfade"};
        auto house = inst("House", "static:house", 0, 5, 5);
        house.protect = true;
        house.releaseMode = ReleaseMode::Hold;
        s.add(house);
        s.add(inst("Act Wash", "fx3:preset warm", 10, 6, 6));
        auto special = inst("Special", "fx2:follow spot", 20, 3, 3);
        special.autoReleaseSec = 120;
        s.add(special);
        s.setAttrMode(attr::Red, Arbitration::Ltp);
        s.setAttrMode(attr::Green, Arbitration::Ltp);
        s.setAttrMode(attr::Blue, Arbitration::Ltp);
        s.safety.slewPerSec = 0.5;
        s.timeline.setTempo({{0, 60}});
        s.timeline.addMarker({"Curtain", "act1", 0});
        s.timeline.addClip({"House", 0, 0, 0, 16, 0, 8, 1, true, false});
        s.timeline.addClip({"Wash", 1, 1, 8, 120, 8, 8, 1, true, false});
        ShowEntry8 e; e.show = s; e.rating = 4.0;
        lib.store(std::move(e));
    }
    {   // Ambient: everything slow, odd/even split, group masters.
        Show8 s;
        s.name = "Ambient Drift";
        s.category = "ambient";
        s.tags = {"chill", "slow"};
        auto a = inst("Odd Drift", "fx7:Coral Bloom", 0, 10, 10);
        a.mask = MaskMode8::Odd; a.masterGroup = 0;
        s.add(a);
        auto b = inst("Even Drift", "fx7:Ember Rain", 0, 12, 12);
        b.mask = MaskMode8::Even; b.masterGroup = 1;
        s.add(b);
        s.masters.groupMasters = {{0, 0.8}, {1, 0.8}};
        s.timeline.setTempo({{0, 80}});
        s.timeline.loopEnabled = true;
        s.timeline.loopStartBeat = 0;
        s.timeline.loopEndBeat = 64;
        s.timeline.addClip({"Odd", 0, 0, 0, 64, 16, 16, 1, true, false});
        s.timeline.addClip({"Even", 1, 1, 0, 64, 16, 16, 1, true, false});
        ShowEntry8 e; e.show = s; e.rating = 3.5;
        lib.store(std::move(e));
    }
    return lib;
}

// ------------------------------------------------------------------ AI hooks
ShowSuggestion8 suggestShow(const AiContext8& ctx, const fx2::TeachLog* teach) {
    ShowSuggestion8 out;
    const std::string intent = lower(ctx.intent);
    auto has = [&](std::string_view w) { return intent.find(w) != std::string::npos; };
    const bool strobe = has("strobe") || has("flash") || has("techno") ||
                        has("drop") || has("party") || has("club");
    const bool ambient = has("ambient") || has("chill") || has("slow") ||
                         has("calm") || has("drift");
    const bool theatre = has("theatre") || has("theater") || has("stage play") ||
                         has("musical");
    const bool safe = has("safe") || has("epilep") || has("photosens");
    const double energy = clamp01(ctx.energy);

    Show8 s;
    s.name = theatre ? "Suggested Theatre" : ambient ? "Suggested Ambient"
                                                     : "Suggested Club";
    s.category = theatre ? "theatre" : ambient ? "ambient" : "club";
    double fade = ambient ? 10.0 : theatre ? 5.0 : 1.0 - 0.7 * energy;
    auto wash = inst("Base Wash", "fx7:Aurora Field", 0, fade * 2, fade * 2);
    wash.protect = true;
    wash.attributes = {attr::Dimmer, attr::Red, attr::Green, attr::Blue,
                       attr::White};
    s.add(wash);
    auto main = inst(ambient ? "Drift" : "Beat Effect",
                     ambient ? "fx7:Coral Bloom" : "fx7:Techno Euclid", 10,
                     fade, fade);
    main.killOthersOnGo = !ambient && !theatre;
    main.killGroup = 1;
    s.add(main);
    if (strobe && !ambient) {
        auto hit = inst("Strobe Hits", "fx4:strobe pulse", 20, 0, 0);
        hit.releaseMode = ReleaseMode::Stomp;
        hit.killOthersOnGo = true;
        hit.killGroup = 1;
        hit.attributes = {attr::Dimmer, attr::Strobe};
        hit.flashLevel = safe ? 0.7 : 1.0;
        s.add(hit);
    }
    auto mover = inst("Movement", "fx7:Vortex Orbit", 5, fade * 2, fade * 2);
    mover.attributes = {attr::Pan, attr::Tilt};
    s.add(mover);
    s.setAttrMode(attr::Dimmer, Arbitration::Htp);
    s.safety.strobeLimit = true; // always on in suggestions
    s.safety.maxFlashesPerSec = safe ? 2.0 : 3.0;
    s.safety.slewPerSec = theatre || ambient ? 0.5 : 2.0;
    if (ctx.wantTimeline) {
        s.timeline.setTempo({{0, std::clamp(ctx.bpm, 40.0, 200.0)}});
        s.timeline.addMarker({"Intro", "intro", 0});
        s.timeline.addMarker({"Main", strobe ? "drop" : "main", 32});
        s.timeline.addClip({"Wash", 0, 0, 0, 96, 8, 8, 1, true, false});
        s.timeline.addClip({"Main", 1, 1, 16, 64, 0, 4, 1, true, false});
        if (strobe && !ambient)
            s.timeline.addClip({"Hits", 2, 2, 32, 16, 0, 0, 0.9, true, false});
        s.timeline.addClip({"Move", static_cast<int>(s.instances.size()) - 1, 3,
                            8, 80, 4, 4, 1, true, false});
    }
    out.show = std::move(s);
    out.confidence = 0.55 + (strobe || ambient || theatre ? 0.2 : 0.0) +
                     (safe ? 0.05 : 0.0);
    if (teach) out.confidence += teach->bias();
    out.confidence = clamp01(out.confidence);
    std::ostringstream why;
    why << "Protected base wash + " << (ambient ? "slow drift" : "beat effect")
        << (strobe && !ambient ? " + stomp-release strobe hits in a kill group" : "")
        << " + movement; dimmer HTP; strobe limiter "
        << out.show.safety.maxFlashesPerSec << "/s"
        << (safe ? " (tightened for photosensitivity)" : "")
        << "; fades " << fade << "s for energy " << energy << ".";
    out.rationale = why.str();
    return out;
}
std::string explainInstance(const InstanceDef& d) {
    std::ostringstream o;
    o << d.name << " [" << (d.sourceRef.empty() ? "no source" : d.sourceRef)
      << "] priority " << d.priority << ", blend " << fx3::blendName(d.blend)
      << ", mask " << maskModeName(d.mask)
      << ", fade in " << d.fadeInSec << "s/" << fadeCurveName(d.fadeInCurve)
      << ", out " << d.fadeOutSec << "s/" << fadeCurveName(d.fadeOutCurve)
      << ", release " << releaseModeName(d.releaseMode);
    if (d.protect) o << ", protected";
    if (d.killOthersOnGo) o << ", kills others on go";
    if (d.autoReleaseSec > 0) o << ", auto-release " << d.autoReleaseSec << "s";
    if (!d.enabled) o << ", DISABLED";
    return o.str();
}
std::string explain(const Show8& s) {
    auto a = analyze(s);
    std::ostringstream o;
    o << "Show '" << s.name << "' (" << a.instances << " instances, "
      << a.enabled << " enabled, " << a.protectedCount << " protected, "
      << "priorities " << a.minPriority << ".." << a.maxPriority << "), "
      << "timeline " << a.timelineBeats << " beats (" << a.timelineSec
      << "s), strobe limiter "
      << (s.safety.strobeLimit ? "on" : "OFF") << " at "
      << s.safety.maxFlashesPerSec << "/s.";
    for (const auto& w : a.warnings) o << " Warning: " << w << ".";
    return o.str();
}

} // namespace lumen::fx8
