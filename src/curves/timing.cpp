#include "lumen/curves/timing.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace lumen::curves {
namespace {
std::string fmt(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}
std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool parseDouble(const std::string& s, double& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    out = std::strtod(s.c_str(), &end);
    return end && *end == '\0' && std::isfinite(out);
}
void checkSpec(const TimingSpec& s, const std::string& where,
               std::vector<std::string>& errs) {
    if (s.delay && (!std::isfinite(*s.delay) || *s.delay < 0))
        errs.push_back(where + ": delay must be >= 0");
    if (s.fade && (!std::isfinite(*s.fade) || *s.fade < 0))
        errs.push_back(where + ": fade must be >= 0");
    if (s.snapAt && (!std::isfinite(*s.snapAt) || *s.snapAt < 0 || *s.snapAt > 1))
        errs.push_back(where + ": snapAt must be in [0,1]");
    if (s.curve) {
        std::string why;
        if (!s.curve->valid(&why)) errs.push_back(where + ": curve: " + why);
    }
}
}  // namespace

const char* attrClassName(AttrClass c) {
    switch (c) {
        case AttrClass::Intensity: return "Intensity";
        case AttrClass::Position: return "Position";
        case AttrClass::Color: return "Color";
        case AttrClass::Beam: return "Beam";
        case AttrClass::Focus: return "Focus";
        case AttrClass::Control: return "Control";
        case AttrClass::Other: return "Other";
    }
    return "Other";
}
std::optional<AttrClass> attrClassFromName(const std::string& name) {
    for (int i = 0; i <= static_cast<int>(AttrClass::Other); ++i) {
        auto c = static_cast<AttrClass>(i);
        if (name == attrClassName(c)) return c;
    }
    return std::nullopt;
}
const char* snapModeName(SnapMode m) {
    switch (m) {
        case SnapMode::Fade: return "fade";
        case SnapMode::SnapStart: return "snap-start";
        case SnapMode::SnapEnd: return "snap-end";
        case SnapMode::SnapAt: return "snap-at";
    }
    return "fade";
}
SnapMode suggestedSnapMode(const std::string& attribute, AttrClass cls) {
    std::string a = lower(attribute);
    auto has = [&](const char* sub) { return a.find(sub) != std::string::npos; };
    if (has("gobo") || has("wheel") || has("prism") || has("strobe") ||
        has("macro") || has("control") || has("reset") || has("lamp"))
        return SnapMode::SnapStart;
    if (has("shutter")) return SnapMode::SnapEnd;
    if (cls == AttrClass::Control) return SnapMode::SnapStart;
    return SnapMode::Fade;
}
std::string AttrRef::describe() const {
    return "F" + std::to_string(fixture) + "." + attribute + " (" +
           attrClassName(cls) + ")";
}

std::string ResolvedTiming::describe() const {
    std::ostringstream os;
    os << "delay " << fmt(delay) << "s (" << delayFrom << "), fade " << fmt(fade)
       << "s (" << fadeFrom << "), curve " << curve.describe() << " (" << curveFrom
       << "), snap " << snapModeName(snap);
    if (snap == SnapMode::SnapAt) os << "@" << fmt(snapAt);
    os << " (" << snapFrom << ")";
    return os.str();
}
ResolvedTiming ResolvedTiming::scaled(double rate) const {
    ResolvedTiming r = *this;
    if (rate > 0 && std::isfinite(rate)) { r.delay /= rate; r.fade /= rate; }
    return r;
}

