// LUMEN hal15 battery/charger planning -- see chargeplan.hpp.
// Arithmetic only: nothing is charged, discharged or swapped here.
#include "lumen/hal15/chargeplan.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::hal15 {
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
    std::snprintf(buf, sizeof(buf), "%.1f %s", v, unit);
    return buf;
}

}  // namespace

double batteryTempFactor(double ambientC) {
    if (!finite(ambientC)) return 0.0;
    if (ambientC >= 15.0) return 1.0;
    return std::max(0.50, 1.0 - 0.012 * (15.0 - ambientC));
}

double usableCapacityWh(double nominalWh, double healthFraction, double ambientC) {
    if (!positive(nominalWh) || !fraction(healthFraction)) return 0.0;
    return nominalWh * healthFraction * batteryTempFactor(ambientC);
}

double packRuntimeH(double usableWh, double loadW, double reserveFraction) {
    if (!positive(usableWh) || !positive(loadW) || !finite(reserveFraction) ||
        reserveFraction < 0.0 || reserveFraction >= 1.0)
        return 0.0;
    return usableWh * (1.0 - reserveFraction) / loadW;
}

double chargeTimeH(double nominalWh, double chargerW, double efficiency,
                   double fromFraction) {
    if (!positive(nominalWh) || !positive(chargerW) || !fraction(efficiency) ||
        !finite(fromFraction) || fromFraction < 0.0 || fromFraction > 1.0)
        return 0.0;
    return nominalWh * (1.0 - fromFraction) * 1.15 / (chargerW * efficiency);
}

int packsPerPosition(double showHours, double runtimeH) {
    if (!positive(showHours) || !positive(runtimeH)) return 0;
    return std::max(1, static_cast<int>(std::ceil(showHours / runtimeH - 1e-9)));
}

int chargerSlotsNeeded(int packs, double chargeTimeHours, double windowHours) {
    if (packs <= 0 || !positive(chargeTimeHours) || !positive(windowHours))
        return 0;
    return std::max(
        1, static_cast<int>(std::ceil(packs * chargeTimeHours / windowHours - 1e-9)));
}

double showEnergyWh(int positions, double loadW, double showHours) {
    if (positions <= 0 || !positive(loadW) || !positive(showHours)) return 0.0;
    return positions * loadW * showHours;
}

const char* chargeVerdictName(ChargeVerdict v) {
    switch (v) {
        case ChargeVerdict::Ready: return "ready";
        case ChargeVerdict::Tight: return "tight";
        case ChargeVerdict::Short: return "short";
        case ChargeVerdict::Critical: return "critical";
    }
    return "unknown";
}

bool ChargePlan::addGroup(const ChargeGroup& group, std::string* error) {
    auto fail = [&](const char* msg) {
        if (error) *error = msg;
        return false;
    };
    if (!hal2::isValidId(group.id)) return fail("invalid group id");
    if (findGroup(group.id)) return fail("duplicate group id");
    if (group.positions < 0 || group.packsAvailable < 0 || group.chargerSlots < 0)
        return fail("invalid count");
    if (!finite(group.nominalWh) || group.nominalWh < 0.0 ||
        !finite(group.loadW) || group.loadW < 0.0 ||
        !finite(group.chargerW) || group.chargerW < 0.0)
        return fail("invalid power/energy");
    if (!fraction(group.healthFraction)) return fail("invalid health fraction");
    groups_.push_back(group);
    return true;
}

bool ChargePlan::removeGroup(const std::string& id) {
    const auto it = std::remove_if(groups_.begin(), groups_.end(),
                                   [&](const ChargeGroup& g) { return g.id == id; });
    if (it == groups_.end()) return false;
    groups_.erase(it, groups_.end());
    return true;
}

const ChargeGroup* ChargePlan::findGroup(const std::string& id) const {
    for (const auto& g : groups_)
        if (g.id == id) return &g;
    return nullptr;
}

