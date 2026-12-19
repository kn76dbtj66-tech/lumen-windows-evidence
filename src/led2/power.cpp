#include "lumen/led2/power.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::led2 {
namespace {
double brightnessFactor(const PowerOptions& opt) {
    const double b = clampd(opt.brightness, 0.0, 1.0);
    const double e = positiveFinite(opt.brightnessExponent) ? opt.brightnessExponent : 1.0;
    return std::pow(b, e);
}
bool loadValid(const LoadSpec& l, IssueList* issues) {
    bool ok = true;
    auto bad = [&](const char* code, const char* msg) {
        ok = false;
        if (issues) addIssue(*issues, Severity::Error, code, msg, l.id);
    };
    if (l.count <= 0) bad("bad_count", "load count must be positive");
    if (!positiveFinite(l.maxWattsEach)) bad("bad_max_watts", "maxWattsEach must be positive");
    if (!std::isfinite(l.avgWattsEach) || l.avgWattsEach < 0 ||
        (l.avgWattsEach > 0 && positiveFinite(l.maxWattsEach) && l.avgWattsEach > l.maxWattsEach))
        bad("bad_avg_watts", "avgWattsEach must be 0 (unknown) or <= max");
    if (!std::isfinite(l.idleWattsEach) || l.idleWattsEach < 0 ||
        (positiveFinite(l.maxWattsEach) && l.idleWattsEach > l.maxWattsEach))
        bad("bad_idle_watts", "idleWattsEach must be within 0..max");
    if (!finiteIn(l.powerFactor, 0.01, 1.0)) bad("bad_power_factor", "powerFactor must be 0..1");
    if (!positiveFinite(l.inrushFactor)) bad("bad_inrush", "inrushFactor must be positive");
    return ok;
}
} // namespace

double designWatts(const LoadSpec& load, const PowerOptions& opt) {
    if (!positiveFinite(load.maxWattsEach) || load.count <= 0) return 0;
    const double idle = clampd(load.idleWattsEach, 0.0, load.maxWattsEach);
    const double dynamic = load.maxWattsEach - idle;
    return load.count * (idle + dynamic * brightnessFactor(opt));
}
double typicalWatts(const LoadSpec& load, const PowerOptions& opt) {
    if (!positiveFinite(load.maxWattsEach) || load.count <= 0) return 0;
    const double avg = load.avgWattsEach > 0
        ? std::min(load.avgWattsEach, load.maxWattsEach)
        : load.maxWattsEach * clampd(opt.assumedAvgFraction, 0.0, 1.0);
    const double idle = clampd(load.idleWattsEach, 0.0, avg);
    return load.count * (idle + (avg - idle) * brightnessFactor(opt));
}

LoadTotals totalLoad(const std::vector<LoadSpec>& loads, const PowerOptions& opt) {
    LoadTotals t;
    if (!finiteIn(opt.brightness, 0.0, 1.0))
        addIssue(t.issues, Severity::Warning, "brightness_clamped",
                 "brightness outside 0..1 was clamped");
    if (!positiveFinite(opt.safetyMargin) || opt.safetyMargin < 1.0)
        addIssue(t.issues, Severity::Warning, "low_safety_margin",
                 "safetyMargin below 1.0 leaves no headroom");
    double pfWeighted = 0, worstInrush = 1.0;
    for (const auto& load : loads) {
        if (!loadValid(load, &t.issues)) continue;
        t.units += load.count;
        t.nameplateMaxW += load.count * load.maxWattsEach;
        t.idleW += load.count * load.idleWattsEach;
        const double d = designWatts(load, opt);
        t.designW += d;
        t.typicalW += typicalWatts(load, opt);
        pfWeighted += d * load.powerFactor;
        worstInrush = std::max(worstInrush, load.inrushFactor);
    }
    t.weightedPowerFactor = t.designW > 0 ? pfWeighted / t.designW : 1.0;
    t.peakInrushW = t.designW * worstInrush;
    if (loads.empty())
        addIssue(t.issues, Severity::Warning, "no_loads", "no loads given");
    return t;
}

