#include "lumen/director7/scenario.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace lumen::director7 {
namespace {
// xorshift64* — tiny, deterministic, no <random> implementation drift.
struct Rng {
    std::uint64_t s;
    explicit Rng(std::uint64_t seed) : s(seed ? seed : 0x9E3779B97F4A7C15ull) {}
    std::uint64_t next() {
        s ^= s >> 12; s ^= s << 25; s ^= s >> 27;
        return s * 0x2545F4914F6CDD1Dull;
    }
    double unit() {  // [0,1)
        return static_cast<double>(next() >> 11) /
               static_cast<double>(1ull << 53);
    }
    int pick(int n) { return static_cast<int>(next() % static_cast<std::uint64_t>(n)); }
};
} // namespace

bool ScenarioConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (ticks < 1 || ticks > 10000) return fail("scenario_ticks");
    if (tickMs <= 0 || tickMs > 60000) return fail("scenario_tick_ms");
    return true;
}

std::vector<ScenarioTick> generateScenario(const ScenarioConfig& cfg) {
    if (!cfg.valid()) return {};
    Rng rng(cfg.seed);
    std::vector<ScenarioTick> out;
    out.reserve(static_cast<std::size_t>(cfg.ticks));
    static const d2::Section kSections[] = {
        d2::Section::Intro, d2::Section::Verse, d2::Section::Build,
        d2::Section::Chorus, d2::Section::Drop, d2::Section::Breakdown,
        d2::Section::Bridge, d2::Section::Chorus, d2::Section::Outro};
    int sectionIdx = 0;
    double energy = 0.3;
    const int emergencyTick = cfg.includeEmergency && cfg.ticks >= 8
                                  ? cfg.ticks / 2 : -1;
    for (int i = 0; i < cfg.ticks; ++i) {
        ScenarioTick t;
        t.nowMs = static_cast<std::int64_t>(i) * cfg.tickMs;
        d2::Situation& s = t.situation;
        s.atMs = t.nowMs;
        s.venue = d2::VenueKind::Concert;
        s.hazeAvailable = true;
        s.performerOnStage = true;
        s.bpm = 90 + rng.pick(51);            // 90..140
        s.beatPhase = rng.unit();
        s.barPhase = rng.unit();
        s.sectionConfidence = 0.6 + 0.39 * rng.unit();
        s.crowdEnergy = rng.unit();
        s.ambientLight = 0.05 * rng.unit();
        const double frac = cfg.ticks == 1
                                ? 0.5
                                : static_cast<double>(i) / (cfg.ticks - 1);
        if (i == emergencyTick) {
            s.phase = d2::ShowPhase::Performance;
            s.section = d2::Section::Chorus;
            s.energy = 0.8; s.silence = false; s.emergency = true;
        } else if (frac < 0.08) {
            s.phase = i == 0 ? d2::ShowPhase::PreShow
                             : d2::ShowPhase::WalkIn;
            s.section = d2::Section::Unknown;
            s.energy = 0.1; s.silence = true; s.performerOnStage = false;
        } else if (frac > 0.94) {
            s.phase = d2::ShowPhase::PostShow;
            s.section = d2::Section::Unknown;
            s.energy = 0.1; s.silence = true; s.performerOnStage = false;
        } else if (frac > 0.55 && frac < 0.62 && cfg.ticks >= 32) {
            s.phase = d2::ShowPhase::Intermission;
            s.section = d2::Section::Unknown;
            s.energy = 0.15; s.silence = true;
        } else {
            s.phase = frac > 0.88 ? d2::ShowPhase::Encore
                                  : d2::ShowPhase::Performance;
            // Section random walk: mostly advance, sometimes hold.
            if (rng.unit() < 0.45)
                sectionIdx = std::min(sectionIdx + 1, 8);
            if (sectionIdx >= 8 && rng.unit() < 0.5) sectionIdx = 1;
            s.section = kSections[sectionIdx];
            const double target =
                (s.section == d2::Section::Drop ||
                 s.section == d2::Section::Chorus) ? 0.9
                : (s.section == d2::Section::Build) ? 0.7
                : (s.section == d2::Section::Breakdown ||
                   s.section == d2::Section::Bridge) ? 0.4 : 0.55;
            energy += (target - energy) * 0.5 +
                      (rng.unit() - 0.5) * 0.1;
            s.energy = d2::clamp01(energy);
            s.tension = d2::clamp01(s.energy * rng.unit());
            s.silence = false;
            const double roll = rng.unit();
            if (roll < 0.06) {          // speech interlude
                s.speech = true; s.energy *= 0.3;
                t.signals.speechConfidence = 0.9;
            } else if (roll < 0.12) {   // applause between songs
                s.section = d2::Section::Outro;
                s.silence = true; s.energy = 0.1;
                t.signals.applauseLevel = 0.7 + 0.3 * rng.unit();
            } else if (roll < 0.16) {   // solo moment
                t.signals.soloActive = true;
                t.signals.soloConfidence = 0.8 + 0.2 * rng.unit();
            }
        }
        out.push_back(t);
    }
    return out;
}

