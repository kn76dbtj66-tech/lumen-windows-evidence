// LUMEN hal16 firmware rollout planning -- see firmwareplan.hpp.
// Planning only: nothing is flashed, rebooted or transmitted here.
#include "lumen/hal16/firmwareplan.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::hal16 {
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
    std::snprintf(buf, sizeof(buf), "%.0f %s", v, unit);
    return buf;
}

}  // namespace

std::vector<int> parseVersion(const std::string& version) {
    std::vector<int> parts;
    if (version.empty()) return parts;
    std::size_t start = 0;
    while (start <= version.size()) {
        const std::size_t dot = version.find('.', start);
        const std::string piece = version.substr(
            start, dot == std::string::npos ? std::string::npos : dot - start);
        if (piece.empty() || piece.size() > 9) return {};
        long value = 0;
        for (char c : piece) {
            if (c < '0' || c > '9') return {};
            value = value * 10 + (c - '0');
        }
        parts.push_back(static_cast<int>(value));
        if (dot == std::string::npos) break;
        start = dot + 1;
        if (start > version.size()) return {};
    }
    return parts;
}

int compareVersions(const std::string& a, const std::string& b) {
    const std::vector<int> va = parseVersion(a);
    const std::vector<int> vb = parseVersion(b);
    if (va.empty() || vb.empty()) return -2;
    const std::size_t n = std::max(va.size(), vb.size());
    for (std::size_t i = 0; i < n; ++i) {
        const int x = i < va.size() ? va[i] : 0;
        const int y = i < vb.size() ? vb[i] : 0;
        if (x != y) return x < y ? -1 : 1;
    }
    return 0;
}

double updateTimeMin(double packageMB, double throughputMbps, int devices,
                     int parallel) {
    if (!positive(packageMB) || !positive(throughputMbps) || devices < 1 ||
        parallel < 1)
        return 0.0;
    const int rounds = (devices + parallel - 1) / parallel;
    return packageMB * 8.0 / throughputMbps * rounds / 60.0;
}

int rolloutBatches(int devices, int batchSize) {
    if (devices < 1 || batchSize < 1) return 0;
    return (devices + batchSize - 1) / batchSize;
}

double successRatePercent(int succeeded, int attempted) {
    if (attempted < 1 || succeeded < 0 || succeeded > attempted) return 0.0;
    return 100.0 * succeeded / attempted;
}

const char* firmwareVerdictName(FirmwareVerdict v) {
    switch (v) {
        case FirmwareVerdict::Ready: return "ready";
        case FirmwareVerdict::Tight: return "tight";
        case FirmwareVerdict::Risky: return "risky";
        case FirmwareVerdict::Blocked: return "blocked";
    }
    return "unknown";
}

bool FirmwarePlan::addGroup(const FirmwareGroup& group, std::string* error) {
    auto fail = [&](const char* msg) {
        if (error) *error = msg;
        return false;
    };
    if (!hal2::isValidId(group.id)) return fail("invalid group id");
    if (findGroup(group.id)) return fail("duplicate group id");
    if (group.devices < 0 || !finite(group.packageMB) || group.packageMB < 0.0)
        return fail("invalid group figures");
    groups_.push_back(group);
    return true;
}

bool FirmwarePlan::removeGroup(const std::string& id) {
    const auto it = std::remove_if(groups_.begin(), groups_.end(),
                                   [&](const FirmwareGroup& g) { return g.id == id; });
    if (it == groups_.end()) return false;
    groups_.erase(it, groups_.end());
    return true;
}

const FirmwareGroup* FirmwarePlan::findGroup(const std::string& id) const {
    for (const auto& g : groups_)
        if (g.id == id) return &g;
    return nullptr;
}

double FirmwarePlan::groupMinutes(const FirmwareGroup& group) const {
    return updateTimeMin(group.packageMB, spec_.throughputMbps, group.devices,
                         spec_.parallelDevices);
}