ResolvedTiming TimingLayers::resolve(const AttrRef& attr) const {
    ResolvedTiming r;
    r.delay = defaultDelay; r.fade = defaultFade;
    r.curve = defaultCurve; r.snap = defaultSnap;
    auto apply = [&](const TimingSpec& s, const std::string& from) {
        if (s.delay) { r.delay = *s.delay; r.delayFrom = from; }
        if (s.fade) { r.fade = *s.fade; r.fadeFrom = from; }
        if (s.curve) { r.curve = *s.curve; r.curveFrom = from; }
        if (s.snap) { r.snap = *s.snap; r.snapFrom = from; }
        if (s.snapAt) r.snapAt = *s.snapAt;
    };
    if (auto it = byClass.find(attr.cls); it != byClass.end())
        apply(it->second, std::string("class:") + attrClassName(attr.cls));
    if (auto it = byAttribute.find(attr.attribute); it != byAttribute.end())
        apply(it->second, "attribute:" + attr.attribute);
    if (auto it = byFixture.find(attr.fixture); it != byFixture.end())
        apply(it->second, "fixture:" + std::to_string(attr.fixture));
    if (auto it = partOf.find(attr); it != partOf.end())
        for (const auto& part : parts)
            if (part.id == it->second)
                apply(part.timing, "part:" + std::to_string(part.id) +
                      (part.name.empty() ? "" : " " + part.name));
    if (auto it = byFixtureAttr.find(attr); it != byFixtureAttr.end())
        apply(it->second, "fixture-attribute:F" + std::to_string(attr.fixture) +
              "." + attr.attribute);
    return r;
}

std::vector<std::string> TimingLayers::validate() const {
    std::vector<std::string> errs;
    if (!std::isfinite(defaultDelay) || defaultDelay < 0)
        errs.push_back("default delay must be >= 0");
    if (!std::isfinite(defaultFade) || defaultFade < 0)
        errs.push_back("default fade must be >= 0");
    std::string why;
    if (!defaultCurve.valid(&why)) errs.push_back("default curve: " + why);
    for (const auto& [cls, s] : byClass)
        checkSpec(s, std::string("class:") + attrClassName(cls), errs);
    for (const auto& [name, s] : byAttribute) checkSpec(s, "attribute:" + name, errs);
    for (const auto& [fx, s] : byFixture)
        checkSpec(s, "fixture:" + std::to_string(fx), errs);
    std::set<int> partIds;
    for (const auto& part : parts) {
        if (part.id < 1) errs.push_back("part id must be >= 1");
        if (!partIds.insert(part.id).second)
            errs.push_back("duplicate part id " + std::to_string(part.id));
        checkSpec(part.timing, "part:" + std::to_string(part.id), errs);
    }
    for (const auto& [attr, id] : partOf)
        if (!partIds.count(id))
            errs.push_back(attr.describe() + " assigned to missing part " +
                           std::to_string(id));
    for (const auto& [attr, s] : byFixtureAttr) checkSpec(s, attr.describe(), errs);
    return errs;
}

std::pair<double, std::optional<AttrRef>>
TimingLayers::durationOver(const std::vector<AttrRef>& attrs) const {
    double best = 0.0;
    std::optional<AttrRef> who;
    for (const auto& a : attrs) {
        double total = resolve(a).total();
        if (!who || total > best) { best = total; who = a; }
    }
    return {best, who};
}
std::string TimingLayers::describe(const std::vector<AttrRef>& attrs) const {
    std::ostringstream os;
    auto [dur, who] = durationOver(attrs);
    os << "cue timing: default delay " << fmt(defaultDelay) << "s fade "
       << fmt(defaultFade) << "s, " << parts.size() << " part(s), duration "
       << fmt(dur) << "s";
    if (who) os << " (set by " << who->describe() << ")";
    for (const auto& a : attrs)
        os << "\n  " << a.describe() << ": " << resolve(a).describe();
    return os.str();
}

