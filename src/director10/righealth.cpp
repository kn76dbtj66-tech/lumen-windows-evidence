#include "lumen/director10/righealth.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace lumen::director10 {
namespace {
bool blackoutOf(const d2::Intent& in) {
    return std::isfinite(in.intensity) && in.intensity <= 0;
}
bool slugOk(const std::string& id) {
    if (id.empty() || id.size() > 32) return false;
    for (char c : id) {
        bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                  c == '_' || c == '-';
        if (!ok) return false;
    }
    return true;
}
} // namespace

bool ZoneHealth::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (!slugOk(zoneId)) return fail("righealth_zone_id");
    if (!d2::finite01(healthyFraction)) return fail("righealth_fraction");
    if (fixtures < 0 || fixtures > 100000) return fail("righealth_fixtures");
    if (failed < 0 || (fixtures > 0 && failed > fixtures))
        return fail("righealth_failed");
    return true;
}

bool RigHealthConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (!d2::finite01(degradedBelow) || degradedBelow <= 0)
        return fail("righealth_degraded_below");
    if (!d2::finite01(criticalBelow) || criticalBelow >= degradedBelow)
        return fail("righealth_critical_below");
    if (!d2::finite01(minFactor) || minFactor <= 0)
        return fail("righealth_min_factor");
    if (!d2::finite01(criticalAudienceCap))
        return fail("righealth_audience_cap");
    if (maxZones == 0 || maxZones > 4096) return fail("righealth_max_zones");
    return true;
}

bool RigHealth::setZones(std::vector<ZoneHealth> zones,
                         std::vector<std::string>* errors) {
    std::vector<std::string> errs;
    if (zones.size() > cfg_.maxZones) errs.push_back("righealth_too_many_zones");
    for (std::size_t i = 0; i < zones.size(); ++i) {
        std::string e;
        if (!zones[i].valid(&e)) errs.push_back(e);
        for (std::size_t j = i + 1; j < zones.size(); ++j)
            if (zones[i].zoneId == zones[j].zoneId)
                errs.push_back("righealth_duplicate_zone");
    }
    if (!errs.empty()) {
        if (errors) *errors = errs;
        return false;  // old table survives a rejected load
    }
    zones_ = std::move(zones);
    return true;
}

double RigHealth::overallHealthy() const {
    if (zones_.empty()) return 1.0;
    double weighted = 0, weights = 0, plain = 0;
    for (const auto& z : zones_) {
        plain += z.healthyFraction;
        if (z.fixtures > 0) {
            weighted += z.healthyFraction * z.fixtures;
            weights += z.fixtures;
        }
    }
    if (weights > 0) return d2::clamp01(weighted / weights);
    return d2::clamp01(plain / static_cast<double>(zones_.size()));
}

