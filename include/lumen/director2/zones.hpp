#pragma once
// Stage Adapter zones: named regions of the stage/venue with their own
// caps, so "center focus, audience never strobed, house at 30% for
// walk-in" is data, not code. Fixtures are assigned by explicit zone id
// or by position; unsupported capabilities degrade via declared fallbacks,
// never silently. Commands are virtual (visualizer / channel monitor).
#include "lumen/director2/intent.hpp"
#include <optional>

namespace lumen::director2 {

enum class ZoneKind { Front, Center, Side, Back, Overhead, Floor, Audience, House, Custom };
const char* toString(ZoneKind k);
bool isAudienceFacing(ZoneKind k);  // Audience/House: extra caps apply

struct ZoneDef {
    std::string id;                    // e.g. kZoneCenter, or custom slug
    ZoneKind kind = ZoneKind::Custom;
    // Stage coordinates: x [-1,1] stage-left..right (audience view),
    // y [0,1] downstage..upstage, z [0,1] floor..grid height.
    double xMin = -1, xMax = 1, yMin = 0, yMax = 1, zMin = 0, zMax = 1;
    int priority = 0;                  // higher wins where zones overlap
    double maxIntensity = 1.0;         // per-zone ceiling [0,1]
    bool allowStrobe = true;
    bool allowMovement = true;
    std::optional<double> lockedHue;   // e.g. house warm-white lock
    bool valid(std::string* err = nullptr) const;
    bool contains(double x, double y, double z) const;  // boundary inside
    double volume() const;
};

// The canonical 9-zone rig layout (front/center/left/right/back/
// overhead/floor/audience/house) with conservative audience/house caps:
// no strobe into the audience, house movement off.
std::vector<ZoneDef> defaultZones();

enum class FixtureKind { Wash, Spot, Beam, Strobe, LedBar, HouseLight, Practical };
const char* toString(FixtureKind k);

struct Fixture2 {
    std::string id;
    FixtureKind kind = FixtureKind::Wash;
    double x = 0, y = 0.5, z = 0.5;    // stage coords, as ZoneDef
    std::string zoneId;                // empty = assign by position
    bool hasColor = true;
    bool hasPanTilt = false;
    bool hasStrobe = false;
    double maxIntensity = 1.0;
    int symmetricPair = -1;            // index of mirror partner, or -1
    bool valid(std::string* err = nullptr) const;
};

struct FixtureCommand2 {
    std::string fixtureId;
    std::string zoneId;                // resolved zone ("" = unzoned)
    Rgb color;
    double intensity = 0;              // [0,1], all caps already applied
    std::optional<double> pan;         // [-1,1], absent if unsupported
    std::optional<double> tilt;        // [-1,1]
    double strobeHz = 0;
    std::vector<std::string> fallbacks;  // declared degradations applied
};

struct RigDiagnostics {
    std::vector<std::string> errors;    // invalid defs, duplicate ids...
    std::vector<std::string> warnings;  // empty zones, unzoned fixtures...
    std::map<std::string, int> fixturesPerZone;
    int unzoned = 0;
    bool ok() const { return errors.empty(); }
};
RigDiagnostics diagnoseRig(const std::vector<ZoneDef>& zones,
                           const std::vector<Fixture2>& fixtures);

// Resolve a fixture's zone: explicit id if it exists, else the
// highest-priority zone containing its position (ties: smaller volume,
// then id, for determinism). nullptr = unzoned (rendered dim, flagged).
const ZoneDef* resolveZone(const Fixture2& f, const std::vector<ZoneDef>& zones);

class StageAdapter2 {
public:
    explicit StageAdapter2(std::vector<ZoneDef> zones = defaultZones())
        : zones_(std::move(zones)) {}
    const std::vector<ZoneDef>& zones() const { return zones_; }
    // Add/replace a zone by id. Invalid defs are refused, rig unchanged.
    Result upsertZone(const ZoneDef& z);
    bool removeZone(const std::string& id);

    // Translate a *guarded* intent to per-fixture commands. Spatial
    // pattern + zone weights + per-zone/fixture caps + fallbacks.
    // beatPhase [0,1) drives chase/pulse/alternating phase.
    std::vector<FixtureCommand2> translate(
        const Intent& intent, const std::vector<Fixture2>& fixtures,
        double beatPhase = 0) const;

private:
    std::vector<ZoneDef> zones_;
};

} // namespace lumen::director2