double ChargePlan::groupRuntimeH(const ChargeGroup& group) const {
    return packRuntimeH(
        usableCapacityWh(group.nominalWh, group.healthFraction, show_.ambientC),
        group.loadW, show_.reserveFraction);
}

ChargeEvaluation ChargePlan::evaluate() const {
    ChargeEvaluation ev;
    ev.tempFactor = batteryTempFactor(show_.ambientC);
    const bool showKnown = positive(show_.showHours);

    for (const auto& g : groups_) {
        ev.totalPositions += g.positions;
        ev.totalPacksAvailable += g.packsAvailable;
        ev.totalChargerSlots += g.chargerSlots;
        ev.totalShowEnergyWh += showEnergyWh(g.positions, g.loadW, show_.showHours);

        const double runtime = groupRuntimeH(g);
        if (runtime > 0.0 &&
            (ev.worstRuntimeH == 0.0 || runtime < ev.worstRuntimeH)) {
            ev.worstRuntimeH = runtime;
            ev.worstGroupId = g.id;
        }
        if (g.healthFraction < 0.60)
            addIssue(ev.issues, hal2::Severity::Error, "charge.health-critical",
                     "pack health " + num(100.0 * g.healthFraction, "%") +
                         "; retire or bench-test before the show",
                     g.id);
        else if (g.healthFraction < 0.80)
            addIssue(ev.issues, hal2::Severity::Warning, "charge.health-low",
                     "pack health " + num(100.0 * g.healthFraction, "%") +
                         "; runtime planned on aged capacity",
                     g.id);

        if (g.positions <= 0) continue;
        if (runtime <= 0.0) {
            addIssue(ev.issues, hal2::Severity::Error, "charge.runtime-unknown",
                     "pack capacity or load unknown; runtime unverified", g.id);
            continue;
        }
        if (!showKnown) continue;

        const int perPosition = packsPerPosition(show_.showHours, runtime);
        const int required = g.positions * perPosition;
        ev.totalPacksRequired += required;
        if (perPosition > 1)
            addIssue(ev.issues, hal2::Severity::Warning, "charge.swap-needed",
                     "runtime " + num(runtime, "h") + " vs show " +
                         num(show_.showHours, "h") + ": " +
                         std::to_string(perPosition - 1) +
                         " swap(s) per position must be cued",
                     g.id);
        if (g.packsAvailable < required)
            addIssue(ev.issues, hal2::Severity::Error, "charge.packs-short",
                     std::to_string(g.packsAvailable) + " pack(s) for " +
                         std::to_string(required) + " required (incl. swaps)",
                     g.id);
        else if (g.critical && g.packsAvailable == required)
            addIssue(ev.issues, hal2::Severity::Warning, "charge.no-spare",
                     "critical group has no spare pack beyond the plan", g.id);

        // Turnaround: every used pack must recharge inside the window.
        const double chargeH = chargeTimeH(g.nominalWh, g.chargerW,
                                           show_.chargeEfficiency,
                                           show_.reserveFraction);
        if (positive(show_.turnaroundWindowH)) {
            if (chargeH <= 0.0) {
                addIssue(ev.issues, hal2::Severity::Warning,
                         "charge.charger-unknown",
                         "charger power unknown; turnaround unverified", g.id);
            } else {
                const int slots =
                    chargerSlotsNeeded(required, chargeH, show_.turnaroundWindowH);
                ev.totalChargerSlotsRequired += slots;
                if (chargeH > show_.turnaroundWindowH)
                    addIssue(ev.issues, hal2::Severity::Error,
                             "charge.turnaround-short",
                             "one pack needs " + num(chargeH, "h") +
                                 " to recharge in a " +
                                 num(show_.turnaroundWindowH, "h") + " window",
                             g.id);
                else if (g.chargerSlots < slots)
                    addIssue(ev.issues, hal2::Severity::Error,
                             "charge.charger-short",
                             std::to_string(g.chargerSlots) +
                                 " charger slot(s), " + std::to_string(slots) +
                                 " needed to turn packs around",
                             g.id);
            }
        }
    }

    if (groups_.empty())
        addIssue(ev.issues, hal2::Severity::Warning, "charge.empty",
                 "no battery groups in the charge plan");
    if (!showKnown && !groups_.empty())
        addIssue(ev.issues, hal2::Severity::Error, "charge.show-unknown",
                 "show length unknown; pack counts cannot be verified");
    if (ev.tempFactor > 0.0 && ev.tempFactor < 0.85 && !groups_.empty())
        addIssue(ev.issues, hal2::Severity::Warning, "charge.cold-derate",
                 "ambient " + num(show_.ambientC, "C") + " derates packs to " +
                     num(100.0 * ev.tempFactor, "%") + " of nominal");
    if (!positive(show_.turnaroundWindowH) && !groups_.empty())
        addIssue(ev.issues, hal2::Severity::Warning, "charge.window-unknown",
                 "turnaround window unknown; charger slots unverified");

    bool critical = false, short_ = false, tight = false;
    for (const auto& i : ev.issues) {
        const ChargeGroup* g = findGroup(i.context);
        if (i.code == "charge.health-critical" ||
            (i.severity == hal2::Severity::Error && g && g->critical &&
             (i.code == "charge.packs-short" ||
              i.code == "charge.runtime-unknown")))
            critical = true;
        else if (i.severity == hal2::Severity::Error)
            short_ = true;
        else if (i.severity == hal2::Severity::Warning)
            tight = true;
    }
    ev.verdict = critical ? ChargeVerdict::Critical
                 : short_ ? ChargeVerdict::Short
                 : tight ? ChargeVerdict::Tight
                         : ChargeVerdict::Ready;
    return ev;
}

