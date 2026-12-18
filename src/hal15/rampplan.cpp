// LUMEN hal15 cable-ramp planning -- see rampplan.hpp. Arithmetic only:
// no ramp is laid, no cable routed or energised, nothing driven here.
#include "lumen/hal15/rampplan.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

namespace lumen::hal15 {
namespace {

bool finite(double v) { return std::isfinite(v); }
bool positive(double v) { return finite(v) && v > 0.0; }

void addIssue(std::vector<hal2::Issue>& issues, hal2::Severity sev,
              const char* code, const std::string& message,
              const std::string& context = {}) {
    issues.push_back(hal2::Issue{sev, code, message, context});
}

std::string num(double v, const char* unit) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.1f %s", v, unit);
    return buf;
}

}  // namespace

double rampSlopePercent(double heightMm, double runMm) {
    if (!finite(heightMm) || heightMm < 0.0 || !positive(runMm)) return 0.0;
    return 100.0 * heightMm / runMm;
}

double rampAngleDeg(double heightMm, double runMm) {
    if (!finite(heightMm) || heightMm < 0.0 || !positive(runMm)) return 0.0;
    constexpr double kRadToDeg = 57.29577951308232;
    return std::atan(heightMm / runMm) * kRadToDeg;
}

double channelAreaMm2(double widthMm, double heightMm) {
    if (!positive(widthMm) || !positive(heightMm)) return 0.0;
    return widthMm * heightMm;
}

double cableAreaMm2(double diameterMm) {
    if (!positive(diameterMm)) return 0.0;
    constexpr double kPi = 3.141592653589793;
    const double r = diameterMm / 2.0;
    return kPi * r * r;
}

double channelFillFraction(const std::vector<double>& diametersMm,
                           double channelWidthMm, double channelHeightMm) {
    const double area = channelAreaMm2(channelWidthMm, channelHeightMm);
    if (area <= 0.0) return 0.0;
    double used = 0.0;
    for (double d : diametersMm) used += cableAreaMm2(d);
    return used / area;
}

int requiredRampSections(double crossingWidthM, double sectionLengthM) {
    if (!positive(crossingWidthM) || !positive(sectionLengthM)) return 0;
    return std::max(1, static_cast<int>(std::ceil(crossingWidthM / sectionLengthM - 1e-9)));
}

double wheelLoadKg(double axleKg, int wheelsPerAxle) {
    if (!positive(axleKg) || wheelsPerAxle <= 0) return 0.0;
    return axleKg / wheelsPerAxle;
}

double dynamicLoadKg(double staticKg, double dynamicFactor) {
    if (!positive(staticKg)) return 0.0;
    if (!finite(dynamicFactor)) return staticKg;
    return staticKg * std::clamp(dynamicFactor, 1.0, 3.0);
}

const char* rampVerdictName(RampVerdict v) {
    switch (v) {
        case RampVerdict::Ready: return "ready";
        case RampVerdict::Tight: return "tight";
        case RampVerdict::Overloaded: return "overloaded";
        case RampVerdict::Unsafe: return "unsafe";
    }
    return "unknown";
}

bool RampPlan::addCable(const RampCable& cable, std::string* error) {
    auto fail = [&](const char* msg) {
        if (error) *error = msg;
        return false;
    };
    if (!hal2::isValidId(cable.id)) return fail("invalid cable id");
    if (findCable(cable.id)) return fail("duplicate cable id");
    if (!finite(cable.diameterMm) || cable.diameterMm < 0.0)
        return fail("invalid diameter");
    if (cable.count <= 0) return fail("invalid cable count");
    if (cable.channel < -1) return fail("invalid channel");
    cables_.push_back(cable);
    return true;
}

bool RampPlan::removeCable(const std::string& id) {
    const auto it = std::remove_if(cables_.begin(), cables_.end(),
                                   [&](const RampCable& c) { return c.id == id; });
    if (it == cables_.end()) return false;
    cables_.erase(it, cables_.end());
    return true;
}

const RampCable* RampPlan::findCable(const std::string& id) const {
    for (const auto& c : cables_)
        if (c.id == id) return &c;
    return nullptr;
}

int RampPlan::totalCables() const {
    int total = 0;
    for (const auto& c : cables_) total += c.count;
    return total;
}

