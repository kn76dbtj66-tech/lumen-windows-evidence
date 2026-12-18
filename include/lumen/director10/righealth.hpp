#pragma once
// Degraded-rig guard: fixtures fail mid-tour. The tempting wrong
// answer is to push the survivors harder to hold the picture —
// that heat-soaks what is left and hides the fault. RigHealth
// takes caller-reported per-zone healthy fractions (no fixture is
// polled; RDM/hardware remains BLOCKED) and only ever tightens:
// a degraded zone's weight is capped to its healthy share, the
// master intensity and movement are capped as overall health
// falls, a critically degraded rig loses strobe and audience
// weight, and the lost light is reported as unmet demand with an
// explicit no-compensation code. No health data is labelled
// unknown and tightens nothing. House weight is never dimmed
// even when the house zone is degraded — the shortfall is
// reported, egress light is not a guard's to remove.
#include "lumen/director10/thermal.hpp"
#include <optional>

namespace lumen::director10 {

struct ZoneHealth {
    std::string zoneId;          // slug: [a-z0-9_-], 1..32 chars
    double healthyFraction = 1.0;  // [0,1] of the zone still alive
    int fixtures = 0;            // >= 0, 0 = count not reported
    int failed = 0;              // 0..fixtures when fixtures > 0
    bool valid(std::string* err = nullptr) const;
};

struct RigHealthConfig {
    double degradedBelow = 0.90;  // overall health: caps begin
    double criticalBelow = 0.35;  // strobe/audience removed
    double minFactor = 0.40;      // master intensity cap floor
    double criticalAudienceCap = 0.10;
    std::size_t maxZones = 64;
    bool valid(std::string* err = nullptr) const;
};

struct RigHealthReport {
    bool known = false;           // any zone health reported
    double overallHealthy = 1.0;  // fixture-weighted when counts known
    double lostWeight = 0;        // sum w*(1-healthy) over intent zones
    int degradedZones = 0;
    bool critical = false;
    std::vector<std::string> codes;
};

class RigHealth {
public:
    explicit RigHealth(RigHealthConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : RigHealthConfig{}) {}
    const RigHealthConfig& config() const { return cfg_; }
    const std::vector<ZoneHealth>& zones() const { return zones_; }
    bool known() const { return !zones_.empty(); }
    // Replace the health table (validated as a whole: duplicate
    // ids, bad slugs/fractions/counts or too many zones reject
    // the load and the old table survives).
    bool setZones(std::vector<ZoneHealth> zones,
                  std::vector<std::string>* errors = nullptr);
    void clear() { zones_.clear(); }
    // Fixture-weighted healthy fraction when counts are reported,
    // plain mean otherwise; 1.0 when unknown.
    double overallHealthy() const;
    struct Guarded {
        d2::Intent intent;
        RigHealthReport report;
        std::vector<std::string> codes;
    };
    // Emergency exact (report still computed); house weight never
    // dimmed; blackout held exactly.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind) const;
    std::string summary() const;
    std::string serialize() const;
    static std::optional<RigHealth> parse(const std::string& text,
                                          RigHealthConfig cfg = {},
                                          std::string* err = nullptr);
private:
    RigHealthConfig cfg_;
    std::vector<ZoneHealth> zones_;
};

} // namespace lumen::director10
