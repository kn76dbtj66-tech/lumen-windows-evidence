#pragma once
// LUMEN hal16 -- UPS / ride-through planning for show-critical loads.
//
// hal9 planned mains power and hal14 the generator; the console,
// network nodes and intercom base still have to survive the gap
// between a mains dip and the generator taking load. This module
// plans that bridge: load vs rated W/VA (incl. power factor),
// battery runtime at full load and after shedding non-critical
// loads, battery size a required autonomy actually needs, recharge
// time before the next show, and N+1 unit redundancy.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): arithmetic only. Nothing here
// switches a UPS, sheds a load, opens a device/socket, transmits
// DMX/RF/network traffic, or enables output. Efficiency, usable-
// fraction and power-factor figures are labelled planning
// heuristics, not a UPS manufacturer's runtime chart. An unknown
// rating, battery or load never passes silently.
#include <string>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal16 {

// Load as a fraction of rated watts. Invalid -> 0.
[[nodiscard]] double upsLoadFraction(double loadW, double ratedW);
// Apparent power: loadW / powerFactor, power factor in (0,1].
// Invalid -> 0.
[[nodiscard]] double apparentPowerVA(double loadW, double powerFactor = 0.90);
// Runtime: batteryWh * efficiency * usableFraction / loadW, minutes.
// Efficiency/usable in (0,1]. Invalid -> 0.
[[nodiscard]] double upsRuntimeMin(double batteryWh, double loadW,
                                   double efficiency = 0.90,
                                   double usableFraction = 0.80);
// Battery a required autonomy needs (inverse of upsRuntimeMin):
// loadW * (minutes/60) / (efficiency*usableFraction). Invalid -> 0.
[[nodiscard]] double requiredBatteryWh(double loadW, double minutes,
                                       double efficiency = 0.90,
                                       double usableFraction = 0.80);
// Recharge time: batteryWh / (chargerW * efficiency), hours.
// Invalid -> 0.
[[nodiscard]] double upsRechargeTimeH(double batteryWh, double chargerW,
                                      double efficiency = 0.90);

struct UpsLoad {
    std::string id;
    double loadW = 0.0;       // 0 = unknown (never passes silently)
    bool critical = false;    // show stops without it (console, nodes)
    bool sheddable = false;   // may be dropped to extend autonomy
};

struct UpsSpec {
    std::string id;
    double ratedWPerUnit = 0.0;   // 0 = unknown
    double ratedVAPerUnit = 0.0;  // 0 = unknown
    int units = 1;
    bool nPlusOne = false;        // one unit may fail/be serviced
    double batteryWh = 0.0;       // total nameplate, 0 = unknown
    double efficiency = 0.90;     // inverter efficiency heuristic
    double usableFraction = 0.80; // depth-of-discharge allowance
    double powerFactor = 0.90;
    double requiredRuntimeMin = 0.0;  // autonomy needed, 0 = unknown
    double chargerW = 0.0;            // 0 = unknown
    double rechargeWindowH = 0.0;     // before next show, 0 = unknown
};

enum class UpsVerdict { Ready, Tight, Short, Critical };
[[nodiscard]] const char* upsVerdictName(UpsVerdict v);

struct UpsEvaluation {
    double totalLoadW = 0.0;
    double criticalLoadW = 0.0;
    double sheddableLoadW = 0.0;
    double effectiveRatedW = 0.0;   // after N+1 unit loss
    double effectiveRatedVA = 0.0;
    double loadFraction = 0.0;      // vs effective rated W
    double apparentVA = 0.0;
    double runtimeMin = 0.0;          // at full load
    double criticalRuntimeMin = 0.0;  // critical loads only, post-shed
    double requiredBatteryWh = 0.0;   // for required autonomy at full load
    double rechargeTimeH = 0.0;
    int loads = 0;
    UpsVerdict verdict = UpsVerdict::Ready;
    std::vector<hal2::Issue> issues;
};

class UpsPlan {
public:
    void setUps(const UpsSpec& ups) { ups_ = ups; }
    [[nodiscard]] const UpsSpec& ups() const { return ups_; }

    bool addLoad(const UpsLoad& load, std::string* error = nullptr);
    bool removeLoad(const std::string& id);
    [[nodiscard]] const std::vector<UpsLoad>& loads() const { return loads_; }
    [[nodiscard]] const UpsLoad* findLoad(const std::string& id) const;

    [[nodiscard]] UpsEvaluation evaluate() const;

    // What-ifs (copies): add a UPS unit, add battery, shed every
    // sheddable load now, or demand a longer autonomy.
    [[nodiscard]] UpsPlan withExtraUnit() const;
    [[nodiscard]] UpsPlan withExtraBatteryWh(double extraWh) const;
    [[nodiscard]] UpsPlan shedNonCritical() const;
    [[nodiscard]] UpsPlan withRequiredRuntimeMin(double minutes) const;

    [[nodiscard]] std::vector<hal2::Issue> validate() const;
    [[nodiscard]] std::string summary() const;
    [[nodiscard]] std::string toCsv() const;

private:
    UpsSpec ups_;
    std::vector<UpsLoad> loads_;
};

}  // namespace lumen::hal16