double CircuitSpec::usableWatts() const {
    if (!positiveFinite(voltageV) || !positiveFinite(breakerAmps) ||
        !finiteIn(derating, 0.01, 1.0) || !finiteIn(powerFactor, 0.01, 1.0) ||
        (phases != 1 && phases != 3))
        return 0;
    const double base = voltageV * breakerAmps * derating * powerFactor;
    return phases == 3 ? base * std::sqrt(3.0) : base;
}
double CircuitSpec::ratedWatts() const {
    CircuitSpec copy = *this;
    copy.derating = 1.0;
    return copy.usableWatts();
}
double currentAmps(double watts, const CircuitSpec& circuit, double powerFactor) {
    if (!std::isfinite(watts) || watts < 0 || !positiveFinite(circuit.voltageV) ||
        !finiteIn(powerFactor, 0.01, 1.0) || (circuit.phases != 1 && circuit.phases != 3))
        return 0;
    const double denom = circuit.voltageV * powerFactor *
                         (circuit.phases == 3 ? std::sqrt(3.0) : 1.0);
    return watts / denom;
}
int circuitsNeeded(double designW, const CircuitSpec& circuitTemplate,
                   double safetyMargin) {
    const double usable = circuitTemplate.usableWatts();
    if (!std::isfinite(designW) || designW < 0 || usable <= 0 ||
        !positiveFinite(safetyMargin))
        return -1;
    if (designW == 0) return 0;
    return int(std::ceil(designW * safetyMargin / usable));
}
int unitsPerCircuit(const LoadSpec& load, const CircuitSpec& circuit,
                    const PowerOptions& opt) {
    const double usable = circuit.usableWatts();
    LoadSpec one = load;
    one.count = 1;
    const double each = designWatts(one, opt);
    const double margin = positiveFinite(opt.safetyMargin) ? opt.safetyMargin : 1.0;
    if (usable <= 0 || each <= 0 || !loadValid(load, nullptr)) return -1;
    return int(usable / (each * margin));
}

CircuitAssignment assignToCircuits(const std::vector<LoadSpec>& loads,
                                   const std::vector<CircuitSpec>& circuits,
                                   const PowerOptions& opt) {
    CircuitAssignment result;
    const double margin = positiveFinite(opt.safetyMargin) ? opt.safetyMargin : 1.0;
    struct Unit { std::string id; double watts; double pf; std::size_t order; };
    std::vector<Unit> units;
    std::size_t order = 0;
    for (const auto& load : loads) {
        if (!loadValid(load, &result.issues)) continue;
        LoadSpec one = load;
        one.count = 1;
        const double each = designWatts(one, opt) * margin;
        for (int i = 1; i <= load.count; ++i)
            units.push_back({load.count == 1 ? load.id
                                             : load.id + "#" + std::to_string(i),
                             each, load.powerFactor, order++});
    }
    // First-fit decreasing; stable for equal weights.
    std::stable_sort(units.begin(), units.end(),
                     [](const Unit& a, const Unit& b) { return a.watts > b.watts; });

    std::vector<double> remaining;
    for (const auto& c : circuits) {
        CircuitLoad cl;
        cl.circuitId = c.id;
        cl.usableW = c.usableWatts();
        if (cl.usableW <= 0)
            addIssue(result.issues, Severity::Error, "bad_circuit",
                     "circuit spec yields no usable capacity", c.id);
        result.circuits.push_back(cl);
        remaining.push_back(cl.usableW);
    }
    if (circuits.empty() && !units.empty())
        addIssue(result.issues, Severity::Error, "no_circuits",
                 "loads given but no circuits to assign them to");

    std::vector<double> pfSum(circuits.size(), 0.0);
    for (const auto& unit : units) {
        // Balanced first-fit decreasing: heaviest unit first, onto the
        // least-loaded circuit that still has room. Spreading evenly keeps
        // headroom on every circuit and phases near-balanced, instead of
        // packing circuit 1 to the brim while the last runs empty.
        bool placed = false;
        std::size_t best = circuits.size();
        for (std::size_t i = 0; i < circuits.size(); ++i) {
            if (unit.watts > remaining[i] + 1e-9) continue;
            if (best == circuits.size() ||
                result.circuits[i].designW < result.circuits[best].designW)
                best = i;
        }
        if (best != circuits.size()) {
            remaining[best] -= unit.watts;
            result.circuits[best].loadIds.push_back(unit.id);
            result.circuits[best].designW += unit.watts;
            pfSum[best] += unit.watts * unit.pf;
            placed = true;
        }
        if (!placed) {
            result.unassigned.push_back(unit.id);
            addIssue(result.issues, Severity::Error, "unit_fits_nowhere",
                     "unit exceeds remaining capacity of every circuit", unit.id);
        }
    }
    for (std::size_t i = 0; i < circuits.size(); ++i) {
        auto& cl = result.circuits[i];
        cl.loadFraction = cl.usableW > 0 ? cl.designW / cl.usableW : 0;
        cl.overloaded = cl.loadFraction > 1.0 + 1e-9;
        const double pf = cl.designW > 0 ? pfSum[i] / cl.designW : circuits[i].powerFactor;
        cl.currentA = currentAmps(cl.designW, circuits[i], pf);
        if (cl.loadFraction > 0.9 && !cl.loadIds.empty())
            addIssue(result.issues, Severity::Warning, "circuit_near_limit",
                     "circuit above 90% of derated capacity", cl.circuitId);
    }
    return result;
}