// ------------------------------------------------------------ serialization
namespace {
std::string specFields(const TimingSpec& s) {
    std::ostringstream os;
    if (s.delay) os << "\tdelay=" << fmt(*s.delay);
    if (s.fade) os << "\tfade=" << fmt(*s.fade);
    if (s.snap) os << "\tsnap=" << snapModeName(*s.snap);
    if (s.snapAt) os << "\tsnapAt=" << fmt(*s.snapAt);
    if (s.curve) os << "\tcurve=" << serializeCurve(*s.curve);
    return os.str();
}
Status parseSpecFields(const std::vector<std::string>& fields, std::size_t from,
                       TimingSpec& out) {
    for (std::size_t i = from; i < fields.size(); ++i) {
        const std::string& f = fields[i];
        auto eq = f.find('=');
        if (eq == std::string::npos) return Status::fail("bad field '" + f + "'");
        std::string key = f.substr(0, eq), val = f.substr(eq + 1);
        double d = 0;
        if (key == "delay" || key == "fade" || key == "snapAt") {
            if (!parseDouble(val, d)) return Status::fail("bad " + key);
            if (key == "delay") out.delay = d;
            else if (key == "fade") out.fade = d;
            else out.snapAt = d;
        } else if (key == "snap") {
            bool found = false;
            for (auto m : {SnapMode::Fade, SnapMode::SnapStart, SnapMode::SnapEnd,
                           SnapMode::SnapAt})
                if (val == snapModeName(m)) { out.snap = m; found = true; }
            if (!found) return Status::fail("bad snap mode '" + val + "'");
        } else if (key == "curve") {
            Curve c;
            if (auto st = deserializeCurve(val, c); !st) return st;
            out.curve = c;
        } else return Status::fail("unknown field '" + key + "'");
    }
    return Status::success();
}
std::vector<std::string> splitTabs(const std::string& line) {
    std::vector<std::string> out;
    std::stringstream ss(line);
    std::string f;
    while (std::getline(ss, f, '\t')) out.push_back(f);
    return out;
}
}  // namespace

std::string TimingLayers::serialize() const {
    std::ostringstream os;
    os << "lumen-timing1\n";
    TimingSpec def;
    def.delay = defaultDelay; def.fade = defaultFade;
    def.snap = defaultSnap; def.curve = defaultCurve;
    os << "default" << specFields(def) << "\n";
    for (const auto& [cls, s] : byClass)
        os << "class\t" << attrClassName(cls) << specFields(s) << "\n";
    for (const auto& [name, s] : byAttribute)
        os << "attribute\t" << name << specFields(s) << "\n";
    for (const auto& [fx, s] : byFixture)
        os << "fixture\t" << fx << specFields(s) << "\n";
    for (const auto& part : parts)
        os << "part\t" << part.id << "\t" << part.name << specFields(part.timing) << "\n";
    for (const auto& [attr, id] : partOf)
        os << "partof\t" << attr.fixture << "\t" << attr.attribute << "\t"
           << attrClassName(attr.cls) << "\t" << id << "\n";
    for (const auto& [attr, s] : byFixtureAttr)
        os << "fixture-attribute\t" << attr.fixture << "\t" << attr.attribute
           << "\t" << attrClassName(attr.cls) << specFields(s) << "\n";
    return os.str();
}
Status TimingLayers::deserialize(const std::string& text) {
    std::istringstream is(text);
    std::string line;
    if (!std::getline(is, line) || line != "lumen-timing1")
        return Status::fail("missing 'lumen-timing1' header");
    TimingLayers loaded;
    int lineNo = 1;
    while (std::getline(is, line)) {
        ++lineNo;
        if (line.empty()) continue;
        auto f = splitTabs(line);
        auto fail = [&](const std::string& m) {
            return Status::fail("line " + std::to_string(lineNo) + ": " + m);
        };
        if (f[0] == "default") {
            TimingSpec s;
            if (auto st = parseSpecFields(f, 1, s); !st) return fail(st.error);
            loaded.defaultDelay = s.delay.value_or(0.0);
            loaded.defaultFade = s.fade.value_or(0.0);
            loaded.defaultSnap = s.snap.value_or(SnapMode::Fade);
            loaded.defaultCurve = s.curve.value_or(Curve::linear());
        } else if (f[0] == "class" && f.size() >= 2) {
            auto cls = attrClassFromName(f[1]);
            if (!cls) return fail("unknown class '" + f[1] + "'");
            TimingSpec s;
            if (auto st = parseSpecFields(f, 2, s); !st) return fail(st.error);
            loaded.byClass[*cls] = s;
        } else if (f[0] == "attribute" && f.size() >= 2) {
            TimingSpec s;
            if (auto st = parseSpecFields(f, 2, s); !st) return fail(st.error);
            loaded.byAttribute[f[1]] = s;
        } else if (f[0] == "fixture" && f.size() >= 2) {
            TimingSpec s;
            if (auto st = parseSpecFields(f, 2, s); !st) return fail(st.error);
            loaded.byFixture[std::stoi(f[1])] = s;
        } else if (f[0] == "part" && f.size() >= 3) {
            CuePart part;
            part.id = std::stoi(f[1]);
            part.name = f[2];
            if (auto st = parseSpecFields(f, 3, part.timing); !st) return fail(st.error);
            loaded.parts.push_back(std::move(part));
        } else if (f[0] == "partof" && f.size() == 5) {
            auto cls = attrClassFromName(f[3]);
            if (!cls) return fail("unknown class '" + f[3] + "'");
            loaded.partOf[{std::stoi(f[1]), f[2], *cls}] = std::stoi(f[4]);
        } else if (f[0] == "fixture-attribute" && f.size() >= 4) {
            auto cls = attrClassFromName(f[3]);
            if (!cls) return fail("unknown class '" + f[3] + "'");
            TimingSpec s;
            if (auto st = parseSpecFields(f, 4, s); !st) return fail(st.error);
            loaded.byFixtureAttr[{std::stoi(f[1]), f[2], *cls}] = s;
        } else return fail("malformed line");
    }
    auto errs = loaded.validate();
    if (!errs.empty()) return Status::fail(errs.front());
    *this = std::move(loaded);
    return Status::success();
}

