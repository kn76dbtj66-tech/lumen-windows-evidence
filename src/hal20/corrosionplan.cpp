// LUMEN hal20 corrosion planning -- see corrosionplan.hpp.
// Arithmetic only: nothing is coated, isolated, bonded or replaced
// here. Remaining life = coating life + allowance life - age served.
#include "lumen/hal20/corrosionplan.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::hal20 {
namespace {

bool finite(double v) { return std::isfinite(v); }
bool positive(double v) { return finite(v) && v > 0.0; }
bool nonNegative(double v) { return finite(v) && v >= 0.0; }
bool fractionOk(double v) { return finite(v) && v > 0.0 && v <= 1.0; }

void addIssue(std::vector<hal2::Issue>& issues, hal2::Severity sev,
              const char* code, const std::string& message,
              const std::string& context = {}) {
    issues.push_back(hal2::Issue{sev, code, message, context});
}

}  // namespace

double galvanicPotentialV(Metal m) {
    switch (m) {
        case Metal::Magnesium: return -1.60;
        case Metal::Zinc: return -1.03;
        case Metal::Aluminium: return -0.79;
        case Metal::Steel: return -0.61;
        case Metal::Copper: return -0.36;
        case Metal::StainlessSteel: return -0.08;
        case Metal::Titanium: return -0.05;
        case Metal::Graphite: return 0.20;
    }
    return 0.0;
}

const char* metalName(Metal m) {
    switch (m) {
        case Metal::Magnesium: return "magnesium";
        case Metal::Zinc: return "zinc";
        case Metal::Aluminium: return "aluminium";
        case Metal::Steel: return "steel";
        case Metal::Copper: return "copper";
        case Metal::StainlessSteel: return "stainless-steel";
        case Metal::Titanium: return "titanium";
        case Metal::Graphite: return "graphite";
    }
    return "unknown";
}

double galvanicDeltaV(Metal anode, Metal cathode) {
    return galvanicPotentialV(cathode) - galvanicPotentialV(anode);
}

double galvanicCurrentA(double deltaV, double resistanceOhm) {
    if (!finite(deltaV) || !positive(resistanceOhm)) return 0.0;
    return deltaV / resistanceOhm;
}

double areaRatio(double cathodeAreaM2, double anodeAreaM2) {
    if (!positive(cathodeAreaM2) || !positive(anodeAreaM2)) return 0.0;
    return cathodeAreaM2 / anodeAreaM2;
}

double corrosivityRateUmPerYear(Corrosivity c) {
    switch (c) {
        case Corrosivity::C1: return 1.0;
        case Corrosivity::C2: return 13.0;
        case Corrosivity::C3: return 37.0;
        case Corrosivity::C4: return 65.0;
        case Corrosivity::C5: return 140.0;
        case Corrosivity::CX: return 450.0;
    }
    return 0.0;
}

const char* corrosivityName(Corrosivity c) {
    switch (c) {
        case Corrosivity::C1: return "C1";
        case Corrosivity::C2: return "C2";
        case Corrosivity::C3: return "C3";
        case Corrosivity::C4: return "C4";
        case Corrosivity::C5: return "C5";
        case Corrosivity::CX: return "CX";
    }
    return "unknown";
}

double coatingLifeYears(double thicknessUm, double rateUmPerYear,
                        double usableFraction) {
    if (!positive(thicknessUm) || !positive(rateUmPerYear) ||
        !fractionOk(usableFraction))
        return 0.0;
    return thicknessUm * usableFraction / rateUmPerYear;
}

double wallLossMm(double rateUmPerYear, double years, double pittingFactor) {
    if (!positive(rateUmPerYear) || !nonNegative(years) ||
        !finite(pittingFactor) || pittingFactor < 1.0)
        return 0.0;
    return rateUmPerYear * years * pittingFactor / 1000.0;
}

double remainingLifeYears(double allowanceMm, double rateUmPerYear,
                          double pittingFactor) {
    if (!positive(allowanceMm) || !positive(rateUmPerYear) ||
        !finite(pittingFactor) || pittingFactor < 1.0)
        return 0.0;
    return allowanceMm * 1000.0 / (rateUmPerYear * pittingFactor);
}

