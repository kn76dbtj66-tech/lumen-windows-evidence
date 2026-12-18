// LUMEN media5 — DMX personality decode/encode (see header; virtual only).
#include "lumen/media5/dmxcontrol.hpp"
#include <algorithm>
#include <cmath>
#include <set>
#include <sstream>

namespace lumen::media5 {
namespace {
double clampd(double v, double lo, double hi) { return std::clamp(v, lo, hi); }
const std::pair<ParamKind, const char*> kNames[] = {
    {ParamKind::Master,"master"},{ParamKind::Blackout,"blackout"},
    {ParamKind::Strobe,"strobe"},{ParamKind::Opacity,"opacity"},
    {ParamKind::ClipBank,"clip_bank"},{ParamKind::ClipIndex,"clip_index"},
    {ParamKind::PlayMode,"play_mode"},{ParamKind::Speed,"speed"},
    {ParamKind::Position,"position"},{ParamKind::Transition,"transition"},
    {ParamKind::Red,"red"},{ParamKind::Green,"green"},{ParamKind::Blue,"blue"},
    {ParamKind::ScaleX,"scale_x"},{ParamKind::ScaleY,"scale_y"},
    {ParamKind::PosX,"pos_x"},{ParamKind::PosY,"pos_y"},
    {ParamKind::Rotation,"rotation"},{ParamKind::Effect,"effect"},
    {ParamKind::EffectParam1,"effect_param1"},{ParamKind::EffectParam2,"effect_param2"},
    {ParamKind::Freeze,"freeze"},{ParamKind::LoopMode,"loop_mode"}};
ParamDef def(ParamKind k, int ch, int bits, double lo, double hi, double dflt) {
    ParamDef p; p.kind = k; p.name = toString(k); p.channel = ch; p.bits = bits;
    p.minValue = lo; p.maxValue = hi; p.defaultValue = dflt; return p;
}
double getField(const LayerState& s, ParamKind k) {
    switch (k) {
    case ParamKind::Master: return s.master;
    case ParamKind::Blackout: return s.blackout ? 1 : 0;
    case ParamKind::Strobe: return s.strobeHz;
    case ParamKind::Opacity: return s.opacity;
    case ParamKind::ClipBank: return s.clipBank;
    case ParamKind::ClipIndex: return s.clipIndex;
    case ParamKind::PlayMode: return s.playMode;
    case ParamKind::Speed: return s.speed;
    case ParamKind::Position: return s.position01;
    case ParamKind::Transition: return s.transitionSec;
    case ParamKind::Red: return s.red;
    case ParamKind::Green: return s.green;
    case ParamKind::Blue: return s.blue;
    case ParamKind::ScaleX: return s.scaleX;
    case ParamKind::ScaleY: return s.scaleY;
    case ParamKind::PosX: return s.posX;
    case ParamKind::PosY: return s.posY;
    case ParamKind::Rotation: return s.rotationDeg;
    case ParamKind::Effect: return s.effect;
    case ParamKind::EffectParam1: return s.effectParam1;
    case ParamKind::EffectParam2: return s.effectParam2;
    case ParamKind::Freeze: return s.freeze ? 1 : 0;
    case ParamKind::LoopMode: return s.loopMode;
    }
    return 0;
}
void setField(LayerState& s, ParamKind k, double v) {
    switch (k) {
    case ParamKind::Master: s.master = v; break;
    case ParamKind::Blackout: s.blackout = v >= 0.5; break;
    case ParamKind::Strobe: s.strobeHz = v; break;
    case ParamKind::Opacity: s.opacity = v; break;
    case ParamKind::ClipBank: s.clipBank = int(std::lround(v)); break;
    case ParamKind::ClipIndex: s.clipIndex = int(std::lround(v)); break;
    case ParamKind::PlayMode: s.playMode = int(std::lround(v)); break;
    case ParamKind::Speed: s.speed = v; break;
    case ParamKind::Position: s.position01 = v; break;
    case ParamKind::Transition: s.transitionSec = v; break;
    case ParamKind::Red: s.red = v; break;
    case ParamKind::Green: s.green = v; break;
    case ParamKind::Blue: s.blue = v; break;
    case ParamKind::ScaleX: s.scaleX = v; break;
    case ParamKind::ScaleY: s.scaleY = v; break;
    case ParamKind::PosX: s.posX = v; break;
    case ParamKind::PosY: s.posY = v; break;
    case ParamKind::Rotation: s.rotationDeg = v; break;
    case ParamKind::Effect: s.effect = int(std::lround(v)); break;
    case ParamKind::EffectParam1: s.effectParam1 = v; break;
    case ParamKind::EffectParam2: s.effectParam2 = v; break;
    case ParamKind::Freeze: s.freeze = v >= 0.5; break;
    case ParamKind::LoopMode: s.loopMode = int(std::lround(v)); break;
    }
}
} // namespace

std::string toString(ParamKind k) {
    for (auto& [kind, name] : kNames) if (kind == k) return name;
    return "unknown";
}
std::optional<ParamKind> paramKindFromString(const std::string& s) {
    for (auto& [kind, name] : kNames) if (s == name) return kind;
    return std::nullopt;
}
bool isDiscrete(ParamKind k) {
    switch (k) {
    case ParamKind::Blackout: case ParamKind::ClipBank: case ParamKind::ClipIndex:
    case ParamKind::PlayMode: case ParamKind::Effect: case ParamKind::Freeze:
    case ParamKind::LoopMode: return true;
    default: return false;
    }
}
bool isBipolar(ParamKind k) {
    return k == ParamKind::PosX || k == ParamKind::PosY || k == ParamKind::Rotation;
}

int Personality::footprint() const {
    int fp = 0;
    for (auto& p : params) fp = std::max(fp, p.lastChannel());
    return fp;
}
const ParamDef* Personality::find(ParamKind k) const {
    for (auto& p : params) if (p.kind == k) return &p;
    return nullptr;
}
std::vector<std::string> Personality::validate() const {
    std::vector<std::string> errs;
    if (name.empty()) errs.push_back("personality name is empty");
    if (params.empty()) errs.push_back("personality has no params");
    std::set<ParamKind> kinds;
    std::set<int> used;
    for (auto& p : params) {
        if (!kinds.insert(p.kind).second)
            errs.push_back("duplicate param kind: " + toString(p.kind));
        if (p.bits != 8 && p.bits != 16)
            errs.push_back(toString(p.kind) + ": bits must be 8 or 16");
        if (p.channel < 1 || p.lastChannel() > 512)
            errs.push_back(toString(p.kind) + ": channel out of range");
        if (!(p.minValue < p.maxValue))
            errs.push_back(toString(p.kind) + ": min must be < max");
        if (p.defaultValue < p.minValue || p.defaultValue > p.maxValue)
            errs.push_back(toString(p.kind) + ": default out of range");
        for (int c = p.channel; c <= p.lastChannel(); ++c)
            if (!used.insert(c).second)
                errs.push_back("channel overlap at " + std::to_string(c));
    }
    return errs;
}
bool Personality::fitsAt(int baseAddress) const {
    return baseAddress >= 1 && footprint() > 0 &&
           baseAddress + footprint() - 1 <= 512;
}

Personality compactPersonality() {
    Personality p; p.name = "compact";
    p.params = {def(ParamKind::Master,1,8,0,1,1), def(ParamKind::Opacity,2,8,0,1,1),
        def(ParamKind::ClipBank,3,8,0,15,0), def(ParamKind::ClipIndex,4,8,0,63,0),
        def(ParamKind::Speed,5,8,-4,4,1), def(ParamKind::Position,6,8,0,1,0),
        def(ParamKind::PlayMode,7,8,0,3,0), def(ParamKind::Blackout,8,8,0,1,0)};
    return p;
}
Personality standardPersonality() {
    Personality p; p.name = "standard";
    p.params = {def(ParamKind::Master,1,8,0,1,1), def(ParamKind::Blackout,2,8,0,1,0),
        def(ParamKind::Strobe,3,8,0,20,0), def(ParamKind::Opacity,4,8,0,1,1),
        def(ParamKind::ClipBank,5,8,0,15,0), def(ParamKind::ClipIndex,6,8,0,63,0),
        def(ParamKind::PlayMode,7,8,0,3,0), def(ParamKind::LoopMode,8,8,0,2,0),
        def(ParamKind::Speed,9,16,-4,4,1), def(ParamKind::Position,11,16,0,1,0),
        def(ParamKind::Transition,13,8,0,10,0),
        def(ParamKind::Red,14,8,0,1,1), def(ParamKind::Green,15,8,0,1,1),
        def(ParamKind::Blue,16,8,0,1,1),
        def(ParamKind::ScaleX,17,8,0,4,1), def(ParamKind::ScaleY,18,8,0,4,1),
        def(ParamKind::Freeze,19,8,0,1,0), def(ParamKind::Effect,20,8,0,31,0)};
    return p;
}
Personality extendedPersonality() {
    Personality p = standardPersonality(); p.name = "extended";
    // Extended widens colour/opacity to 16-bit by appending a fine block and
    // adds position/rotation/effect params after the standard footprint.
    p.params.push_back(def(ParamKind::PosX,21,16,-1,1,0));
    p.params.push_back(def(ParamKind::PosY,23,16,-1,1,0));
    p.params.push_back(def(ParamKind::Rotation,25,16,-180,180,0));
    p.params.push_back(def(ParamKind::EffectParam1,27,8,0,1,0));
    p.params.push_back(def(ParamKind::EffectParam2,28,8,0,1,0));
    return p;
}
std::vector<Personality> builtinPersonalities() {
    return {compactPersonality(), standardPersonality(), extendedPersonality()};
}
std::optional<Personality> personalityByName(const std::string& name) {
    for (auto& p : builtinPersonalities()) if (p.name == name) return p;
    return std::nullopt;
}

double speedFromNorm(double n) {
    n = clampd(n, 0, 1);
    if (n < 0.45) return -4.0 * (0.45 - n) / 0.45;
    if (n > 0.55) return 4.0 * (n - 0.55) / 0.45;
    return 0.0;
}
double normFromSpeed(double s) {
    s = clampd(s, -4, 4);
    if (s < 0) return 0.45 * (1.0 + s / 4.0);
    if (s > 0) return 0.55 + 0.45 * s / 4.0;
    return 0.5;
}

double LayerState::effectiveOpacity() const {
    return blackout ? 0.0 : clampd(master, 0, 1) * clampd(opacity, 0, 1);
}

DecodeResult decodeDmx(const Personality& p, const std::vector<std::uint8_t>& universe,
                       int baseAddress) {
    DecodeResult r;
    auto errs = p.validate();
    if (!errs.empty()) { r.errors = errs; return r; }
    if (!p.fitsAt(baseAddress)) {
        r.errors.push_back("personality does not fit at base address " +
                           std::to_string(baseAddress));
        return r;
    }
    if (int(universe.size()) < baseAddress + p.footprint() - 1) {
        r.errors.push_back("universe frame too short for footprint");
        return r;
    }
    // LayerState defaults keep params absent from the personality neutral.
    for (auto& d : p.params) {
        int idx = baseAddress - 1 + d.channel - 1;
        double norm;
        if (d.bits == 16)
            norm = (universe[idx] * 256.0 + universe[idx + 1]) / 65535.0;
        else
            norm = universe[idx] / 255.0;
        double v;
        if (d.kind == ParamKind::Speed) v = speedFromNorm(norm);
        else if (isDiscrete(d.kind) && d.maxValue > 1)
            v = std::floor(norm * (d.maxValue - d.minValue + 1)) + d.minValue;
        else v = d.minValue + norm * (d.maxValue - d.minValue);
        setField(r.state, d.kind, clampd(v, d.minValue, d.maxValue));
    }
    r.ok = true;
    return r;
}

bool encodeDmx(const Personality& p, const LayerState& s, int baseAddress,
               std::vector<std::uint8_t>& universe) {
    if (!p.validate().empty() || !p.fitsAt(baseAddress)) return false;
    if (universe.size() < 512) universe.assign(512, 0);
    for (auto& d : p.params) {
        double v = clampd(getField(s, d.kind), d.minValue, d.maxValue);
        double norm;
        if (d.kind == ParamKind::Speed) norm = normFromSpeed(v);
        else if (isDiscrete(d.kind) && d.maxValue > 1)
            norm = (v - d.minValue + 0.5) / (d.maxValue - d.minValue + 1);
        else norm = (v - d.minValue) / (d.maxValue - d.minValue);
        int idx = baseAddress - 1 + d.channel - 1;
        if (d.bits == 16) {
            long raw = std::lround(clampd(norm, 0, 1) * 65535.0);
            universe[idx] = std::uint8_t(raw >> 8);
            universe[idx + 1] = std::uint8_t(raw & 0xff);
        } else {
            universe[idx] = std::uint8_t(std::lround(clampd(norm, 0, 1) * 255.0));
        }
    }
    return true;
}

LayerState smoothToward(const LayerState& cur, const LayerState& tgt,
                        double dtSec, double ratePerSec) {
    LayerState out = cur;
    double step = (dtSec > 0 && ratePerSec > 0) ? ratePerSec * dtSec : 0;
    for (auto& [kind, name] : kNames) {
        (void)name;
        double c = getField(cur, kind), t = getField(tgt, kind);
        if (isDiscrete(kind) || (step <= 0 && ratePerSec <= 0)) {
            if (isDiscrete(kind) || ratePerSec <= 0) setField(out, kind, t);
            continue;
        }
        // Step is in full-scale units; scale by a nominal range per kind.
        double range = (kind == ParamKind::Speed) ? 8.0
                     : (kind == ParamKind::Rotation) ? 360.0
                     : (kind == ParamKind::Strobe) ? 20.0
                     : (kind == ParamKind::Transition) ? 10.0
                     : (kind == ParamKind::ScaleX || kind == ParamKind::ScaleY) ? 4.0
                     : isBipolar(kind) ? 2.0 : 1.0;
        double maxDelta = step * range;
        setField(out, kind, c + clampd(t - c, -maxDelta, maxDelta));
    }
    return out;
}

std::vector<std::string> changedParams(const LayerState& a, const LayerState& b,
                                       double epsilon) {
    std::vector<std::string> out;
    for (auto& [kind, name] : kNames)
        if (std::abs(getField(a, kind) - getField(b, kind)) > epsilon)
            out.push_back(name);
    return out;
}

DmxController::DmxController(Personality p, int baseAddress)
    : p_(std::move(p)), base_(baseAddress) {}
void DmxController::setFadeRate(double r) { rate_ = r; }
void DmxController::reset() {
    state_ = LayerState{}; target_ = LayerState{};
    changed_.clear(); error_.clear(); haveTarget_ = false;
}
std::vector<DmxEvent> DmxController::tick(const std::vector<std::uint8_t>& universe,
                                          double dtSec) {
    std::vector<DmxEvent> events;
    auto dec = decodeDmx(p_, universe, base_);
    if (!dec.ok) {
        error_ = dec.errors.empty() ? "decode failed" : dec.errors.front();
        changed_.clear();
        return events;
    }
    error_.clear();
    LayerState prevTarget = target_;
    target_ = dec.state;
    if (haveTarget_) {
        auto edge = [&](ParamKind k, const char* ev) {
            if (getField(prevTarget, k) != getField(target_, k))
                events.push_back({ev, int(getField(target_, k))});
        };
        edge(ParamKind::ClipBank, "clip_bank");
        edge(ParamKind::ClipIndex, "clip_index");
        edge(ParamKind::PlayMode, "play_mode");
        edge(ParamKind::Effect, "effect");
        edge(ParamKind::Blackout, "blackout");
        edge(ParamKind::Freeze, "freeze");
    }
    haveTarget_ = true;
    LayerState before = state_;
    state_ = smoothToward(state_, target_, dtSec, rate_);
    changed_ = changedParams(before, state_);
    return events;
}

std::string serializePersonality(const Personality& p) {
    std::ostringstream os;
    os << "personality " << p.name << "\n";
    for (auto& d : p.params)
        os << "param " << toString(d.kind) << ' ' << d.channel << ' ' << d.bits
           << ' ' << d.minValue << ' ' << d.maxValue << ' ' << d.defaultValue << "\n";
    return os.str();
}
std::optional<Personality> parsePersonality(const std::string& text) {
    Personality p; bool haveName = false;
    std::istringstream is(text); std::string line;
    while (std::getline(is, line)) {
        std::istringstream ls(line); std::string tag;
        if (!(ls >> tag)) continue;
        if (tag == "personality") { if (!(ls >> p.name)) return std::nullopt; haveName = true; }
        else if (tag == "param") {
            std::string kind; ParamDef d;
            if (!(ls >> kind >> d.channel >> d.bits >> d.minValue >> d.maxValue
                  >> d.defaultValue)) return std::nullopt;
            auto k = paramKindFromString(kind);
            if (!k) return std::nullopt;
            d.kind = *k; d.name = kind; p.params.push_back(d);
        } else return std::nullopt;
    }
    if (!haveName || !p.validate().empty()) return std::nullopt;
    return p;
}

PersonalitySuggestion suggestPersonality(int layerCount, bool needsEffects,
                                         bool needsColour) {
    PersonalitySuggestion s;
    if (layerCount <= 0) {
        s.personality = compactPersonality(); s.confidence = 0.3;
        s.rationale = "no layers requested; compact personality as a placeholder";
    } else if (needsEffects || layerCount <= 8) {
        s.personality = needsEffects ? extendedPersonality() : standardPersonality();
        s.confidence = 0.85;
        s.rationale = needsEffects
            ? "effect params and 16-bit position/rotation need the extended footprint"
            : "standard footprint covers colour, speed and transitions per layer";
    } else {
        s.personality = compactPersonality(); s.confidence = 0.8;
        s.rationale = "many layers: compact footprint maximises layers per universe";
    }
    if (needsColour && s.personality.name == "compact" && layerCount <= 16) {
        s.personality = standardPersonality();
        s.rationale = "colour control requested, compact has no RGB; standard chosen";
        s.confidence = 0.75;
    }
    int fp = s.personality.footprint();
    s.layersPerUniverse = fp > 0 ? 512 / fp : 0;
    return s;
}

} // namespace lumen::media5
