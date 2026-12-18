#include "lumen/fstudio/studio.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace lumen::fstudio {
using modules::clamp01;
using modules::clampd;
using modules::lerp;

double easeIn(double t) { t = clamp01(t); return t * t; }
double easeOut(double t) { t = clamp01(t); return 1 - (1 - t) * (1 - t); }
double easeInOut(double t) { t = clamp01(t); return t * t * (3 - 2 * t); }

// ---------- tracks ----------
void Track::setKey(double timeSec, double value, Interp interp) {
    for (auto& k : keys)
        if (std::abs(k.timeSec - timeSec) < 1e-9) { k.value = value; k.interp = interp; return; }
    keys.push_back({timeSec, value, interp});
    std::sort(keys.begin(), keys.end(),
              [](const Keyframe& a, const Keyframe& b) { return a.timeSec < b.timeSec; });
}
bool Track::removeKey(double timeSec) {
    auto it = std::remove_if(keys.begin(), keys.end(),
                             [&](const Keyframe& k) { return std::abs(k.timeSec - timeSec) < 1e-9; });
    if (it == keys.end()) return false;
    keys.erase(it, keys.end());
    return true;
}
bool Track::moveKey(double fromSec, double toSec) {
    for (auto& k : keys) if (std::abs(k.timeSec - fromSec) < 1e-9) {
        double v = k.value; Interp in = k.interp;
        removeKey(fromSec);
        setKey(toSec, v, in);
        return true;
    }
    return false;
}
double Track::evaluate(double timeSec, double fallback) const {
    if (keys.empty()) return fallback;
    if (timeSec <= keys.front().timeSec) return keys.front().value;
    if (timeSec >= keys.back().timeSec) return keys.back().value;
    for (std::size_t i = 1; i < keys.size(); ++i) {
        if (timeSec > keys[i].timeSec) continue;
        const auto& a = keys[i - 1];
        const auto& b = keys[i];
        double span = b.timeSec - a.timeSec;
        double u = span > 0 ? (timeSec - a.timeSec) / span : 0;
        switch (b.interp) {
            case Interp::Linear: return lerp(a.value, b.value, u);
            case Interp::Smoothstep: return lerp(a.value, b.value, easeInOut(u));
            case Interp::Hermite: {
                // Catmull-Rom style tangents from neighbours
                double vPrev = i >= 2 ? keys[i - 2].value : a.value;
                double vNext = i + 1 < keys.size() ? keys[i + 1].value : b.value;
                double m0 = (b.value - vPrev) / 2, m1 = (vNext - a.value) / 2;
                double u2 = u * u, u3 = u2 * u;
                return (2 * u3 - 3 * u2 + 1) * a.value + (u3 - 2 * u2 + u) * m0 +
                       (-2 * u3 + 3 * u2) * b.value + (u3 - u2) * m1;
            }
        }
    }
    return keys.back().value;
}

