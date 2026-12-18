// LUMEN hal16 UPS planning -- see upsplan.hpp. Arithmetic only:
// no UPS is switched and no load is shed here.
#include "lumen/hal16/upsplan.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::hal16 {
namespace {

bool finite(double v) { return std::isfinite(v); }
bool positive(double v) { return finite(v) && v > 0.0; }
bool fraction(double v) { return finite(v) && v > 0.0 && v <= 1.0; }

void addIssue(std::vector<hal2::Issue>& issues, hal2::Severity sev,
              const char* code, const std::string& message,
              const std::string& context = {}) {
    issues.push_back(hal2::Issue{sev, code, message, context});
}

std::string num(double v, const char* unit) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.0f %s", v, unit);
    return buf;
}

}  // namespace

double upsLoadFraction(double loadW, double ratedW) {
    if (!finite(loadW) || loadW < 0.0 || !positive(ratedW)) return 0.0;
    return loadW / ratedW;
}

double apparentPowerVA(double loadW, double powerFactor) {
    if (!finite(loadW) || loadW < 0.0 || !fraction(powerFactor)) return 0.0;
    return loadW / powerFactor;
}

double upsRuntimeMin(double batteryWh, double loadW, double efficiency,
                     double usableFraction) {
    if (!positive(batteryWh) || !positive(loadW) || !fraction(efficiency) ||
        !fraction(usableFraction))
        return 0.0;
    return batteryWh * efficiency * usableFraction / loadW * 60.0;
}

double requiredBatteryWh(double loadW, double minutes, double efficiency,
                         double usableFraction) {
    if (!positive(loadW) || !positive(minutes) || !fraction(efficiency) ||
        !fraction(usableFraction))
        return 0.0;
    return loadW * (minutes / 60.0) / (efficiency * usableFraction);
}

double upsRechargeTimeH(double batteryWh, double chargerW, double efficiency) {
    if (!positive(batteryWh) || !positive(chargerW) || !fraction(efficiency))
        return 0.0;
    return batteryWh / (chargerW * efficiency);
}

const char* upsVerdictName(UpsVerdict v) {
    switch (v) {
        case UpsVerdict::Ready: return "ready";
        case UpsVerdict::Tight: return "tight";
        case UpsVerdict::Short: return "short";
        case UpsVerdict::Critical: return "critical";
    }
    return "unknown";
}

bool UpsPlan::addLoad(const UpsLoad& load, std::string* error) {
    auto fail = [&](const char* msg) {
        if (error) *error = msg;
        return false;
    };
    if (!hal2::isValidId(load.id)) return fail("invalid load id");
    if (findLoad(load.id)) return fail("duplicate load id");
    if (!finite(load.loadW) || load.loadW < 0.0) return fail("invalid load");
    loads_.push_back(load);
    return true;
}

bool UpsPlan::removeLoad(const std::string& id) {
    const auto it = std::remove_if(loads_.begin(), loads_.end(),
                                   [&](const UpsLoad& l) { return l.id == id; });
    if (it == loads_.end()) return false;
    loads_.erase(it, loads_.end());
    return true;
}

const UpsLoad* UpsPlan::findLoad(const std::string& id) const {
    for (const auto& l : loads_)
        if (l.id == id) return &l;
    return nullptr;
}