RampEvaluation RampPlan::evaluate() const {
    RampEvaluation ev;
    const RampSpec& r = ramp_;
    const CrossingSpec& x = crossing_;
    ev.slopePercent = rampSlopePercent(r.heightMm, r.runMm);
    ev.angleDeg = rampAngleDeg(r.heightMm, r.runMm);
    ev.totalCables = totalCables();
    ev.requiredSections = requiredRampSections(x.widthM, r.sectionLengthM);
    ev.coverageM = positive(r.sectionLengthM) && x.sectionsAvailable > 0
                       ? x.sectionsAvailable * r.sectionLengthM
                       : 0.0;
    ev.dynamicAxleKg = dynamicLoadKg(x.expectedAxleKg, x.dynamicFactor);
    ev.dynamicWheelKg = wheelLoadKg(ev.dynamicAxleKg, x.wheelsPerAxle);

    const bool channelKnown = r.channels > 0 && positive(r.channelWidthMm) &&
                              positive(r.channelHeightMm);
    std::map<int, std::vector<double>> byChannel;
    double largest = 0.0;

    for (const auto& c : cables_) {
        if (c.diameterMm > largest) {
            largest = c.diameterMm;
            ev.largestCableId = c.id;
        }
        if (!positive(c.diameterMm)) {
            addIssue(ev.issues, hal2::Severity::Error, "ramp.cable-size-unknown",
                     "cable diameter unknown; channel fit unverified", c.id);
            continue;
        }
        if (channelKnown &&
            (c.diameterMm > r.channelHeightMm || c.diameterMm > r.channelWidthMm))
            addIssue(ev.issues, hal2::Severity::Error, "ramp.cable-too-big",
                     "cable " + num(c.diameterMm, "mm") +
                         " does not fit a " + num(r.channelWidthMm, "mm") +
                         " x " + num(r.channelHeightMm, "mm") + " channel",
                     c.id);
        if (c.channel < 0) {
            addIssue(ev.issues, hal2::Severity::Warning, "ramp.cable-unassigned",
                     "cable not assigned to a channel; fill unverified", c.id);
        } else if (r.channels > 0 && c.channel >= r.channels) {
            addIssue(ev.issues, hal2::Severity::Error, "ramp.channel-missing",
                     "assigned to channel " + std::to_string(c.channel) +
                         " but the ramp has " + std::to_string(r.channels),
                     c.id);
        } else {
            for (int i = 0; i < c.count; ++i)
                byChannel[c.channel].push_back(c.diameterMm);
        }
        if (c.fragile && positive(x.expectedAxleKg))
            addIssue(ev.issues, hal2::Severity::Error,
                     "ramp.fragile-under-vehicles",
                     "fragile cable in a crossing with vehicle axles of " +
                         num(x.expectedAxleKg, "kg"),
                     c.id);
    }

    for (const auto& [channel, diameters] : byChannel) {
        const double fill =
            channelFillFraction(diameters, r.channelWidthMm, r.channelHeightMm);
        if (fill > ev.worstChannelFill) {
            ev.worstChannelFill = fill;
            ev.worstChannel = channel;
        }
        if (fill > 0.60)
            addIssue(ev.issues, hal2::Severity::Error, "ramp.channel-overfull",
                     "channel fill " + num(100.0 * fill, "%") +
                         " exceeds the 60% planning limit; lid will not seat",
                     "channel " + std::to_string(channel));
        else if (fill > 0.40)
            addIssue(ev.issues, hal2::Severity::Warning, "ramp.channel-tight",
                     "channel fill " + num(100.0 * fill, "%") +
                         " above the 40% planning heuristic",
                     "channel " + std::to_string(channel));
    }

    if (cables_.empty())
        addIssue(ev.issues, hal2::Severity::Warning, "ramp.empty",
                 "no cables in the ramp plan");
    if (!channelKnown && !cables_.empty())
        addIssue(ev.issues, hal2::Severity::Error, "ramp.spec-unknown",
                 "ramp channel count/size unknown; fill cannot be verified");
    if (!positive(x.widthM) || !positive(r.sectionLengthM)) {
        if (!cables_.empty())
            addIssue(ev.issues, hal2::Severity::Warning, "ramp.coverage-unknown",
                     "crossing width or section length unknown; coverage "
                     "unverified");
    } else if (x.sectionsAvailable < ev.requiredSections) {
        addIssue(ev.issues, hal2::Severity::Error, "ramp.sections-short",
                 std::to_string(x.sectionsAvailable) + " section(s) cover " +
                     num(ev.coverageM, "m") + " of a " + num(x.widthM, "m") +
                     " crossing; " + std::to_string(ev.requiredSections) +
                     " needed");
    }

    if (positive(x.expectedAxleKg)) {
        if (!positive(r.maxAxleKg))
            addIssue(ev.issues, hal2::Severity::Error, "ramp.axle-rating-unknown",
                     "vehicle axle " + num(ev.dynamicAxleKg, "kg") +
                         " (dynamic) on a ramp with unknown axle rating");
        else if (ev.dynamicAxleKg > r.maxAxleKg)
            addIssue(ev.issues, hal2::Severity::Error, "ramp.axle-overload",
                     "dynamic axle load " + num(ev.dynamicAxleKg, "kg") +
                         " exceeds ramp rating " + num(r.maxAxleKg, "kg"));
        else if (ev.dynamicAxleKg > 0.90 * r.maxAxleKg)
            addIssue(ev.issues, hal2::Severity::Warning, "ramp.axle-tight",
                     "dynamic axle load above 90% of the ramp rating");
        if (positive(r.maxWheelKg) && ev.dynamicWheelKg > r.maxWheelKg)
            addIssue(ev.issues, hal2::Severity::Error, "ramp.wheel-overload",
                     "dynamic wheel load " + num(ev.dynamicWheelKg, "kg") +
                         " exceeds ramp rating " + num(r.maxWheelKg, "kg"));
    }

    if (positive(r.heightMm) && positive(r.runMm)) {
        if (x.wheelchairRoute && ev.slopePercent > 100.0 / 12.0 + 1e-9)
            addIssue(ev.issues, hal2::Severity::Error, "ramp.slope-steep",
                     "slope " + num(ev.slopePercent, "%") +
                         " steeper than the 1:12 wheelchair heuristic");
        else if (x.pedestrianTraffic && ev.slopePercent > 20.0)
            addIssue(ev.issues, hal2::Severity::Warning, "ramp.slope-steep",
                     "slope " + num(ev.slopePercent, "%") +
                         " is a trip hazard for pedestrian traffic");
    } else if (!cables_.empty() && (x.pedestrianTraffic || x.wheelchairRoute)) {
        addIssue(ev.issues, hal2::Severity::Warning, "ramp.slope-unknown",
                 "ramp height/run unknown; slope unverified");
    }

    bool unsafe = false, overloaded = false, tight = false;
    for (const auto& i : ev.issues) {
        if (i.code == "ramp.axle-overload" || i.code == "ramp.wheel-overload" ||
            i.code == "ramp.fragile-under-vehicles" ||
            (i.code == "ramp.slope-steep" && i.severity == hal2::Severity::Error))
            unsafe = true;
        else if (i.severity == hal2::Severity::Error)
            overloaded = true;
        else if (i.severity == hal2::Severity::Warning)
            tight = true;
    }
    ev.verdict = unsafe ? RampVerdict::Unsafe
                 : overloaded ? RampVerdict::Overloaded
                 : tight ? RampVerdict::Tight
                         : RampVerdict::Ready;
    return ev;
}

