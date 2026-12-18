#pragma once
// LUMEN hal4 -- fleet diagnostics report + support bundle.
//
// Aggregates per-adapter assessments (diagnostics.hpp), descriptor checks
// and failover decisions (failover.hpp) into one operator/AI-readable
// report: fleet health, worst adapters first, prioritized recommendations
// (suggest-only AI hooks: read/suggest/explain, never apply), and
// text/Markdown/CSV/JSON exports. The support-bundle export can redact
// serial numbers, IP addresses and device paths so a report can be shared
// for help without leaking rig-identifying details.
//
// SAFETY: report generation only. Nothing here transmits, enables output,
// or mutates adapter state. Recommendations are advisory text; applying
// any of them stays an explicit operator action.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "lumen/hal/hal.hpp"
#include "lumen/hal2/common.hpp"
#include "lumen/hal4/diagnostics.hpp"
#include "lumen/hal4/failover.hpp"

namespace lumen::hal4 {

struct AdapterReportInput {
    hal::DeviceDescriptor descriptor;
    Assessment assessment;
    std::vector<hal2::Issue> descriptorIssues;  // empty => computed for you
};

struct Recommendation {
    int priority = 0;                       // higher = act first
    hal2::Severity severity = hal2::Severity::Warning;
    std::string code;                       // stable machine code
    std::string adapterId;                  // empty = fleet/universe level
    int logicalUniverse = 0;                // 0 = not universe-specific
    std::string action;                     // operator-facing next step
    bool operator==(const Recommendation&) const = default;
};

struct FleetReport {
    std::int64_t atMs = 0;
    HealthState fleetState = HealthState::Unknown;  // worst adapter wins
    double fleetScore = 0.0;                // mean of known scores; 0 if none
    std::size_t adapters = 0;
    std::size_t connected = 0;
    std::size_t outputEnabled = 0;
    std::size_t healthy = 0, degraded = 0, critical = 0, offline = 0, unknown = 0;
    std::uint64_t totalFramesWindow = 0;
    std::uint64_t totalDroppedWindow = 0;
    std::uint64_t totalErrorsWindow = 0;
    std::vector<AdapterReportInput> rows;   // worst score first, id tie-break
    std::vector<Recommendation> recommendations;  // priority desc
    std::vector<int> uncoveredUniverses;
    std::vector<int> awaitingEnableUniverses;
    [[nodiscard]] std::optional<std::string> worstAdapterId() const;
    [[nodiscard]] bool hasRecommendation(const std::string& code) const;
};

// Build the report. Decisions may be empty (diagnostics-only report).
// Recommendations cover: offline/critical/degraded adapters, stale frames,
// error bursts (with classified remediation), descriptor problems,
// uncovered universes, carriers awaiting operator enable, and universes
// with no redundant route (single point of failure).
[[nodiscard]] FleetReport buildFleetReport(
    std::vector<AdapterReportInput> inputs,
    const std::vector<FailoverDecision>& decisions, std::int64_t nowMs);
// Convenience: assess every monitor and pair with its descriptor.
// Descriptors without a monitor (and vice versa) still appear: a missing
// monitor assesses Unknown, a missing descriptor gets a stub descriptor.
[[nodiscard]] FleetReport buildFleetReport(
    const std::vector<hal::DeviceDescriptor>& descriptors,
    const std::vector<AdapterMonitor>& monitors,
    const std::vector<FailoverDecision>& decisions, std::int64_t nowMs);

struct ExportOptions {
    bool redact = false;                    // mask serial / IP / port path
    bool includeRecommendations = true;
};
// Masking helpers (also useful standalone): keep a short prefix so two
// devices stay distinguishable in a redacted bundle.
[[nodiscard]] std::string redactSerial(const std::string& serial);
[[nodiscard]] std::string redactIp(const std::string& ip);
[[nodiscard]] std::string redactPortPath(const std::string& path);

[[nodiscard]] std::string exportReportText(const FleetReport& r,
                                           ExportOptions opt = {});
[[nodiscard]] std::string exportReportMarkdown(const FleetReport& r,
                                               ExportOptions opt = {});
[[nodiscard]] std::string exportReportCsv(const FleetReport& r,
                                          ExportOptions opt = {});
[[nodiscard]] std::string exportReportJson(const FleetReport& r,
                                           ExportOptions opt = {});
// One-shot support bundle: header + text report + failover events, with
// redaction applied when requested. Plain text, safe to paste into a
// support request; contains no frame data and no credentials.
[[nodiscard]] std::string exportSupportBundle(
    const FleetReport& r, const std::vector<FailoverEvent>& events,
    ExportOptions opt = {});

}  // namespace lumen::hal4