UpsEvaluation UpsPlan::evaluate() const {
    UpsEvaluation ev;
    ev.loads = static_cast<int>(loads_.size());
    const int effectiveUnits =
        ups_.nPlusOne ? std::max(0, ups_.units - 1) : std::max(0, ups_.units);
    ev.effectiveRatedW = ups_.ratedWPerUnit * effectiveUnits;
    ev.effectiveRatedVA = ups_.ratedVAPerUnit * effectiveUnits;

    for (const auto& l : loads_) {
        ev.totalLoadW += l.loadW;
        if (l.critical) ev.criticalLoadW += l.loadW;
        if (l.sheddable && !l.critical) ev.sheddableLoadW += l.loadW;
        if (l.loadW <= 0.0)
            addIssue(ev.issues, hal2::Severity::Error, "ups.load-unknown",
                     "load draw unknown: runtime cannot be trusted", l.id);
        if (l.critical && l.sheddable)
            addIssue(ev.issues, hal2::Severity::Warning, "ups.critical-sheddable",
                     "critical load marked sheddable: shedding will not drop it",
                     l.id);
    }
    if (loads_.empty())
        addIssue(ev.issues, hal2::Severity::Error, "ups.no-loads",
                 "no loads planned on the UPS");
    if (ups_.ratedWPerUnit <= 0.0 || ups_.units < 1)
        addIssue(ev.issues, hal2::Severity::Error, "ups.rating-unknown",
                 "UPS watt rating or unit count unknown");
    if (ups_.batteryWh <= 0.0)
        addIssue(ev.issues, hal2::Severity::Error, "ups.battery-unknown",
                 "battery capacity unknown: autonomy unproven");
    if (ups_.nPlusOne && ups_.units < 2)
        addIssue(ev.issues, hal2::Severity::Error, "ups.no-redundancy",
                 "N+1 required but only one unit planned");
    if (!fraction(ups_.efficiency) || !fraction(ups_.usableFraction) ||
        !fraction(ups_.powerFactor))
        addIssue(ev.issues, hal2::Severity::Error, "ups.figures-invalid",
                 "efficiency/usable-fraction/power-factor outside (0,1]");
    else if (ups_.efficiency < 0.80)
        addIssue(ev.issues, hal2::Severity::Warning, "ups.efficiency-low",
                 "inverter efficiency under 80%: check the figure");

    ev.loadFraction = upsLoadFraction(ev.totalLoadW, ev.effectiveRatedW);
    ev.apparentVA = apparentPowerVA(ev.totalLoadW, ups_.powerFactor);
    ev.runtimeMin = upsRuntimeMin(ups_.batteryWh, ev.totalLoadW, ups_.efficiency,
                                  ups_.usableFraction);
    ev.criticalRuntimeMin = upsRuntimeMin(ups_.batteryWh, ev.criticalLoadW,
                                          ups_.efficiency, ups_.usableFraction);
    ev.requiredBatteryWh = requiredBatteryWh(ev.totalLoadW, ups_.requiredRuntimeMin,
                                             ups_.efficiency, ups_.usableFraction);
    ev.rechargeTimeH =
        upsRechargeTimeH(ups_.batteryWh, ups_.chargerW, ups_.efficiency);

    if (ev.effectiveRatedW > 0.0 && ev.totalLoadW > ev.effectiveRatedW) {
        addIssue(ev.issues, hal2::Severity::Error, "ups.overload",
                 "load " + num(ev.totalLoadW, "W") + " exceeds effective rating " +
                     num(ev.effectiveRatedW, "W"));
    } else if (ev.loadFraction > 0.80) {
        addIssue(ev.issues, hal2::Severity::Warning, "ups.high-load",
                 "load above 80% of effective rating: little surge headroom");
    }
    if (ev.effectiveRatedVA > 0.0 && ev.apparentVA > ev.effectiveRatedVA)
        addIssue(ev.issues, hal2::Severity::Error, "ups.va-overload",
                 "apparent power " + num(ev.apparentVA, "VA") +
                     " exceeds VA rating " + num(ev.effectiveRatedVA, "VA"));
    else if (ups_.ratedVAPerUnit <= 0.0 && ev.totalLoadW > 0.0)
        addIssue(ev.issues, hal2::Severity::Warning, "ups.va-rating-unknown",
                 "VA rating unknown: apparent power unchecked");

    if (ups_.requiredRuntimeMin <= 0.0) {
        if (!loads_.empty())
            addIssue(ev.issues, hal2::Severity::Warning,
                     "ups.autonomy-unstated",
                     "required autonomy unstated: runtime judged against "
                     "nothing");
    } else if (ev.runtimeMin > 0.0 || ups_.batteryWh > 0.0) {
        if (ev.runtimeMin < ups_.requiredRuntimeMin) {
            if (ev.criticalRuntimeMin >= ups_.requiredRuntimeMin) {
                addIssue(ev.issues, hal2::Severity::Warning,
                         "ups.runtime-short-shed-needed",
                         "full-load runtime " + num(ev.runtimeMin, "min") +
                             " short of required; shedding non-critical "
                             "loads reaches " +
                             num(ev.criticalRuntimeMin, "min"));
            } else {
                addIssue(ev.issues, hal2::Severity::Error, "ups.runtime-short",
                         "runtime " + num(ev.runtimeMin, "min") +
                             " (critical-only " +
                             num(ev.criticalRuntimeMin, "min") +
                             ") below required " +
                             num(ups_.requiredRuntimeMin, "min"));
            }
        } else if (ev.runtimeMin < ups_.requiredRuntimeMin * 1.25) {
            addIssue(ev.issues, hal2::Severity::Warning, "ups.runtime-tight",
                     "runtime within 25% of required autonomy: ageing will "
                     "eat the margin");
        }
    }

    if (positive(ups_.rechargeWindowH) && ev.rechargeTimeH > 0.0 &&
        ev.rechargeTimeH > ups_.rechargeWindowH)
        addIssue(ev.issues, hal2::Severity::Warning, "ups.recharge-short",
                 "recharge " + num(ev.rechargeTimeH, "h") +
                     " exceeds window before next show");

    bool hasError = false, hasWarning = false, critical = false, short_ = false;
    for (const auto& i : ev.issues) {
        if (i.severity == hal2::Severity::Error) hasError = true;
        if (i.severity == hal2::Severity::Warning) hasWarning = true;
        if (i.code == "ups.overload" || i.code == "ups.va-overload" ||
            i.code == "ups.runtime-short" || i.code == "ups.no-redundancy" ||
            i.code == "ups.rating-unknown" || i.code == "ups.battery-unknown" ||
            i.code == "ups.load-unknown" || i.code == "ups.no-loads" ||
            i.code == "ups.figures-invalid")
            critical = true;
        if (i.code == "ups.recharge-short") short_ = true;
    }
    ev.verdict = critical ? UpsVerdict::Critical
                 : short_ ? UpsVerdict::Short
                 : (hasError || hasWarning) ? UpsVerdict::Tight
                                            : UpsVerdict::Ready;
    return ev;
}