double anodeLifeYears(double massKg, double currentA, double capacityAhPerKg,
                      double utilisation) {
    if (!positive(massKg) || !positive(currentA) ||
        !positive(capacityAhPerKg) || !fractionOk(utilisation))
        return 0.0;
    return massKg * capacityAhPerKg * utilisation / (currentA * 8760.0);
}

double anodeMassRequiredKg(double currentA, double years,
                           double capacityAhPerKg, double utilisation) {
    if (!positive(currentA) || !positive(years) ||
        !positive(capacityAhPerKg) || !fractionOk(utilisation))
        return 0.0;
    return currentA * 8760.0 * years / (capacityAhPerKg * utilisation);
}

double inspectionIntervalYears(double remainingYears, double fraction,
                               double capYears) {
    if (!positive(remainingYears) || !fractionOk(fraction) ||
        !positive(capYears))
        return 0.0;
    return std::min(capYears, remainingYears * fraction);
}

const char* corrosionVerdictName(CorrosionVerdict v) {
    switch (v) {
        case CorrosionVerdict::Sound: return "sound";
        case CorrosionVerdict::Tight: return "tight";
        case CorrosionVerdict::Degraded: return "degraded";
        case CorrosionVerdict::Unsafe: return "unsafe";
    }
    return "unknown";
}

bool CorrosionPlan::addItem(const CorrosionItem& item, std::string* error) {
    auto fail = [&](const char* msg) {
        if (error) *error = msg;
        return false;
    };
    if (!hal2::isValidId(item.id)) return fail("invalid corrosion item id");
    if (findItem(item.id)) return fail("duplicate corrosion item id");
    if (!nonNegative(item.anodeAreaM2) || !nonNegative(item.cathodeAreaM2) ||
        !nonNegative(item.coatingThicknessUm) ||
        !nonNegative(item.corrosionAllowanceMm) ||
        !nonNegative(item.ageYears) || !finite(item.pittingFactor) ||
        item.pittingFactor < 1.0 || !nonNegative(item.anodeMassKg) ||
        !nonNegative(item.protectionCurrentA) ||
        !positive(item.anodeCapacityAhPerKg))
        return fail("invalid corrosion item figures");
    items_.push_back(item);
    return true;
}

bool CorrosionPlan::removeItem(const std::string& id) {
    const auto it = std::remove_if(items_.begin(), items_.end(),
                                   [&](const CorrosionItem& i) {
                                       return i.id == id;
                                   });
    if (it == items_.end()) return false;
    items_.erase(it, items_.end());
    return true;
}

const CorrosionItem* CorrosionPlan::findItem(const std::string& id) const {
    for (const auto& i : items_)
        if (i.id == id) return &i;
    return nullptr;
}