FirmwareEvaluation FirmwarePlan::evaluate() const {
    FirmwareEvaluation ev;
    if (groups_.empty())
        addIssue(ev.issues, hal2::Severity::Error, "fw.no-groups",
                 "no device groups in the rollout");
    if (spec_.windowMin <= 0.0)
        addIssue(ev.issues, hal2::Severity::Error, "fw.window-unknown",
                 "maintenance window unknown: fit unproven");
    if (spec_.throughputMbps <= 0.0)
        addIssue(ev.issues, hal2::Severity::Error, "fw.throughput-unknown",
                 "link throughput unknown: transfer time unproven");
    if (spec_.parallelDevices < 1)
        addIssue(ev.issues, hal2::Severity::Error, "fw.parallel-invalid",
                 "parallel device count below 1");

    int largestUpdating = 0;
    for (const auto& g : groups_) {
        ev.totalDevices += g.devices;
        const int cmp = compareVersions(g.targetVersion, g.currentVersion);
        if (g.devices == 0) {
            addIssue(ev.issues, hal2::Severity::Warning, "fw.empty-group",
                     "group has no devices", g.id);
            continue;
        }
        if (cmp == -2) {
            addIssue(ev.issues, hal2::Severity::Error, "fw.version-invalid",
                     "current/target version missing or not dotted-numeric",
                     g.id);
            continue;
        }
        if (cmp == 0) {
            ev.devicesCurrent += g.devices;
            addIssue(ev.issues, hal2::Severity::Info, "fw.already-current",
                     "group already on the target version", g.id);
            continue;
        }
        if (cmp < 0) {
            ev.devicesDowngrade += g.devices;
            addIssue(ev.issues,
                     g.critical ? hal2::Severity::Error : hal2::Severity::Warning,
                     "fw.downgrade",
                     "target " + g.targetVersion + " is older than current " +
                         g.currentVersion + ": a downgrade, not an upgrade",
                     g.id);
        } else {
            ev.devicesToUpdate += g.devices;
            if (g.devices > largestUpdating) {
                largestUpdating = g.devices;
                ev.largestGroupId = g.id;
            }
        }
        // Safety nets apply to anything that will be flashed, either way.
        if (g.packageMB <= 0.0)
            addIssue(ev.issues, hal2::Severity::Error, "fw.package-unknown",
                     "firmware package size unknown", g.id);
        else
            ev.estimatedMinutes += groupMinutes(g);
        if (!g.backupAvailable)
            addIssue(ev.issues,
                     spec_.requireBackup ? hal2::Severity::Error
                                         : hal2::Severity::Warning,
                     "fw.no-backup", "no config/show backup before flashing",
                     g.id);
        if (!g.rollbackAvailable)
            addIssue(ev.issues,
                     spec_.requireRollback ? hal2::Severity::Error
                                           : hal2::Severity::Warning,
                     "fw.no-rollback", "previous firmware not kept for rollback",
                     g.id);
        if (!g.benchTested)
            addIssue(ev.issues,
                     (spec_.requireBenchTest && g.critical)
                         ? hal2::Severity::Error
                         : hal2::Severity::Warning,
                     "fw.untested", "target version not bench-tested on a spare",
                     g.id);
    }

    const int flashing = ev.devicesToUpdate + ev.devicesDowngrade;
    ev.batches = rolloutBatches(flashing, spec_.batchSize);
    if (flashing > 0 && spec_.batchSize < 1)
        addIssue(ev.issues, hal2::Severity::Warning, "fw.batch-unstated",
                 "batch size unstated: whole fleet would flash at once");
    if (flashing > 20 && spec_.pilotDevices < 1)
        addIssue(ev.issues, hal2::Severity::Warning, "fw.no-pilot",
                 "over 20 devices and no pilot group planned");
    if (spec_.pilotDevices > flashing && flashing > 0)
        addIssue(ev.issues, hal2::Severity::Warning, "fw.pilot-too-big",
                 "pilot group larger than the fleet being flashed");

    if (positive(spec_.windowMin) && ev.estimatedMinutes > 0.0) {
        ev.windowFraction = ev.estimatedMinutes / spec_.windowMin;
        if (ev.estimatedMinutes > spec_.windowMin)
            addIssue(ev.issues, hal2::Severity::Error, "fw.window-short",
                     "estimated " + num(ev.estimatedMinutes, "min") +
                         " exceeds window " + num(spec_.windowMin, "min"));
        else if (ev.windowFraction > 0.80)
            addIssue(ev.issues, hal2::Severity::Warning, "fw.window-tight",
                     "estimate uses over 80% of the window: no room for a "
                     "failed device");
    }

    bool hasError = false, hasWarning = false, blocked = false, risky = false;
    for (const auto& i : ev.issues) {
        if (i.severity == hal2::Severity::Error) hasError = true;
        if (i.severity == hal2::Severity::Warning) hasWarning = true;
        if (i.code == "fw.no-groups" || i.code == "fw.window-unknown" ||
            i.code == "fw.throughput-unknown" || i.code == "fw.version-invalid" ||
            i.code == "fw.package-unknown" || i.code == "fw.window-short" ||
            i.code == "fw.parallel-invalid" ||
            (i.severity == hal2::Severity::Error &&
             (i.code == "fw.no-backup" || i.code == "fw.no-rollback" ||
              i.code == "fw.untested" || i.code == "fw.downgrade")))
            blocked = true;
        if (i.code == "fw.downgrade" || i.code == "fw.no-pilot" ||
            i.code == "fw.untested" || i.code == "fw.no-backup" ||
            i.code == "fw.no-rollback")
            risky = true;
    }
    ev.verdict = blocked ? FirmwareVerdict::Blocked
                 : risky ? FirmwareVerdict::Risky
                 : (hasError || hasWarning) ? FirmwareVerdict::Tight
                                            : FirmwareVerdict::Ready;
    return ev;
}

