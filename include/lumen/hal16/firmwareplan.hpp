#pragma once
// LUMEN hal16 -- firmware update rollout planning.
//
// hal6 tracked the adapter fleet lifecycle; this module plans the
// afternoon someone actually updates it: which device groups move to
// which version (upgrade / already-current / downgrade), transfer
// time from package size and link throughput with parallel devices,
// batching and a pilot group, and whether backup / rollback /
// bench-test safety nets exist before the window opens.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): planning only. Nothing here
// flashes firmware, reboots a device, opens a device/socket,
// transmits DMX/RF/network traffic, or enables output. Throughput
// figures are operator estimates, not a measured link. An unknown
// version, package size, throughput or window never passes silently,
// and a downgrade is never treated as an upgrade.
#include <string>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal16 {

// Parse a dotted numeric version ("1.10.2" -> {1,10,2}). Empty,
// non-numeric, negative or empty-component versions -> empty vector.
[[nodiscard]] std::vector<int> parseVersion(const std::string& version);
// -1 / 0 / 1 as a is older / equal / newer than b; missing components
// count as 0 ("1.2" == "1.2.0"). Either side invalid -> -2.
[[nodiscard]] int compareVersions(const std::string& a, const std::string& b);
// Transfer time: packageMB*8/throughputMbps seconds per device,
// devices done `parallel` at a time, in minutes. Invalid -> 0.
[[nodiscard]] double updateTimeMin(double packageMB, double throughputMbps,
                                   int devices, int parallel = 1);
// Batches of batchSize to cover `devices`: ceil, at least 1 for a
// positive count. Invalid -> 0.
[[nodiscard]] int rolloutBatches(int devices, int batchSize);
// Success rate percent. Invalid (attempted <= 0, succeeded outside
// [0, attempted]) -> 0.
[[nodiscard]] double successRatePercent(int succeeded, int attempted);

struct FirmwareGroup {
    std::string id;
    std::string model;            // free text, may be empty
    int devices = 0;
    std::string currentVersion;   // empty = unknown (never passes)
    std::string targetVersion;    // empty = unknown
    double packageMB = 0.0;       // per device, 0 = unknown
    bool critical = false;        // show stops if the update bricks it
    bool backupAvailable = false; // config/show backup taken
    bool rollbackAvailable = false;  // previous firmware kept
    bool benchTested = false;     // target tried on a spare first
};

struct RolloutSpec {
    std::string id;
    double windowMin = 0.0;        // maintenance window, 0 = unknown
    double throughputMbps = 0.0;   // effective link rate, 0 = unknown
    int parallelDevices = 1;
    int batchSize = 0;             // devices per batch, 0 = unstated
    int pilotDevices = 0;          // updated first, then observed
    bool requireBackup = true;
    bool requireRollback = true;
    bool requireBenchTest = true;
};

enum class FirmwareVerdict { Ready, Tight, Risky, Blocked };
[[nodiscard]] const char* firmwareVerdictName(FirmwareVerdict v);

struct FirmwareEvaluation {
    int totalDevices = 0;
    int devicesToUpdate = 0;    // target strictly newer
    int devicesCurrent = 0;     // target == current
    int devicesDowngrade = 0;   // target older (never an upgrade)
    int batches = 0;            // 0 = batch size unstated
    double estimatedMinutes = 0.0;
    double windowFraction = 0.0;  // estimated / window, 0 = unknown
    std::string largestGroupId;   // most devices to update
    FirmwareVerdict verdict = FirmwareVerdict::Ready;
    std::vector<hal2::Issue> issues;
};

class FirmwarePlan {
public:
    void setSpec(const RolloutSpec& spec) { spec_ = spec; }
    [[nodiscard]] const RolloutSpec& spec() const { return spec_; }

    bool addGroup(const FirmwareGroup& group, std::string* error = nullptr);
    bool removeGroup(const std::string& id);
    [[nodiscard]] const std::vector<FirmwareGroup>& groups() const { return groups_; }
    [[nodiscard]] const FirmwareGroup* findGroup(const std::string& id) const;

    [[nodiscard]] FirmwareEvaluation evaluate() const;
    // Transfer minutes for one group under this plan, 0 = unknown.
    [[nodiscard]] double groupMinutes(const FirmwareGroup& group) const;

    // What-ifs (copies): longer window, more parallel devices, a
    // pilot group, safety nets in place everywhere, drop a group.
    [[nodiscard]] FirmwarePlan withWindowMin(double windowMin) const;
    [[nodiscard]] FirmwarePlan withParallelDevices(int parallel) const;
    [[nodiscard]] FirmwarePlan withPilotDevices(int pilot) const;
    [[nodiscard]] FirmwarePlan withSafetyNets() const;
    [[nodiscard]] FirmwarePlan withoutGroup(const std::string& id) const;

    [[nodiscard]] std::vector<hal2::Issue> validate() const;
    [[nodiscard]] std::string summary() const;
    [[nodiscard]] std::string toCsv() const;

private:
    RolloutSpec spec_;
    std::vector<FirmwareGroup> groups_;
};

}  // namespace lumen::hal16