UpsPlan UpsPlan::withExtraUnit() const {
    UpsPlan copy = *this;
    copy.ups_.units += 1;
    return copy;
}

UpsPlan UpsPlan::withExtraBatteryWh(double extraWh) const {
    UpsPlan copy = *this;
    if (finite(extraWh)) copy.ups_.batteryWh = std::max(0.0, copy.ups_.batteryWh + extraWh);
    return copy;
}

UpsPlan UpsPlan::shedNonCritical() const {
    UpsPlan copy = *this;
    copy.loads_.erase(std::remove_if(copy.loads_.begin(), copy.loads_.end(),
                                     [](const UpsLoad& l) {
                                         return l.sheddable && !l.critical;
                                     }),
                      copy.loads_.end());
    return copy;
}

UpsPlan UpsPlan::withRequiredRuntimeMin(double minutes) const {
    UpsPlan copy = *this;
    copy.ups_.requiredRuntimeMin = minutes;
    return copy;
}

std::vector<hal2::Issue> UpsPlan::validate() const { return evaluate().issues; }

std::string UpsPlan::summary() const {
    const UpsEvaluation ev = evaluate();
    char buf[320];
    std::snprintf(buf, sizeof(buf),
                  "ups plan %s: %s, load %.0f W (critical %.0f W) on %.0f W "
                  "effective, runtime %.0f min (critical-only %.0f min), "
                  "%zu issues",
                  ups_.id.empty() ? "(unnamed)" : ups_.id.c_str(),
                  upsVerdictName(ev.verdict), ev.totalLoadW, ev.criticalLoadW,
                  ev.effectiveRatedW, ev.runtimeMin, ev.criticalRuntimeMin,
                  ev.issues.size());
    return buf;
}

std::string UpsPlan::toCsv() const {
    std::string out = "load,load_w,critical,sheddable\n";
    char buf[192];
    for (const auto& l : loads_) {
        std::snprintf(buf, sizeof(buf), "%s,%.0f,%d,%d\n", l.id.c_str(), l.loadW,
                      l.critical ? 1 : 0, l.sheddable ? 1 : 0);
        out += buf;
    }
    return out;
}

}  // namespace lumen::hal16