FirmwarePlan FirmwarePlan::withWindowMin(double windowMin) const {
    FirmwarePlan copy = *this;
    copy.spec_.windowMin = windowMin;
    return copy;
}

FirmwarePlan FirmwarePlan::withParallelDevices(int parallel) const {
    FirmwarePlan copy = *this;
    copy.spec_.parallelDevices = parallel;
    return copy;
}

FirmwarePlan FirmwarePlan::withPilotDevices(int pilot) const {
    FirmwarePlan copy = *this;
    copy.spec_.pilotDevices = pilot;
    return copy;
}

FirmwarePlan FirmwarePlan::withSafetyNets() const {
    FirmwarePlan copy = *this;
    for (auto& g : copy.groups_) {
        g.backupAvailable = true;
        g.rollbackAvailable = true;
        g.benchTested = true;
    }
    return copy;
}

FirmwarePlan FirmwarePlan::withoutGroup(const std::string& id) const {
    FirmwarePlan copy = *this;
    copy.removeGroup(id);
    return copy;
}

std::vector<hal2::Issue> FirmwarePlan::validate() const {
    return evaluate().issues;
}

std::string FirmwarePlan::summary() const {
    const FirmwareEvaluation ev = evaluate();
    char buf[320];
    std::snprintf(buf, sizeof(buf),
                  "firmware plan %s: %s, %d devices (%d update, %d current, "
                  "%d downgrade), est %.0f min of %.0f min window, %zu issues",
                  spec_.id.empty() ? "(unnamed)" : spec_.id.c_str(),
                  firmwareVerdictName(ev.verdict), ev.totalDevices,
                  ev.devicesToUpdate, ev.devicesCurrent, ev.devicesDowngrade,
                  ev.estimatedMinutes, spec_.windowMin, ev.issues.size());
    return buf;
}

std::string FirmwarePlan::toCsv() const {
    std::string out =
        "group,devices,current,target,package_mb,minutes,critical\n";
    char buf[256];
    for (const auto& g : groups_) {
        std::snprintf(buf, sizeof(buf), "%s,%d,%s,%s,%.0f,%.1f,%d\n",
                      g.id.c_str(), g.devices, g.currentVersion.c_str(),
                      g.targetVersion.c_str(), g.packageMB, groupMinutes(g),
                      g.critical ? 1 : 0);
        out += buf;
    }
    return out;
}

}  // namespace lumen::hal16