PhaseBalance balancePhases(const std::vector<CircuitLoad>& circuits) {
    PhaseBalance balance;
    std::vector<std::size_t> idx(circuits.size());
    for (std::size_t i = 0; i < idx.size(); ++i) idx[i] = i;
    std::stable_sort(idx.begin(), idx.end(), [&](std::size_t a, std::size_t b) {
        return circuits[a].designW > circuits[b].designW;
    });
    balance.assignment.assign(circuits.size(), "L1");
    double totals[3] = {0, 0, 0};
    for (std::size_t i : idx) {
        const double w = std::isfinite(circuits[i].designW) ? circuits[i].designW : 0;
        int best = 0;
        for (int p = 1; p < 3; ++p)
            if (totals[p] < totals[best]) best = p;
        totals[best] += w;
        balance.assignment[i] = "L" + std::to_string(best + 1);
    }
    balance.wattsL1 = totals[0];
    balance.wattsL2 = totals[1];
    balance.wattsL3 = totals[2];
    const double mean = (totals[0] + totals[1] + totals[2]) / 3.0;
    if (mean > 0) {
        const double hi = std::max({totals[0], totals[1], totals[2]});
        const double lo = std::min({totals[0], totals[1], totals[2]});
        balance.imbalanceFraction = (hi - lo) / mean;
        if (balance.imbalanceFraction > 0.2)
            addIssue(balance.issues, Severity::Warning, "phase_imbalance",
                     "phase imbalance above 20% of mean phase load");
    }
    return balance;
}

PsuSizing sizePsus(double loadW, double psuWatts, double maxLoadFraction) {
    PsuSizing s;
    s.loadW = loadW;
    if (!std::isfinite(loadW) || loadW < 0 || !positiveFinite(psuWatts) ||
        !finiteIn(maxLoadFraction, 0.01, 1.0)) {
        addIssue(s.issues, Severity::Error, "bad_psu_input",
                 "load/psu watts/maxLoadFraction out of range");
        return s;
    }
    s.usablePerPsuW = psuWatts * maxLoadFraction;
    s.psuCount = loadW == 0 ? 0 : int(std::ceil(loadW / s.usablePerPsuW));
    s.loadFractionPerPsu = s.psuCount > 0 ? loadW / (s.psuCount * psuWatts) : 0;
    return s;
}

