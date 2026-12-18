#include "lumen/director2/zones.hpp"
#include <algorithm>
#include <cmath>
#include <set>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace lumen::director2 {

const char* toString(ZoneKind k) {
    switch (k) {
        case ZoneKind::Front: return "front"; case ZoneKind::Center: return "center";
        case ZoneKind::Side: return "side"; case ZoneKind::Back: return "back";
        case ZoneKind::Overhead: return "overhead"; case ZoneKind::Floor: return "floor";
        case ZoneKind::Audience: return "audience"; case ZoneKind::House: return "house";
        case ZoneKind::Custom: return "custom";
    } return "custom";
}
bool isAudienceFacing(ZoneKind k) { return k == ZoneKind::Audience || k == ZoneKind::House; }
const char* toString(FixtureKind k) {
    switch (k) {
        case FixtureKind::Wash: return "wash"; case FixtureKind::Spot: return "spot";
        case FixtureKind::Beam: return "beam"; case FixtureKind::Strobe: return "strobe";
        case FixtureKind::LedBar: return "led_bar";
        case FixtureKind::HouseLight: return "house_light";
        case FixtureKind::Practical: return "practical";
    } return "wash";
}

bool ZoneDef::valid(std::string* err) const {
    auto bad = [&](const char* m) { if (err) *err = m; return false; };
    if (id.empty()) return bad("zone id empty");
    for (double v : {xMin, xMax, yMin, yMax, zMin, zMax})
        if (!std::isfinite(v)) return bad("zone bounds non-finite");
    if (xMin > xMax || yMin > yMax || zMin > zMax) return bad("zone bounds inverted");
    if (xMin < -1 || xMax > 1 || yMin < 0 || yMax > 1 || zMin < 0 || zMax > 1)
        return bad("zone bounds outside stage coords");
    if (!finite01(maxIntensity)) return bad("zone maxIntensity out of [0,1]");
    if (lockedHue && (!std::isfinite(*lockedHue) || *lockedHue < 0 || *lockedHue >= 1))
        return bad("lockedHue out of [0,1)");
    return true;
}
bool ZoneDef::contains(double x, double y, double z) const {
    return x >= xMin && x <= xMax && y >= yMin && y <= yMax && z >= zMin && z <= zMax;
}
double ZoneDef::volume() const {
    return std::max(0.0, xMax - xMin) * std::max(0.0, yMax - yMin) *
           std::max(0.0, zMax - zMin);
}

std::vector<ZoneDef> defaultZones() {
    auto z = [](const char* id, ZoneKind k, double x0, double x1, double y0, double y1,
                double z0, double z1, int prio) {
        ZoneDef d; d.id = id; d.kind = k; d.xMin = x0; d.xMax = x1;
        d.yMin = y0; d.yMax = y1; d.zMin = z0; d.zMax = z1; d.priority = prio;
        return d;
    };
    std::vector<ZoneDef> out = {
        z(kZoneFront, ZoneKind::Front, -1, 1, 0, 0.25, 0.3, 1, 30),
        z(kZoneCenter, ZoneKind::Center, -0.4, 0.4, 0.25, 0.75, 0, 1, 40),
        z(kZoneLeft, ZoneKind::Side, -1, -0.4, 0.25, 0.85, 0, 1, 20),
        z(kZoneRight, ZoneKind::Side, 0.4, 1, 0.25, 0.85, 0, 1, 20),
        z(kZoneBack, ZoneKind::Back, -1, 1, 0.75, 1, 0, 1, 25),
        z(kZoneOverhead, ZoneKind::Overhead, -1, 1, 0.25, 0.85, 0.8, 1, 35),
        z(kZoneFloor, ZoneKind::Floor, -1, 1, 0, 1, 0, 0.15, 15),
        // Audience/house live "in front of" the stage: downstage, low.
        // They are normally assigned explicitly; position fallback only
        // catches fixtures parked at the very front edge.
        z(kZoneAudience, ZoneKind::Audience, -1, 1, 0, 0.08, 0, 0.3, 50),
        z(kZoneHouse, ZoneKind::House, -1, 1, 0, 0.08, 0.7, 1, 50),
    };
    for (auto& d : out) {
        if (d.id == kZoneAudience) { d.maxIntensity = 0.6; d.allowStrobe = false; }
        if (d.id == kZoneHouse) {
            d.maxIntensity = 1.0; d.allowStrobe = false; d.allowMovement = false;
            d.lockedHue = 0.09;  // warm white
        }
        if (d.id == kZoneFront) d.allowStrobe = false;  // faces: no strobe
    }
    return out;
}

