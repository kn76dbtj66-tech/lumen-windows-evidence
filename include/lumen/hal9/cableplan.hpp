#pragma once
// LUMEN hal9 -- cable inventory / allocation / cut planning (depth layer).
//
// The layer every other HAL plan silently assumes: do we physically own
// enough of the right cables, in the right lengths and connectors, in
// usable condition, with spares -- and how do we cut stock reels into the
// lengths the rig needs with least waste? Includes connector-pair
// matching (unordered ends), adapter-need detection, best-fit allocation
// of stock to demands (critical first, damaged stock excluded, worn stock
// kept off critical demands), spare-coverage ratios, first-fit-decreasing
// cut-stock packing, and single-run length-limit checks with repeater
// counts (Ethernet 100 m / USB 5 m / DMX segment 300 m heuristics).
//
// SAFETY (AGENTS.md S39 / SAFETY.md): inventory arithmetic only. Nothing
// here opens a device/socket, tests a cable, transmits, or enables output.
// Length limits are planning heuristics, not standards certification.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal9 {

enum class CableKind { Dmx, Ethernet, Power, Fibre, Usb };
[[nodiscard]] const char* cableKindName(CableKind k);
// Planning single-run limit in metres (heuristic); 0 = no modelled limit.
[[nodiscard]] double runLimitM(CableKind k);

enum class Connector { Xlr5, Xlr3, Rj45, Ethercon, True1, Powercon, UsbC, FibreLc, FibreSc };
[[nodiscard]] const char* connectorName(Connector c);
// True when the two connector families can mate via a common passive
// adapter (e.g. XLR5<->XLR3, RJ45<->etherCON, LC<->SC). Same = direct.
[[nodiscard]] bool adapterExists(Connector a, Connector b);

enum class CableCondition { Good, Worn, Damaged };
[[nodiscard]] const char* cableConditionName(CableCondition c);

struct CableStock {
    std::string id;
    CableKind kind = CableKind::Dmx;
    Connector endA = Connector::Xlr5;
    Connector endB = Connector::Xlr5;
    double lengthM = 10.0;
    int quantity = 1;
    CableCondition condition = CableCondition::Good;
    bool tested = true;
};

struct CableDemand {
    std::string id;
    CableKind kind = CableKind::Dmx;
    Connector endA = Connector::Xlr5;
    Connector endB = Connector::Xlr5;
    double minLengthM = 5.0;
    int quantity = 1;
    bool critical = false;
};

// Connector-pair match ignoring end order. `allowAdapters` permits one
// adapted end (reported via adaptersNeeded when non-null).
[[nodiscard]] bool connectorsMatch(const CableStock& stock, const CableDemand& demand,
                                   bool allowAdapters, int* adaptersNeeded = nullptr);

struct AllocationLine {
    std::string demandId;
    std::string stockId;
    int quantity = 0;
    double stockLengthM = 0.0;
    double slackM = 0.0;      // stockLength - minLength, per cable
    int adaptersNeeded = 0;   // per cable
    bool wornStock = false;
};
struct AllocationResult {
    std::vector<AllocationLine> lines;
    std::vector<std::string> unmetDemandIds;  // demand ids with any shortfall
    int demandedCables = 0;
    int allocatedCables = 0;
    int adaptersTotal = 0;
    double totalSlackM = 0.0;
    [[nodiscard]] bool fullyMet() const { return unmetDemandIds.empty(); }
};

// --- Cut-stock packing -----------------------------------------------------
struct CutPlan {
    std::vector<std::vector<double>> reels;  // cuts placed per reel
    std::vector<double> unplaced;            // cuts longer than any reel
    double wasteM = 0.0;                     // leftover across used reels
    double utilisation = 0.0;                // placed length / used reel length
};
// First-fit decreasing over identical reels of `reelLengthM`; `kerfM` is
// consumed per cut (blade/connector allowance). Deterministic.
[[nodiscard]] CutPlan planCuts(const std::vector<double>& cutsM, double reelLengthM,
                               double kerfM = 0.0);

// --- Single-run length check ----------------------------------------------
struct RunEvaluation {
    double limitM = 0.0;
    bool withinLimit = true;
    int repeatersNeeded = 0;  // extra segments to stay within the limit
    std::vector<hal2::Issue> issues;
};
[[nodiscard]] RunEvaluation evaluateRun(CableKind kind, double lengthM);

class CablePlan {
public:
    bool addStock(const CableStock& stock, std::string* error = nullptr);
    bool addDemand(const CableDemand& demand, std::string* error = nullptr);
    bool removeStock(const std::string& id);
    bool removeDemand(const std::string& id);
    [[nodiscard]] const std::vector<CableStock>& stock() const { return stock_; }
    [[nodiscard]] const std::vector<CableDemand>& demands() const { return demands_; }

    // Best-fit allocation (shortest sufficient cable first; critical
    // demands first, ties by id). Damaged stock never allocated; worn
    // stock only to non-critical demands. Does not mutate the plan.
    [[nodiscard]] AllocationResult allocate(bool allowAdapters = true) const;
    // Decrement stock quantities by an allocation; returns cables removed.
    int applyAllocation(const AllocationResult& result);
    // Spare ratio per kind after allocation: (usable stock - allocated) /
    // max(1, allocated). nullopt when nothing of that kind is allocated.
    [[nodiscard]] std::optional<double> spareRatio(CableKind kind,
                                                   bool allowAdapters = true) const;
    [[nodiscard]] int usableCables(CableKind kind) const;  // good+worn, qty summed

    [[nodiscard]] std::vector<hal2::Issue> validate(bool allowAdapters = true) const;
    [[nodiscard]] std::string summary(bool allowAdapters = true) const;
    [[nodiscard]] std::string toCsv() const;

private:
    std::vector<CableStock> stock_;
    std::vector<CableDemand> demands_;
};

}  // namespace lumen::hal9