ChargePlan ChargePlan::withExtraPacks(const std::string& id, int extra) const {
    ChargePlan copy = *this;
    for (auto& g : copy.groups_)
        if (g.id == id) g.packsAvailable = std::max(0, g.packsAvailable + extra);
    return copy;
}

ChargePlan ChargePlan::withExtraChargerSlots(int extraPerGroup) const {
    ChargePlan copy = *this;
    for (auto& g : copy.groups_)
        g.chargerSlots = std::max(0, g.chargerSlots + extraPerGroup);
    return copy;
}

ChargePlan ChargePlan::withShowHours(double showHours) const {
    ChargePlan copy = *this;
    copy.show_.showHours = showHours;
    return copy;
}

std::vector<hal2::Issue> ChargePlan::validate() const {
    return evaluate().issues;
}

std::string ChargePlan::summary() const {
    const ChargeEvaluation ev = evaluate();
    char buf[512];
    std::snprintf(buf, sizeof(buf),
                  "charge %s: %s, %d position(s), packs %d/%d, charger "
                  "slots %d/%d, worst runtime %.1f h, show energy %.0f Wh",
                  show_.id.empty() ? "(unnamed)" : show_.id.c_str(),
                  chargeVerdictName(ev.verdict), ev.totalPositions,
                  ev.totalPacksAvailable, ev.totalPacksRequired,
                  ev.totalChargerSlots, ev.totalChargerSlotsRequired,
                  ev.worstRuntimeH, ev.totalShowEnergyWh);
    return buf;
}

std::string ChargePlan::toCsv() const {
    std::string out =
        "group,positions,packs_available,packs_required,runtime_h,"
        "charger_slots,critical\n";
    for (const auto& g : groups_) {
        const double runtime = groupRuntimeH(g);
        const int required =
            g.positions * packsPerPosition(show_.showHours, runtime);
        char buf[320];
        std::snprintf(buf, sizeof(buf), "%s,%d,%d,%d,%.2f,%d,%d\n", g.id.c_str(),
                      g.positions, g.packsAvailable, required, runtime,
                      g.chargerSlots, g.critical ? 1 : 0);
        out += buf;
    }
    return out;
}

}  // namespace lumen::hal15