bool Fixture2::valid(std::string* err) const {
    auto bad = [&](const char* m) { if (err) *err = m; return false; };
    if (id.empty()) return bad("fixture id empty");
    if (!std::isfinite(x) || x < -1 || x > 1) return bad("fixture x out of [-1,1]");
    if (!finite01(y) || !finite01(z)) return bad("fixture y/z out of [0,1]");
    if (!finite01(maxIntensity)) return bad("fixture maxIntensity out of [0,1]");
    if (symmetricPair < -1) return bad("symmetricPair < -1");
    return true;
}

const ZoneDef* resolveZone(const Fixture2& f, const std::vector<ZoneDef>& zones) {
    if (!f.zoneId.empty())
        for (auto& z : zones) if (z.id == f.zoneId) return &z;
    const ZoneDef* best = nullptr;
    for (auto& z : zones) {
        if (!z.contains(f.x, f.y, f.z)) continue;
        if (!best || z.priority > best->priority ||
            (z.priority == best->priority &&
             (z.volume() < best->volume() ||
              (z.volume() == best->volume() && z.id < best->id))))
            best = &z;
    }
    return best;
}

RigDiagnostics diagnoseRig(const std::vector<ZoneDef>& zones,
                           const std::vector<Fixture2>& fixtures) {
    RigDiagnostics d;
    std::set<std::string> zoneIds, fixtureIds;
    for (auto& z : zones) {
        std::string err;
        if (!z.valid(&err)) d.errors.push_back("zone " + z.id + ": " + err);
        if (!zoneIds.insert(z.id).second) d.errors.push_back("duplicate zone id: " + z.id);
        d.fixturesPerZone[z.id] = 0;
    }
    for (std::size_t i = 0; i < fixtures.size(); ++i) {
        const auto& f = fixtures[i];
        std::string err;
        if (!f.valid(&err)) d.errors.push_back("fixture " + f.id + ": " + err);
        if (!fixtureIds.insert(f.id).second)
            d.errors.push_back("duplicate fixture id: " + f.id);
        if (f.symmetricPair >= static_cast<int>(fixtures.size()))
            d.errors.push_back("fixture " + f.id + ": symmetricPair out of range");
        else if (f.symmetricPair >= 0 &&
                 fixtures[f.symmetricPair].symmetricPair != static_cast<int>(i))
            d.warnings.push_back("fixture " + f.id + ": symmetric pair not mutual");
        if (!f.zoneId.empty() && !zoneIds.count(f.zoneId))
            d.warnings.push_back("fixture " + f.id + ": unknown zone '" + f.zoneId +
                                 "' (position fallback)");
        const ZoneDef* z = resolveZone(f, zones);
        if (z) d.fixturesPerZone[z->id]++;
        else { d.unzoned++; d.warnings.push_back("fixture " + f.id + ": unzoned"); }
        if (f.kind == FixtureKind::Strobe && !f.hasStrobe)
            d.warnings.push_back("fixture " + f.id + ": strobe kind without hasStrobe");
        if (f.kind == FixtureKind::HouseLight && z && z->kind != ZoneKind::House)
            d.warnings.push_back("fixture " + f.id + ": house light outside house zone");
    }
    for (auto& [id, n] : d.fixturesPerZone)
        if (n == 0) d.warnings.push_back("zone " + id + ": no fixtures");
    return d;
}

Result StageAdapter2::upsertZone(const ZoneDef& z) {
    std::string err;
    if (!z.valid(&err)) return Result::fail(err);
    for (auto& e : zones_) if (e.id == z.id) { e = z; return Result::success(); }
    zones_.push_back(z);
    return Result::success();
}
bool StageAdapter2::removeZone(const std::string& id) {
    auto it = std::remove_if(zones_.begin(), zones_.end(),
                             [&](const ZoneDef& z) { return z.id == id; });
    if (it == zones_.end()) return false;
    zones_.erase(it, zones_.end());
    return true;
}

// Spatial-pattern multiplier for one fixture at this beat phase.
static double spatialFactor(const Intent& in, const Fixture2& f,
                            const ZoneDef* zone, double beatPhase, std::size_t idx) {
    const double phase = clamp01(beatPhase);
    switch (in.spatial) {
        case Spatial::FullStage: case Spatial::Zones: case Spatial::AudienceWash:
            return 1.0;
        case Spatial::CenterFocus: {
            const double d = std::abs(clampd(f.x, -1, 1));
            return clamp01(1.0 - 0.65 * d);
        }
        case Spatial::Symmetric:
            return clamp01(0.55 + 0.45 * std::abs(clampd(f.x, -1, 1)));
        case Spatial::Alternating: {
            // Left/right (or even/odd index) trade on the beat.
            const bool sideA = zone && (zone->id == kZoneLeft)
                                   ? true
                                   : zone && zone->id == kZoneRight ? false
                                                                    : (idx % 2 == 0);
            const double wave = 0.5 + 0.5 * std::cos(2 * M_PI * phase);
            return clamp01(0.25 + 0.75 * (sideA ? wave : 1.0 - wave));
        }
    }
    return 1.0;
}