CorrosionEvaluation CorrosionPlan::evaluate() const {
    CorrosionEvaluation ev;
    ev.items = static_cast<int>(items_.size());
    bool unsafe = false;
    bool degraded = false;
    bool haveRemaining = false;
    bool haveCoating = false;
    auto& issues = ev.issues;

    if (!hal2::isValidId(spec_.id)) {
        addIssue(issues, hal2::Severity::Error, "invalid-corrosion-id",
                 "corrosion plan id is missing or invalid");
        unsafe = true;
    }
    const double rate = corrosivityRateUmPerYear(spec_.corrosivity);
    if (!positive(rate) || !positive(spec_.requiredRemainingYears) ||
        !positive(spec_.maxAreaRatio) || !nonNegative(spec_.maxDeltaV)) {
        addIssue(issues, hal2::Severity::Error, "invalid-corrosion-spec",
                 "corrosivity/required-life/area-ratio/delta-V figures "
                 "are invalid",
                 spec_.id);
        unsafe = true;
    }
    if (items_.empty()) {
        addIssue(issues, hal2::Severity::Error, "no-corrosion-items",
                 "no corrosion items are planned", spec_.id);
        unsafe = true;
    }

    for (const auto& item : items_) {
        const bool dissimilar = item.anodeMetal != item.cathodeMetal;
        const double delta = galvanicDeltaV(item.anodeMetal, item.cathodeMetal);
        if (dissimilar) ev.maxDeltaV = std::max(ev.maxDeltaV, std::fabs(delta));
        const bool coupleActive =
            dissimilar && item.electricallyBonded && !item.isolated;
        if (dissimilar && delta < 0.0)
            addIssue(issues, hal2::Severity::Warning, "anode-cathode-swapped",
                     "named anode is nobler than the cathode; the other "
                     "part will corrode",
                     item.id);
        if (coupleActive) {
            if (!positive(item.anodeAreaM2) ||
                !positive(item.cathodeAreaM2)) {
                addIssue(issues, hal2::Severity::Error,
                         "unknown-galvanic-areas",
                         "bonded dissimilar pair with unknown exposed "
                         "areas",
                         item.id);
                unsafe = true;
            } else {
                const double ratio =
                    areaRatio(item.cathodeAreaM2, item.anodeAreaM2);
                ev.maxAreaRatio = std::max(ev.maxAreaRatio, ratio);
                if (ratio > 4.0 * spec_.maxAreaRatio) {
                    addIssue(issues, hal2::Severity::Error,
                             "area-ratio-extreme",
                             "cathode:anode area ratio concentrates "
                             "attack far beyond the ceiling",
                             item.id);
                    degraded = true;
                } else if (ratio > spec_.maxAreaRatio) {
                    addIssue(issues, hal2::Severity::Warning,
                             "area-ratio-high",
                             "cathode:anode area ratio exceeds the ceiling",
                             item.id);
                }
            }
            if (std::fabs(delta) > 2.0 * spec_.maxDeltaV &&
                std::fabs(delta) > 0.5) {
                addIssue(issues, hal2::Severity::Error,
                         "galvanic-delta-high",
                         "bonded pair driving voltage is far beyond the "
                         "cap; isolate or re-material",
                         item.id);
                degraded = true;
            } else if (std::fabs(delta) > spec_.maxDeltaV) {
                addIssue(issues, hal2::Severity::Warning,
                         "galvanic-delta-above-cap",
                         "bonded pair driving voltage exceeds the cap",
                         item.id);
            }
        }

        double coatLife = 0.0;
        if (item.coated) {
            if (!positive(item.coatingThicknessUm)) {
                addIssue(issues, hal2::Severity::Error,
                         "unknown-coating-thickness",
                         "coated item with unknown film thickness", item.id);
                unsafe = true;
            } else if (positive(rate)) {
                coatLife = coatingLifeYears(item.coatingThicknessUm, rate);
                if (!haveCoating || coatLife < ev.minCoatingLifeYears)
                    ev.minCoatingLifeYears = coatLife;
                haveCoating = true;
                if (coatLife < spec_.requiredRemainingYears)
                    addIssue(issues, hal2::Severity::Warning,
                             "coating-life-short",
                             "coating is consumed inside the required "
                             "remaining life",
                             item.id);
            }
        } else if (spec_.corrosivity >= Corrosivity::C4) {
            addIssue(issues, hal2::Severity::Warning, "uncoated-harsh-site",
                     "uncoated item in a C4-or-harsher environment",
                     item.id);
        }

        if (!positive(item.corrosionAllowanceMm)) {
            addIssue(issues, hal2::Severity::Error,
                     "unknown-corrosion-allowance",
                     "corrosion allowance is unknown; remaining life "
                     "cannot be planned",
                     item.id);
            unsafe = true;
        } else if (positive(rate)) {
            const double remaining =
                coatLife +
                remainingLifeYears(item.corrosionAllowanceMm, rate,
                                   item.pittingFactor) -
                item.ageYears;
            if (!haveRemaining || remaining < ev.worstRemainingYears)
                ev.worstRemainingYears = remaining;
            haveRemaining = true;
            if (remaining <= 0.0) {
                addIssue(issues, hal2::Severity::Error, "allowance-consumed",
                         "corrosion allowance is already consumed",
                         item.id);
                if (item.loadBearing || item.overPublic || spec_.publicArea)
                    unsafe = true;
                else
                    degraded = true;
            } else if (remaining < spec_.requiredRemainingYears) {
                addIssue(issues, hal2::Severity::Error,
                         "remaining-life-short",
                         "remaining life is below the required horizon",
                         item.id);
                degraded = true;
            } else if (remaining < 1.5 * spec_.requiredRemainingYears) {
                addIssue(issues, hal2::Severity::Warning,
                         "remaining-life-tight",
                         "remaining life is within 1.5x the required "
                         "horizon",
                         item.id);
            }
        }

        if (positive(item.anodeMassKg)) {
            if (!positive(item.protectionCurrentA)) {
                addIssue(issues, hal2::Severity::Error,
                         "unknown-protection-current",
                         "sacrificial anode fitted but protection current "
                         "is unknown",
                         item.id);
                unsafe = true;
            } else {
                const double life =
                    anodeLifeYears(item.anodeMassKg, item.protectionCurrentA,
                                   item.anodeCapacityAhPerKg);
                if (life < spec_.requiredRemainingYears) {
                    addIssue(issues, hal2::Severity::Error,
                             "anode-life-short",
                             "sacrificial anode is consumed inside the "
                             "required horizon",
                             item.id);
                    degraded = true;
                } else if (life < 1.5 * spec_.requiredRemainingYears) {
                    addIssue(issues, hal2::Severity::Warning,
                             "anode-life-tight",
                             "sacrificial anode life is within 1.5x the "
                             "required horizon",
                             item.id);
                }
            }
        }
    }

    const bool anyWarning =
        std::any_of(issues.begin(), issues.end(), [](const hal2::Issue& i) {
            return i.severity == hal2::Severity::Warning;
        });
    if (unsafe)
        ev.verdict = CorrosionVerdict::Unsafe;
    else if (degraded)
        ev.verdict = CorrosionVerdict::Degraded;
    else if (anyWarning)
        ev.verdict = CorrosionVerdict::Tight;
    else
        ev.verdict = CorrosionVerdict::Sound;
    return ev;
}