VoltageDrop voltageDrop(double loadW, double supplyV, double lengthM,
                        double sectionMm2, double resistivity) {
    VoltageDrop v;
    if (!std::isfinite(loadW) || loadW < 0 || !positiveFinite(supplyV) ||
        !std::isfinite(lengthM) || lengthM < 0 || !positiveFinite(sectionMm2) ||
        !positiveFinite(resistivity)) {
        addIssue(v.issues, Severity::Error, "bad_cable_input",
                 "load/supply/length/section out of range");
        return v;
    }
    v.currentA = loadW / supplyV;
    v.loopResistanceOhm = 2.0 * lengthM * resistivity / sectionMm2;
    v.dropV = v.currentA * v.loopResistanceOhm;
    v.dropFraction = v.dropV / supplyV;
    v.endVoltageV = supplyV - v.dropV;
    if (v.dropFraction > 0.05)
        addIssue(v.issues, Severity::Warning, "voltage_drop_high",
                 "voltage drop above 5% of supply");
    if (v.endVoltageV <= 0)
        addIssue(v.issues, Severity::Error, "voltage_collapsed",
                 "cable drop consumes the whole supply voltage");
    return v;
}
double maxCableLengthM(double loadW, double supplyV, double sectionMm2,
                       double maxDropFraction, double resistivity) {
    if (!positiveFinite(loadW) || !positiveFinite(supplyV) ||
        !positiveFinite(sectionMm2) || !finiteIn(maxDropFraction, 0.0001, 1.0) ||
        !positiveFinite(resistivity))
        return -1;
    // drop = (P/V) * 2*L*rho/A <= f*V  =>  L <= f*V^2*A / (2*P*rho)
    return maxDropFraction * supplyV * supplyV * sectionMm2 /
           (2.0 * loadW * resistivity);
}
const std::vector<double>& standardSectionsMm2() {
    static const std::vector<double> sizes = {0.5, 0.75, 1.0, 1.5, 2.5, 4.0, 6.0,
                                              10.0, 16.0, 25.0, 35.0, 50.0, 70.0, 95.0};
    return sizes;
}
std::optional<double> requiredSectionMm2(double loadW, double supplyV,
                                         double lengthM, double maxDropFraction,
                                         double resistivity) {
    if (!positiveFinite(loadW) || !positiveFinite(supplyV) ||
        !std::isfinite(lengthM) || lengthM < 0 ||
        !finiteIn(maxDropFraction, 0.0001, 1.0) || !positiveFinite(resistivity))
        return std::nullopt;
    if (lengthM == 0) return standardSectionsMm2().front();
    // A >= 2*L*rho*P / (f*V^2)
    const double needed = 2.0 * lengthM * resistivity * loadW /
                          (maxDropFraction * supplyV * supplyV);
    for (double size : standardSectionsMm2())
        if (size >= needed - 1e-12) return size;
    return std::nullopt;
}

EnergyEstimate energyUse(double watts, double hours, double tariffPerKwh,
                         double co2KgPerKwh) {
    EnergyEstimate e;
    if (!std::isfinite(watts) || watts < 0 || !std::isfinite(hours) || hours < 0 ||
        !std::isfinite(tariffPerKwh) || tariffPerKwh < 0 ||
        !std::isfinite(co2KgPerKwh) || co2KgPerKwh < 0) {
        addIssue(e.issues, Severity::Error, "bad_energy_input",
                 "watts/hours/tariff/co2 must be non-negative");
        return e;
    }
    e.kWh = watts * hours / 1000.0;
    e.cost = e.kWh * tariffPerKwh;
    e.co2Kg = e.kWh * co2KgPerKwh;
    return e;
}

std::string powerReport(const LoadTotals& totals,
                        const CircuitAssignment* assignment) {
    std::ostringstream out;
    out << "Power plan: " << totals.units << " unit(s), nameplate "
        << int(totals.nameplateMaxW + 0.5) << " W, design "
        << int(totals.designW + 0.5) << " W, typical " << int(totals.typicalW + 0.5)
        << " W, pf " << totals.weightedPowerFactor << "\n";
    if (assignment) {
        for (const auto& c : assignment->circuits)
            out << "- " << c.circuitId << ": " << int(c.designW + 0.5) << " / "
                << int(c.usableW + 0.5) << " W (" << int(c.loadFraction * 100 + 0.5)
                << "%), " << c.currentA << " A, " << c.loadIds.size() << " load(s)\n";
        for (const auto& id : assignment->unassigned)
            out << "- UNASSIGNED: " << id << "\n";
    }
    for (const auto& issue : totals.issues)
        out << "  [" << toString(issue.severity) << "] " << issue.code << ": "
            << issue.message << "\n";
    return out.str();
}
std::string circuitCsv(const CircuitAssignment& assignment) {
    std::ostringstream out;
    out << "circuit,design_w,usable_w,load_fraction,current_a,loads\n";
    for (const auto& c : assignment.circuits) {
        out << csvField(c.circuitId) << ',' << c.designW << ',' << c.usableW << ','
            << c.loadFraction << ',' << c.currentA << ',';
        std::string joined;
        for (std::size_t i = 0; i < c.loadIds.size(); ++i) {
            if (i) joined += ' ';
            joined += c.loadIds[i];
        }
        out << csvField(joined) << "\n";
    }
    return out.str();
}

} // namespace lumen::led2