std::vector<FixtureCommand2> StageAdapter2::translate(
    const Intent& intent, const std::vector<Fixture2>& fixtures,
    double beatPhase) const {
    Intent in = intent;
    in.normalize();
    std::vector<FixtureCommand2> out;
    out.reserve(fixtures.size());
    for (std::size_t i = 0; i < fixtures.size(); ++i) {
        const Fixture2& f = fixtures[i];
        FixtureCommand2 cmd;
        cmd.fixtureId = f.id;
        const ZoneDef* zone = resolveZone(f, zones_);
        cmd.zoneId = zone ? zone->id : "";
        if (!zone) cmd.fallbacks.push_back("unzoned_dim");
        if (!f.zoneId.empty() && (!zone || zone->id != f.zoneId))
            cmd.fallbacks.push_back("zone_position_fallback");

        double level = in.intensity *
                       (zone ? in.zoneWeight(zone->id, 0.7) : 0.25) *
                       spatialFactor(in, f, zone, beatPhase, i);
        // Contrast: darken the spatial losers further, keep winners.
        level *= (1.0 - 0.4 * in.contrast *
                            (1.0 - spatialFactor(in, f, zone, beatPhase, i)));
        if (in.movement == Movement::BeatPulse)
            level *= 0.75 + 0.25 * std::cos(2 * M_PI * clamp01(beatPhase));
        level = clamp01(level);
        if (zone && level > zone->maxIntensity) {
            level = zone->maxIntensity;
            cmd.fallbacks.push_back("zone_intensity_cap");
        }
        if (level > clamp01(f.maxIntensity)) {
            level = clamp01(f.maxIntensity);
            cmd.fallbacks.push_back("fixture_intensity_cap");
        }
        cmd.intensity = level;

        // Colour: palette by position (left..right) or alternating index;
        // zone hue lock and colourless fixtures degrade declaredly.
        std::size_t palIdx = i;
        if (in.spatial == Spatial::Symmetric && f.symmetricPair >= 0)
            palIdx = std::min(i, static_cast<std::size_t>(f.symmetricPair));
        if (zone && zone->lockedHue) {
            cmd.color = hsvToRgb(*zone->lockedHue, std::min(in.saturation, 0.25), 1.0);
            cmd.fallbacks.push_back("zone_hue_lock");
        } else if (!f.hasColor) {
            cmd.color = {1, 1, 1};
            cmd.fallbacks.push_back("no_color_white");
        } else {
            cmd.color = in.paletteColor(palIdx, 1.0);
        }

        // Movement: pan sweep / chase, mirrored for symmetric pairs.
        const bool wantMove = in.movement != Movement::Static &&
                              in.movementAmplitude > 0.03;
        if (wantMove) {
            if (zone && !zone->allowMovement) {
                cmd.fallbacks.push_back("zone_movement_off");
            } else if (!f.hasPanTilt) {
                cmd.fallbacks.push_back("no_pan_tilt_static");
            } else {
                const double t = clamp01(beatPhase);
                double pan = std::sin(2 * M_PI * (t + 0.25 * clampd(f.x, -1, 1))) *
                             in.movementAmplitude;
                if (in.spatial == Spatial::Symmetric && f.x > 0) pan = -pan;
                cmd.pan = clampd(pan, -1, 1);
                cmd.tilt = clampd(std::cos(2 * M_PI * t) * in.movementAmplitude * 0.6,
                                  -1, 1);
            }
        }
        // Strobe: only capable fixtures in strobe-allowed zones.
        if (in.strobeHz > 0) {
            if (zone && !zone->allowStrobe) {
                cmd.fallbacks.push_back("zone_strobe_off");
            } else if (!f.hasStrobe) {
                cmd.fallbacks.push_back("no_strobe_capability");
                // Declared substitute: pulse intensity instead of flashing.
                cmd.intensity = clamp01(cmd.intensity *
                    (0.7 + 0.3 * std::cos(2 * M_PI * clamp01(beatPhase))));
            } else {
                cmd.strobeHz = in.strobeHz;
            }
        }
        std::sort(cmd.fallbacks.begin(), cmd.fallbacks.end());
        cmd.fallbacks.erase(std::unique(cmd.fallbacks.begin(), cmd.fallbacks.end()),
                            cmd.fallbacks.end());
        out.push_back(std::move(cmd));
    }
    return out;
}

} // namespace lumen::director2