CorrosionPlan CorrosionPlan::withCorrosivity(Corrosivity c) const {
    CorrosionPlan copy = *this;
    copy.spec_.corrosivity = c;
    return copy;
}
CorrosionPlan CorrosionPlan::withCoatingScale(double factor) const {
    CorrosionPlan copy = *this;
    if (positive(factor))
        for (auto& i : copy.items_) {
            i.coated = true;
            i.coatingThicknessUm *= factor;
        }
    return copy;
}
CorrosionPlan CorrosionPlan::withIsolated() const {
    CorrosionPlan copy = *this;
    for (auto& i : copy.items_) i.isolated = true;
    return copy;
}
CorrosionPlan CorrosionPlan::withAnodeScale(double factor) const {
    CorrosionPlan copy = *this;
    if (positive(factor))
        for (auto& i : copy.items_) i.anodeMassKg *= factor;
    return copy;
}
CorrosionPlan CorrosionPlan::withAddedAllowanceMm(double mm) const {
    CorrosionPlan copy = *this;
    if (nonNegative(mm))
        for (auto& i : copy.items_) i.corrosionAllowanceMm += mm;
    return copy;
}

std::vector<hal2::Issue> CorrosionPlan::validate() const {
    return evaluate().issues;
}

std::string CorrosionPlan::summary() const {
    const CorrosionEvaluation ev = evaluate();
    char buf[512];
    std::snprintf(buf, sizeof(buf),
                  "corrosion %s: %s, %d items, %s, max delta %.2f V, max "
                  "area ratio %.1f, min coating life %.1f y, worst "
                  "remaining %.1f y, %zu issues",
                  spec_.id.c_str(), corrosionVerdictName(ev.verdict), ev.items,
                  corrosivityName(spec_.corrosivity), ev.maxDeltaV,
                  ev.maxAreaRatio, ev.minCoatingLifeYears,
                  ev.worstRemainingYears, ev.issues.size());
    return buf;
}

std::string CorrosionPlan::toCsv() const {
    std::string out =
        "item,anode,cathode,anode_area_m2,cathode_area_m2,bonded,isolated,"
        "coating_um,allowance_mm,age_y,pitting,anode_kg\n";
    char buf[384];
    for (const auto& i : items_) {
        std::snprintf(buf, sizeof(buf),
                      "%s,%s,%s,%.3f,%.3f,%d,%d,%.0f,%.2f,%.1f,%.2f,%.2f\n",
                      i.id.c_str(), metalName(i.anodeMetal),
                      metalName(i.cathodeMetal), i.anodeAreaM2,
                      i.cathodeAreaM2, i.electricallyBonded ? 1 : 0,
                      i.isolated ? 1 : 0, i.coatingThicknessUm,
                      i.corrosionAllowanceMm, i.ageYears, i.pittingFactor,
                      i.anodeMassKg);
        out += buf;
    }
    return out;
}

}  // namespace lumen::hal20