TraceReport auditTrace(const std::vector<TraceEntry>& trace,
                       double maxStrobeSec) {
    TraceReport rep;
    rep.ticks = static_cast<int>(trace.size());
    auto violate = [&](const char* code) {
        ++rep.violations;
        ++rep.violationCounts[code];
    };
    double intensitySum = 0, distanceSum = 0;
    int grantedCount = 0;
    double lastDt = 0;
    for (std::size_t i = 0; i < trace.size(); ++i) {
        const TraceEntry& e = trace[i];
        const d2::Intent& b = e.base;
        const d2::Intent& f = e.finalIntent;
        if (!f.valid()) violate("trace:final_invalid");
        if (i > 0 && e.nowMs < trace[i - 1].nowMs)
            violate("trace:non_monotonic_time");
        const bool emergency = e.kind == d3::Situation19::Emergency;
        const bool house = d3::isHouse19(e.kind);
        if (emergency && f.intensity < b.intensity - 1e-9)
            violate("trace:emergency_dimmed");
        if (house && f.intensity < b.intensity - 1e-9)
            violate("trace:house_dimmed");
        if (!emergency) {
            if (f.intensity > b.intensity + 1e-9)
                violate("trace:intensity_raised");
            if (f.strobeHz > b.strobeHz + 1e-9)
                violate("trace:strobe_raised");
            if (f.movementSpeed > b.movementSpeed + 1e-9 ||
                f.movementAmplitude > b.movementAmplitude + 1e-9)
                violate("trace:movement_raised");
            if (f.zoneWeight(d2::kZoneAudience, 0) >
                    b.zoneWeight(d2::kZoneAudience, 0) + 1e-9 ||
                f.zoneWeight(d2::kZoneHouse, 0) >
                    b.zoneWeight(d2::kZoneHouse, 0) + 1e-9)
                violate("trace:zone_raised");
        }
        if (f.strobeHz > 0 && (house || d3::isCalm19(e.kind)))
            violate("trace:strobe_in_calm_or_house");
        if (f.strobeHz > 0 && f.saturation > 0.8 && !f.paletteHues.empty() &&
            d2::hueDistance(f.paletteHues[0], 0.0) < 0.03)
            violate("trace:saturated_red_strobe");
        double dt = lastDt;
        if (i + 1 < trace.size()) {
            dt = static_cast<double>(trace[i + 1].nowMs - e.nowMs) / 1000.0;
            dt = d2::clampd(dt, 0, 10);
            lastDt = dt;
        }
        if (e.granted) {
            ++grantedCount;
            intensitySum += f.intensity;
            rep.peakIntensity = std::max(rep.peakIntensity, f.intensity);
            distanceSum += d2::intentDistance(b, f);
            if (f.strobeHz > 0) rep.strobeSec += dt;
        }
    }
    if (grantedCount > 0) {
        rep.meanIntensity = intensitySum / grantedCount;
        rep.meanDistanceFromBase = distanceSum / grantedCount;
    }
    if (maxStrobeSec >= 0 && rep.strobeSec > maxStrobeSec + 1e-9)
        violate("trace:strobe_budget_exceeded");
    return rep;
}

std::string TraceReport::summary() const {
    std::ostringstream os;
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "trace ticks %d violations %d mean %.3f peak %.3f "
                  "strobe %.2fs distance %.3f",
                  ticks, violations, meanIntensity, peakIntensity,
                  strobeSec, meanDistanceFromBase);
    os << buf;
    for (const auto& [code, n] : violationCounts)
        os << "\n" << code << " x" << n;
    return os.str();
}

} // namespace lumen::director7