RigHealth::Guarded RigHealth::gate(const d2::Intent& granted,
                                   d3::Situation19 kind) const {
    Guarded out;
    out.intent = granted;
    RigHealthReport& rep = out.report;
    rep.known = known();
    rep.overallHealthy = overallHealthy();
    rep.critical = rep.known && rep.overallHealthy < cfg_.criticalBelow;
    for (const auto& z : zones_) {
        if (z.healthyFraction < 1.0) ++rep.degradedZones;
        auto it = granted.zoneWeights.find(z.zoneId);
        if (it != granted.zoneWeights.end() && std::isfinite(it->second))
            rep.lostWeight += d2::clamp01(it->second) *
                              (1.0 - z.healthyFraction);
    }
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("righealth:emergency_passthrough");
        rep.codes = out.codes;
        return out;
    }
    if (!rep.known) {
        out.codes.push_back("righealth:health_unknown");
        rep.codes = out.codes;
        return out;
    }
    if (rep.critical && std::isfinite(out.intent.strobeHz) &&
        out.intent.strobeHz > 0) {
        out.intent.strobeHz = 0;
        if (out.intent.movement == d2::Movement::StrobeBurst)
            out.intent.movement = d2::Movement::BeatPulse;
        out.codes.push_back("righealth:strobe_removed_critical");
    }
    if (blackoutOf(granted)) {
        out.codes.push_back("righealth:blackout_held");
        rep.codes = out.codes;
        return out;
    }
    const bool house = d3::isHouse19(kind);
    // Degraded zones are capped to their healthy share — except
    // house, which is never dimmed (shortfall reported instead).
    for (const auto& z : zones_) {
        if (z.healthyFraction >= 1.0) continue;
        auto it = out.intent.zoneWeights.find(z.zoneId);
        if (it == out.intent.zoneWeights.end() ||
            !std::isfinite(it->second))
            continue;
        if (z.zoneId == d2::kZoneHouse) {
            out.codes.push_back("righealth:house_shortfall_labelled");
            continue;
        }
        double ceiling = d2::clamp01(it->second) * z.healthyFraction;
        if (it->second > ceiling) {
            it->second = ceiling;
            out.codes.push_back("righealth:zone_capped_to_healthy_share");
        }
    }
    if (house) {
        out.codes.push_back("righealth:house_never_dimmed");
        rep.codes = out.codes;
        return out;
    }
    if (rep.overallHealthy < cfg_.degradedBelow) {
        double factor = std::clamp(rep.overallHealthy, cfg_.minFactor, 1.0);
        if (std::isfinite(out.intent.intensity) && factor < 1.0) {
            out.intent.intensity *= factor;
            out.codes.push_back(rep.critical
                                    ? "righealth:critical_derated"
                                    : "righealth:degraded_derated");
        }
        double moveCap = 0.3 + 0.7 * rep.overallHealthy;
        for (double* f : {&out.intent.movementSpeed,
                          &out.intent.movementAmplitude})
            if (std::isfinite(*f) && *f > moveCap) {
                *f = moveCap;
                out.codes.push_back("righealth:movement_capped");
            }
    }
    if (rep.critical) {
        auto aud = out.intent.zoneWeights.find(d2::kZoneAudience);
        if (aud != out.intent.zoneWeights.end() &&
            std::isfinite(aud->second) &&
            aud->second > cfg_.criticalAudienceCap) {
            aud->second = cfg_.criticalAudienceCap;
            out.codes.push_back("righealth:audience_capped_critical");
        }
    }
    if (rep.lostWeight > 1e-9) {
        // The lost light stays lost. Survivors are never raised.
        out.codes.push_back("righealth:unmet_demand_labelled");
        out.codes.push_back("righealth:no_compensation_raise");
    }
    if (out.codes.empty()) out.codes.push_back("righealth:rig_healthy");
    rep.codes = out.codes;
    return out;
}

std::string RigHealth::summary() const {
    std::ostringstream os;
    if (!known()) return "righealth unknown (no zone health reported)";
    os << "righealth overall " << std::fixed << std::setprecision(3)
       << overallHealthy() << " over " << zones_.size()
       << " zones (caller-reported, not polled)";
    return os.str();
}

std::string RigHealth::serialize() const {
    std::ostringstream os;
    os << "lumen-righealth10 1 " << zones_.size();
    for (const auto& z : zones_)
        os << ' ' << z.zoneId << ' ' << std::setprecision(17)
           << z.healthyFraction << ' ' << z.fixtures << ' ' << z.failed;
    return os.str();
}

std::optional<RigHealth> RigHealth::parse(const std::string& text,
                                          RigHealthConfig cfg,
                                          std::string* err) {
    auto fail = [&](const char* e) -> std::optional<RigHealth> {
        if (err) *err = e;
        return std::nullopt;
    };
    if (!cfg.valid(err)) return std::nullopt;
    std::istringstream is(text);
    std::string magic; int version = 0; std::size_t count = 0;
    if (!(is >> magic >> version >> count) ||
        magic != "lumen-righealth10" || version != 1)
        return fail("righealth_parse");
    if (count > cfg.maxZones) return fail("righealth_parse_range");
    std::vector<ZoneHealth> zones;
    for (std::size_t i = 0; i < count; ++i) {
        ZoneHealth z;
        if (!(is >> z.zoneId >> z.healthyFraction >> z.fixtures >> z.failed))
            return fail("righealth_parse");
        zones.push_back(z);
    }
    std::string extra;
    if (is >> extra) return fail("righealth_parse");
    RigHealth rh(cfg);
    std::vector<std::string> errs;
    if (!rh.setZones(std::move(zones), &errs))
        return fail(errs.empty() ? "righealth_parse" : errs.front().c_str());
    return rh;
}

} // namespace lumen::director10