// ---------- clips ----------
Track& AnimClip::track(const std::string& channel) {
    for (auto& t : tracks) if (t.channel == channel) return t;
    tracks.push_back(Track{channel, {}});
    return tracks.back();
}
double AnimClip::wrapTime(double timeSec) const {
    if (durationSec <= 0) return 0;
    switch (loop) {
        case LoopMode::Once: return clampd(timeSec, 0, durationSec);
        case LoopMode::Loop: {
            double t = std::fmod(timeSec, durationSec);
            return t < 0 ? t + durationSec : t;
        }
        case LoopMode::PingPong: {
            double period = durationSec * 2;
            double t = std::fmod(timeSec, period);
            if (t < 0) t += period;
            return t <= durationSec ? t : period - t;
        }
    }
    return 0;
}
double AnimClip::evaluate(const std::string& channel, double timeSec, double fallback) const {
    for (auto& t : tracks)
        if (t.channel == channel) return t.evaluate(wrapTime(timeSec), fallback);
    return fallback;
}
std::vector<std::string> AnimClip::validate() const {
    std::vector<std::string> e;
    if (durationSec <= 0) e.push_back("clip duration <= 0");
    std::set<std::string> seen;
    for (auto& t : tracks) {
        if (!seen.insert(t.channel).second) e.push_back("duplicate track: " + t.channel);
        if (t.keys.empty()) e.push_back("empty track: " + t.channel);
        for (auto& k : t.keys)
            if (k.timeSec < 0 || k.timeSec > durationSec)
                e.push_back("key outside clip in track " + t.channel);
    }
    return e;
}
std::vector<double> AnimClip::bake(const std::string& channel, int samples) const {
    std::vector<double> out;
    samples = std::clamp(samples, 2, 100000);
    out.reserve(samples);
    for (int i = 0; i < samples; ++i)
        out.push_back(evaluate(channel, durationSec * i / (samples - 1)));
    return out;
}
AnimClip blendClips(const AnimClip& a, const AnimClip& b, double weightB, int samplesPerTrack) {
    AnimClip out;
    out.name = a.name + "+" + b.name;
    out.durationSec = std::max(a.durationSec, b.durationSec);
    out.loop = a.loop;
    std::set<std::string> channels;
    for (auto& t : a.tracks) channels.insert(t.channel);
    for (auto& t : b.tracks) channels.insert(t.channel);
    double w = clamp01(weightB);
    for (auto& ch : channels) {
        Track& tr = out.track(ch);
        for (int i = 0; i < samplesPerTrack; ++i) {
            double t = out.durationSec * i / std::max(1, samplesPerTrack - 1);
            // sample each clip on its own wrapped clock, scaled to out duration
            double va = a.evaluate(ch, t / out.durationSec * a.durationSec);
            double vb = b.evaluate(ch, t / out.durationSec * b.durationSec);
            tr.setKey(t, lerp(va, vb, w), Interp::Linear);
        }
    }
    return out;
}
PoseResult applyPose(const FixtureDefinition& d, const AnimClip& clip, double timeSec) {
    PoseResult r;
    r.def = d;
    auto has = [&](const std::string& ch) {
        for (auto& t : clip.tracks) if (t.channel == ch) return true;
        return false;
    };
    // normalized channels 0..1 (pan/tilt centred 0.5)
    if (has("pan")) {
        double v = clamp01(clip.evaluate("pan", timeSec, 0.5));
        double deg = (v - 0.5) * d.panRangeDeg;
        for (auto& p : r.def.parts)
            if (p.role == PartRole::Yoke) p.transform.rotationDeg.y = deg;
        r.channels.push_back({"pan", v});
    }
    if (has("tilt")) {
        double v = clamp01(clip.evaluate("tilt", timeSec, 0.5));
        double deg = (v - 0.5) * d.tiltRangeDeg;
        for (auto& p : r.def.parts)
            if (p.role == PartRole::Head) p.transform.rotationDeg.x = deg;
        r.channels.push_back({"tilt", v});
    }
    if (has("zoom")) {
        double v = clamp01(clip.evaluate("zoom", timeSec, 0));
        double beam = zoomBeamAngleDeg(d, v);
        for (auto& e : r.def.emitters) {
            double ratio = e.beamAngleDeg > 0 ? e.fieldAngleDeg / e.beamAngleDeg : 1.5;
            e.beamAngleDeg = beam;
            e.fieldAngleDeg = std::min(180.0, beam * ratio);
        }
        r.channels.push_back({"zoom", v});
    }
    for (const char* ch : {"dimmer", "focus", "red", "green", "blue", "white", "strobe", "frost"})
        if (has(ch)) r.channels.push_back({ch, clamp01(clip.evaluate(ch, timeSec, 0))});
    return r;
}
AnimClip makeAnimClip(const std::string& name) {
    AnimClip c;
    c.name = name;
    c.durationSec = 4;
    c.loop = LoopMode::Loop;
    if (name == "pan-sweep") {
        c.track("pan").setKey(0, 0.15); c.track("pan").setKey(2, 0.85); c.track("pan").setKey(4, 0.15);
        c.track("dimmer").setKey(0, 1);
        c.track("tilt").setKey(0, 0.5);
    } else if (name == "tilt-nod") {
        for (int i = 0; i <= 4; ++i) c.track("tilt").setKey(i, i % 2 ? 0.7 : 0.3);
        c.track("dimmer").setKey(0, 1);
    } else if (name == "dimmer-pulse") {
        for (int i = 0; i <= 4; ++i) c.track("dimmer").setKey(i, i % 2 ? 1 : 0);
    } else if (name == "zoom-breath") {
        c.track("zoom").setKey(0, 0); c.track("zoom").setKey(2, 1); c.track("zoom").setKey(4, 0);
        c.track("frost").setKey(0, 0); c.track("frost").setKey(2, 0.4); c.track("frost").setKey(4, 0);
        c.track("dimmer").setKey(0, 1);
    } else if (name == "orbit-show") {
        c.durationSec = 8;
        c.track("pan").setKey(0, 0.1, Interp::Hermite);
        c.track("pan").setKey(2, 0.5, Interp::Hermite);
        c.track("pan").setKey(4, 0.9, Interp::Hermite);
        c.track("pan").setKey(6, 0.5, Interp::Hermite);
        c.track("pan").setKey(8, 0.1, Interp::Hermite);
        c.track("tilt").setKey(0, 0.35); c.track("tilt").setKey(4, 0.65); c.track("tilt").setKey(8, 0.35);
        c.track("zoom").setKey(0, 0.2); c.track("zoom").setKey(4, 0.8); c.track("zoom").setKey(8, 0.2);
        c.track("dimmer").setKey(0, 1);
    }
    return c;
}

} // namespace lumen::fstudio
