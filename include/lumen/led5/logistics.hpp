#pragma once
// Fleet & show logistics: asset registry validation, depreciation/TCO,
// booking conflicts (per-serial and per-model pool), flight-case packing,
// truck-load/trip planning and staged firmware-rollout waves.
// Planning arithmetic only (demo mode); dates are epoch days supplied by
// the caller so results are deterministic and timezone-free.
#include "lumen/led5/common.hpp"

namespace lumen::led5 {

// ------------------------------------------------------------------- assets
enum class AssetStatus { Available, Deployed, Maintenance, Retired, Lost };
const char* toString(AssetStatus s);
struct Asset {
    std::string serial;
    std::string model;
    std::string batch;
    AssetStatus status = AssetStatus::Available;
    double purchaseCost = 0.0;      // currency units
    std::int64_t purchaseDay = 0;   // epoch day
    std::int64_t warrantyEndDay = 0;
    double hoursUsed = 0.0;
    double maintenanceCostTotal = 0.0;
    std::string location;
};
IssueList validateRegistry(const std::vector<Asset>& assets);
struct FleetSummary {
    std::size_t total = 0;
    std::size_t available = 0, deployed = 0, maintenance = 0, retired = 0,
                lost = 0;
    double purchaseValue = 0.0;  // sum over non-lost assets
    std::vector<std::string> warrantyExpiringSoon;  // serials, input order
};
FleetSummary summarizeFleet(const std::vector<Asset>& assets,
                            std::int64_t todayDay, std::int64_t withinDays = 90);

enum class Depreciation { StraightLine, DecliningBalance };
// Book value at `atDay`. Straight-line reaches `residualPct` of cost at
// end of `lifeYears` and stays there; declining-balance decays by
// `decliningRatePct`/yr, floored at the residual. Invalid input -> cost
// clamped at >= 0 (never NaN/negative).
double bookValue(const Asset& a, std::int64_t atDay, double lifeYears,
                 double residualPct = 10.0,
                 Depreciation method = Depreciation::StraightLine,
                 double decliningRatePct = 25.0);
// (purchase + maintenance) / hours; nullopt when hours <= 0.
std::optional<double> costPerHour(const Asset& a);
struct ReplacementCandidate {
    std::string serial;
    std::string reason;  // age / hours / warranty / status
    double bookValue = 0.0;
};
// Assets past age/hours thresholds or out of warranty (retired/lost
// excluded), worst-first by hoursUsed then age. Deterministic.
std::vector<ReplacementCandidate> replacementCandidates(
    const std::vector<Asset>& assets, std::int64_t todayDay, double maxAgeYears,
    double maxHours, double lifeYears = 7.0);

// ----------------------------------------------------------------- bookings
struct Booking {
    std::string id;
    std::string serial;  // set for a specific unit...
    std::string model;   // ...or model + quantity for a pool booking
    int quantity = 1;
    std::int64_t startDay = 0;  // inclusive
    std::int64_t endDay = 0;    // inclusive
    std::string showId;
};
struct BookingConflict {
    std::string kind;  // "serial-overlap" | "pool-overbooked"
    std::string subject;  // serial or model
    std::vector<std::string> bookingIds;  // sorted
    std::int64_t fromDay = 0, toDay = 0;  // overlapping span
    int peakDemand = 0;                   // pool only
    int poolSize = 0;                     // pool only
};
struct BookingReport {
    std::vector<BookingConflict> conflicts;
    IssueList issues;  // malformed bookings (bad span, unknown serial/model)
    bool ok() const { return conflicts.empty() && !hasErrors(issues); }
};
// Pool size = assets of the model that are Available/Deployed (not
// maintenance/retired/lost). Serial bookings also consume pool capacity
// for their asset's model.
BookingReport checkBookings(const std::vector<Asset>& assets,
                            const std::vector<Booking>& bookings);

// ------------------------------------------------------------------- packing
struct PackItem {
    std::string id;
    double wM = 0.5, hM = 0.5, dM = 0.1;
    double kg = 8.0;
    bool stackable = true;
};
struct CaseSpec {
    double innerWM = 0.6, innerHM = 0.6, innerDM = 0.6;
    double maxKg = 60.0;    // contents only (tare added for gross)
    double tareKg = 12.0;
    int maxItems = 0;       // 0 = unlimited
};
struct PackedCase {
    std::vector<std::string> itemIds;
    double contentsKg = 0.0;
    double grossKg = 0.0;
    double volumeFillPct = 0.0;
};
struct PackPlan {
    std::vector<PackedCase> cases;
    std::vector<std::string> unplaced;  // too big/heavy for any case
    double totalGrossKg = 0.0;
    IssueList issues;
};
// First-fit-decreasing by volume; an item fits a case when some axis
// permutation of its dims fits the inner dims, weight and count allow.
// This is a volume/weight plan, not a 3D nesting proof -- flagged in the
// report text. Input order is preserved in `unplaced`.
PackPlan packCases(const std::vector<PackItem>& items, const CaseSpec& spec);

struct TruckSpec {
    double maxKg = 1000.0;
    double volumeM3 = 12.0;
    double lengthM = 4.2, widthM = 2.0, heightM = 2.1;  // 0 = ignore fit
};
struct TruckPlan {
    double totalKg = 0.0;
    double totalVolumeM3 = 0.0;
    double weightUtilisation = 0.0;  // per trip, 0..>1 before splitting
    double volumeUtilisation = 0.0;
    int tripsNeeded = 0;             // ceil of the binding constraint
    std::vector<std::string> loadOrder;  // heaviest first (load first)
    std::vector<std::string> oversize;   // exceeds a truck dimension
    IssueList issues;
};
// Items here are cases/crates with outer dims. `tripsNeeded` assumes the
// load splits freely across identical trips (advisory).
TruckPlan planTruck(const std::vector<PackItem>& crates, const TruckSpec& spec);

// ------------------------------------------------------------------ firmware
// "1.2.3" style versions; missing components are 0. nullopt if malformed.
std::optional<std::vector<int>> parseVersion(const std::string& v);
// -1 / 0 / +1, or nullopt when either side is malformed.
std::optional<int> compareVersions(const std::string& a, const std::string& b);
struct FirmwareDevice {
    std::string id;
    std::string currentVersion;
    AssetStatus status = AssetStatus::Available;
};
struct RolloutWave {
    int wave = 0;  // 0 = canary
    std::vector<std::string> deviceIds;
    double estimatedMinutes = 0.0;
};
struct RolloutPlan {
    std::vector<RolloutWave> waves;
    std::vector<std::string> alreadyCurrent;
    std::vector<std::string> skipped;  // maintenance/retired/lost/malformed
    double totalMinutes = 0.0;         // waves run sequentially
    IssueList issues;
};
// Canary wave first (ceil of canaryPct, at least 1 when any device is
// eligible), then batches of `batchSize`. Devices update in parallel
// across `parallelStations` stations within a wave. Downgrades are
// planned but flagged as warnings.
RolloutPlan planFirmwareRollout(const std::vector<FirmwareDevice>& devices,
                                const std::string& targetVersion,
                                double canaryPct = 10.0, int batchSize = 16,
                                double minutesPerDevice = 6.0,
                                int parallelStations = 4);

// ------------------------------------------------------------------- export
std::string fleetToCsv(const std::vector<Asset>& assets, std::int64_t todayDay,
                       double lifeYears = 7.0);
std::string packPlanToCsv(const PackPlan& p);
std::string logisticsReportText(const FleetSummary& fleet,
                                const BookingReport& bookings,
                                const PackPlan& pack, const TruckPlan& truck);
// AI hook (read/suggest/explain only).
std::string explainLogistics(const FleetSummary& fleet,
                             const BookingReport& bookings,
                             const TruckPlan& truck);

}  // namespace lumen::led5
