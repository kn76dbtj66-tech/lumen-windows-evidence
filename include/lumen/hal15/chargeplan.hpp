#pragma once
// LUMEN hal15 -- battery pack / charger fleet planning.
//
// Wireless DMX receivers, intercom beltpacks, headsets and work lights
// run on swappable packs; hal8 planned the RF link, not whether a charged
// pack exists at hour three. This module plans the fleet: usable energy
// after ageing and cold derating, runtime against a reserve, packs per
// position to cover the show with swaps, charger slots to turn the used
// packs around in the available window, and spare headroom for critical
// positions.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): arithmetic only. Nothing here
// charges, discharges or swaps a battery, opens a device/socket,
// transmits DMX/RF/network traffic, or enables output. Derating, taper
// and runtime figures are labelled planning heuristics, not a battery
// manufacturer's rating or a safety assessment of damaged packs. An
// unknown pack capacity or load never passes silently.
#include <string>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal15 {

// Cold derating factor (planning heuristic): 1.0 at/above 15 C, losing
// 1.2%/degC below that, floored at 0.50. Non-finite -> 0 (no plan).
[[nodiscard]] double batteryTempFactor(double ambientC);
// Usable energy: nominalWh * healthFraction * tempFactor. Health
// outside (0,1] or nominal <= 0 -> 0.
[[nodiscard]] double usableCapacityWh(double nominalWh, double healthFraction,
                                      double ambientC = 20.0);
// Runtime keeping a reserve fraction untouched:
// usableWh * (1-reserve) / loadW. Invalid -> 0.
[[nodiscard]] double packRuntimeH(double usableWh, double loadW,
                                  double reserveFraction = 0.20);
// Charge time from a starting fraction, with a 1.15 taper allowance for
// the constant-voltage tail: Wh*(1-from)*1.15 / (chargerW*efficiency).
// Invalid -> 0; already full -> 0.
[[nodiscard]] double chargeTimeH(double nominalWh, double chargerW,
                                 double efficiency = 0.85,
                                 double fromFraction = 0.20);
// Packs one position consumes over a show: ceil(showH / runtimeH),
// at least 1. Invalid runtime -> 0 (unplannable, never 1).
[[nodiscard]] int packsPerPosition(double showHours, double runtimeH);
// Charger slots to recharge `packs` inside a window:
// ceil(packs * chargeTime / window). Invalid -> 0.
[[nodiscard]] int chargerSlotsNeeded(int packs, double chargeTimeHours,
                                     double windowHours);
// Energy a group draws over the show: positions * loadW * showH (Wh).
[[nodiscard]] double showEnergyWh(int positions, double loadW, double showHours);

struct ChargeGroup {
    std::string id;
    int positions = 0;          // devices running simultaneously
    int packsAvailable = 0;     // packs owned for this group
    double nominalWh = 0.0;     // per pack, 0 = unknown (never passes)
    double loadW = 0.0;         // per position, 0 = unknown
    double healthFraction = 1.0;  // aged capacity vs new, (0,1]
    int chargerSlots = 0;
    double chargerW = 0.0;      // per slot, 0 = unknown
    bool critical = false;      // show stops without it (intercom, RF DMX)
};

struct ShowSpec {
    std::string id;
    double showHours = 0.0;          // 0 = unknown show length
    double ambientC = 20.0;
    double reserveFraction = 0.20;   // never planned to be spent
    double turnaroundWindowH = 0.0;  // to recharge before next show, 0 = unknown
    double chargeEfficiency = 0.85;
};

enum class ChargeVerdict { Ready, Tight, Short, Critical };
[[nodiscard]] const char* chargeVerdictName(ChargeVerdict v);

struct ChargeEvaluation {
    double tempFactor = 0.0;
    double worstRuntimeH = 0.0;      // shortest group runtime, 0 = none known
    std::string worstGroupId;
    int totalPositions = 0;
    int totalPacksRequired = 0;      // incl. swaps, excl. spares
    int totalPacksAvailable = 0;
    int totalChargerSlotsRequired = 0;
    int totalChargerSlots = 0;
    double totalShowEnergyWh = 0.0;
    ChargeVerdict verdict = ChargeVerdict::Ready;
    std::vector<hal2::Issue> issues;
};

class ChargePlan {
public:
    void setShow(const ShowSpec& show) { show_ = show; }
    [[nodiscard]] const ShowSpec& show() const { return show_; }

    bool addGroup(const ChargeGroup& group, std::string* error = nullptr);
    bool removeGroup(const std::string& id);
    [[nodiscard]] const std::vector<ChargeGroup>& groups() const { return groups_; }
    [[nodiscard]] const ChargeGroup* findGroup(const std::string& id) const;

    [[nodiscard]] ChargeEvaluation evaluate() const;
    // Runtime of one group under this plan's show conditions, 0 = unknown.
    [[nodiscard]] double groupRuntimeH(const ChargeGroup& group) const;

    // What-ifs (copies): add packs to one group, add charger slots to
    // every group, or re-plan for a longer/shorter show.
    [[nodiscard]] ChargePlan withExtraPacks(const std::string& id, int extra) const;
    [[nodiscard]] ChargePlan withExtraChargerSlots(int extraPerGroup) const;
    [[nodiscard]] ChargePlan withShowHours(double showHours) const;

    [[nodiscard]] std::vector<hal2::Issue> validate() const;
    [[nodiscard]] std::string summary() const;
    [[nodiscard]] std::string toCsv() const;

private:
    ShowSpec show_;
    std::vector<ChargeGroup> groups_;
};

}  // namespace lumen::hal15