// ---------------------------------------------------------------------- fan
std::vector<std::string> FanSpec::validate() const {
    std::vector<std::string> errs;
    if (!std::isfinite(delayFrom) || delayFrom < 0) errs.push_back("fan delayFrom must be >= 0");
    if (!std::isfinite(delayTo) || delayTo < 0) errs.push_back("fan delayTo must be >= 0");
    if (fadeFrom >= 0 && fadeTo < 0) errs.push_back("fan fadeTo required with fadeFrom");
    if (fadeFrom < -1 || fadeTo < -1) errs.push_back("fan fade values must be >= 0 or -1");
    if (blockSize < 1) errs.push_back("fan blockSize must be >= 1");
    if (groupCount < 1) errs.push_back("fan groupCount must be >= 1");
    return errs;
}
std::vector<FanSlot> fanTimings(int count, const FanSpec& spec) {
    if (count <= 0) return {};
    int blocks = (count + std::max(1, spec.blockSize) - 1) / std::max(1, spec.blockSize);
    int groups = std::max(1, spec.groupCount);
    int slots = (blocks + groups - 1) / groups;
    // Rank of each slot under the fan mode (0 = first to move).
    auto rankOf = [&](int slot) {
        double center = (slots - 1) / 2.0;
        switch (spec.mode) {
            case FanMode::Linear: return static_cast<double>(slot);
            case FanMode::Reverse: return static_cast<double>(slots - 1 - slot);
            case FanMode::CenterOut: return std::abs(slot - center);
            case FanMode::EndsIn: return center - std::abs(slot - center);
            case FanMode::Wings:
                return static_cast<double>(std::min(slot, slots - 1 - slot));
        }
        return 0.0;
    };
    double maxRank = 0.0;
    for (int s = 0; s < slots; ++s) maxRank = std::max(maxRank, rankOf(s));
    std::vector<FanSlot> out(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        int block = i / std::max(1, spec.blockSize);
        int slot = (groups > 1) ? (block % groups) : block;
        double f = maxRank > 0 ? rankOf(slot) / maxRank : 0.0;
        FanSlot fs;
        fs.slot = slot; fs.slots = slots;
        fs.delay = spec.delayFrom + f * (spec.delayTo - spec.delayFrom);
        fs.fade = spec.fadeFrom >= 0
                      ? spec.fadeFrom + f * (spec.fadeTo - spec.fadeFrom) : -1.0;
        out[static_cast<std::size_t>(i)] = fs;
    }
    return out;
}
TimingLayers applyFan(const TimingLayers& layers,
                      const std::vector<AttrRef>& selection, const FanSpec& spec) {
    TimingLayers out = layers;
    auto slots = fanTimings(static_cast<int>(selection.size()), spec);
    for (std::size_t i = 0; i < selection.size(); ++i) {
        TimingSpec& s = out.byFixtureAttr[selection[i]];
        s.delay = slots[i].delay;
        if (slots[i].fade >= 0) s.fade = slots[i].fade;
    }
    return out;
}