RampPlan RampPlan::withFullSections() const {
    RampPlan copy = *this;
    copy.crossing_.sectionsAvailable =
        std::max(copy.crossing_.sectionsAvailable, evaluate().requiredSections);
    return copy;
}

RampPlan RampPlan::withExtraChannel() const {
    RampPlan copy = *this;
    copy.ramp_.channels += 1;
    return copy;
}

RampPlan RampPlan::withoutCable(const std::string& id) const {
    RampPlan copy = *this;
    copy.removeCable(id);
    return copy;
}

std::vector<hal2::Issue> RampPlan::validate() const { return evaluate().issues; }

std::string RampPlan::summary() const {
    const RampEvaluation ev = evaluate();
    char buf[512];
    std::snprintf(buf, sizeof(buf),
                  "ramp %s: %s, %d cable(s), worst channel fill %.0f%%, "
                  "slope %.1f%% (%.1f deg), sections %d/%d, dynamic axle "
                  "%.0f kg",
                  ramp_.id.empty() ? "(unnamed)" : ramp_.id.c_str(),
                  rampVerdictName(ev.verdict), ev.totalCables,
                  100.0 * ev.worstChannelFill, ev.slopePercent, ev.angleDeg,
                  crossing_.sectionsAvailable, ev.requiredSections,
                  ev.dynamicAxleKg);
    return buf;
}

std::string RampPlan::toCsv() const {
    std::string out = "cable,diameter_mm,count,channel,area_mm2,fragile\n";
    for (const auto& c : cables_) {
        char buf[320];
        std::snprintf(buf, sizeof(buf), "%s,%.1f,%d,%d,%.1f,%d\n", c.id.c_str(),
                      c.diameterMm, c.count, c.channel,
                      c.count * cableAreaMm2(c.diameterMm), c.fragile ? 1 : 0);
        out += buf;
    }
    return out;
}

}  // namespace lumen::hal15