// --------------------------------------------------------------- transitions
double FadeJob::progressAt(double now) const {
    double t = now - startTime - timing.delay;
    if (t < 0) return 0.0;
    if (timing.fade <= 0) return 1.0;
    return std::clamp(t / timing.fade, 0.0, 1.0);
}
double FadeJob::valueAt(double now) const {
    double p = progressAt(now);
    if (now < startTime + timing.delay) return from;
    switch (timing.snap) {
        case SnapMode::SnapStart: return to;
        case SnapMode::SnapEnd: return p >= 1.0 ? to : from;
        case SnapMode::SnapAt: return p >= timing.snapAt ? to : from;
        case SnapMode::Fade: break;
    }
    if (p >= 1.0) return to;
    if (p <= 0.0) return from;
    return from + (to - from) * timing.curve.sample(p);
}
FadeJob FadeJob::retarget(double now, double newTo, ResolvedTiming newTiming) const {
    FadeJob job;
    job.attr = attr;
    job.from = valueAt(now);
    job.to = newTo;
    job.timing = std::move(newTiming);
    job.startTime = now;
    return job;
}

CueTransition CueTransition::build(const std::map<AttrRef, double>& from,
                                   const std::map<AttrRef, double>& to,
                                   const TimingLayers& layers, double startTime,
                                   double fallback, bool releaseMissing) {
    CueTransition tr;
    for (const auto& [attr, target] : to) {
        FadeJob job;
        job.attr = attr;
        auto it = from.find(attr);
        job.from = it == from.end() ? fallback : it->second;
        job.to = target;
        job.timing = layers.resolve(attr);
        job.startTime = startTime;
        tr.jobs_[attr] = job;
    }
    if (releaseMissing)
        for (const auto& [attr, current] : from)
            if (!to.count(attr)) {
                FadeJob job;
                job.attr = attr; job.from = current; job.to = fallback;
                job.timing = layers.resolve(attr);
                job.startTime = startTime;
                tr.jobs_[attr] = job;
            }
    return tr;
}
std::map<AttrRef, double> CueTransition::valuesAt(double now) const {
    std::map<AttrRef, double> out;
    for (const auto& [attr, job] : jobs_) out[attr] = job.valueAt(now);
    return out;
}
std::optional<double> CueTransition::valueAt(const AttrRef& attr, double now) const {
    auto it = jobs_.find(attr);
    return it == jobs_.end() ? std::nullopt
                             : std::optional<double>(it->second.valueAt(now));
}
bool CueTransition::allDone(double now) const {
    for (const auto& [attr, job] : jobs_) { (void)attr; if (!job.done(now)) return false; }
    return true;
}
double CueTransition::endTime() const {
    double end = 0.0;
    for (const auto& [attr, job] : jobs_) { (void)attr; end = std::max(end, job.endTime()); }
    return end;
}
double CueTransition::duration() const {
    if (jobs_.empty()) return 0.0;
    double start = jobs_.begin()->second.startTime;
    for (const auto& [attr, job] : jobs_) { (void)attr; start = std::min(start, job.startTime); }
    return endTime() - start;
}
std::string CueTransition::describe(double now) const {
    std::ostringstream os;
    os << "transition: " << jobs_.size() << " attribute(s), duration "
       << fmt(duration()) << "s, " << (allDone(now) ? "done" : "running");
    for (const auto& [attr, job] : jobs_)
        os << "\n  " << attr.describe() << " " << fmt(job.from) << " -> " << fmt(job.to)
           << " now " << fmt(job.valueAt(now)) << " [" << job.timing.describe() << "]";
    return os.str();
}

}  // namespace lumen::curves
