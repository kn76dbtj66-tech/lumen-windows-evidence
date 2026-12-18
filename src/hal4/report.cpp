// LUMEN hal4 fleet report: aggregation, recommendations, exports with
// optional redaction. Report generation only; no transmit, no enable.
#include "lumen/hal4/report.hpp"

#include <algorithm>
#include <cstdio>
#include <map>
#include <set>

namespace lumen::hal4 {
namespace {

std::string fmtScore(double v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.0f", v);
    return buf;
}
std::string csvField(const std::string& s) {
    if (s.find_first_of(",\"\n\r") == std::string::npos) return s;
    std::string out = "\"";
    for (char c : s) {
        if (c == '"') out += "\"\"";
        else out += c;
    }
    return out + "\"";
}
std::string jsonString(const std::string& s) {
    std::string out = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else out += static_cast<char>(c);
        }
    }
    return out + "\"";
}
std::string shownSerial(const AdapterReportInput& r, const ExportOptions& o) {
    return o.redact ? redactSerial(r.descriptor.serial) : r.descriptor.serial;
}
std::string shownIp(const AdapterReportInput& r, const ExportOptions& o) {
    return o.redact ? redactIp(r.descriptor.ipAddress) : r.descriptor.ipAddress;
}
std::string shownPath(const AdapterReportInput& r, const ExportOptions& o) {
    return o.redact ? redactPortPath(r.descriptor.portPath) : r.descriptor.portPath;
}
std::string reasonsText(const Assessment& a) {
    std::string out;
    for (const auto& r : a.reasons) {
        if (!out.empty()) out += "; ";
        out += r.code;
    }
    return out;
}

}  // namespace

std::optional<std::string> FleetReport::worstAdapterId() const {
    if (rows.empty()) return std::nullopt;
    return rows.front().descriptor.id;
}
bool FleetReport::hasRecommendation(const std::string& code) const {
    return std::any_of(recommendations.begin(), recommendations.end(),
                       [&](const Recommendation& r) { return r.code == code; });
}

FleetReport buildFleetReport(std::vector<AdapterReportInput> inputs,
                             const std::vector<FailoverDecision>& decisions,
                             std::int64_t nowMs) {
    FleetReport rep;
    rep.atMs = nowMs;
    for (auto& in : inputs)
        if (in.descriptorIssues.empty())
            in.descriptorIssues = checkDescriptor(in.descriptor);
    std::sort(inputs.begin(), inputs.end(),
              [](const AdapterReportInput& a, const AdapterReportInput& b) {
                  const int ra = healthSeverityRank(a.assessment.state);
                  const int rb = healthSeverityRank(b.assessment.state);
                  if (ra != rb) return ra > rb;
                  if (a.assessment.score != b.assessment.score)
                      return a.assessment.score < b.assessment.score;
                  return a.descriptor.id < b.descriptor.id;
              });
    rep.rows = inputs;
    rep.adapters = inputs.size();
    double scoreSum = 0.0;
    std::size_t known = 0;
    for (const auto& in : inputs) {
        const Assessment& a = in.assessment;
        rep.fleetState = rep.adapters && &in == &inputs.front()
                             ? a.state
                             : worstHealth(rep.fleetState, a.state);
        if (a.connected) ++rep.connected;
        if (a.outputEnabled) ++rep.outputEnabled;
        switch (a.state) {
            case HealthState::Healthy: ++rep.healthy; break;
            case HealthState::Degraded: ++rep.degraded; break;
            case HealthState::Critical: ++rep.critical; break;
            case HealthState::Offline: ++rep.offline; break;
            case HealthState::Unknown: ++rep.unknown; break;
        }
        if (a.known && a.state != HealthState::Unknown) {
            scoreSum += a.score;
            ++known;
        }
        rep.totalFramesWindow += a.window.framesDelta;
        rep.totalDroppedWindow += a.window.droppedDelta;
        rep.totalErrorsWindow += a.window.errorsDelta;
    }
    if (inputs.empty()) rep.fleetState = HealthState::Unknown;
    rep.fleetScore = known ? scoreSum / static_cast<double>(known) : 0.0;

    auto recommend = [&](int priority, hal2::Severity sev, std::string code,
                         std::string adapterId, int universe, std::string action) {
        rep.recommendations.push_back({priority, sev, std::move(code),
                                       std::move(adapterId), universe,
                                       std::move(action)});
    };
    for (const auto& in : inputs) {
        const Assessment& a = in.assessment;
        const std::string& id = in.descriptor.id;
        const ErrorCategory cat = classifyError(a.lastError);
        switch (a.state) {
            case HealthState::Offline:
                recommend(90, hal2::Severity::Error, "adapter-offline", id, 0,
                          "adapter '" + id + "' is offline: " +
                              errorRemediation(cat));
                break;
            case HealthState::Critical:
                recommend(80, hal2::Severity::Error, "adapter-critical", id, 0,
                          "adapter '" + id + "' is critical (" +
                              reasonsText(a) + "); consider failover to a backup");
                break;
            case HealthState::Degraded:
                recommend(50, hal2::Severity::Warning, "adapter-degraded", id, 0,
                          "adapter '" + id + "' is degraded (" +
                              reasonsText(a) + "); inspect before the show");
                break;
            case HealthState::Unknown:
                recommend(40, hal2::Severity::Warning, "adapter-unknown", id, 0,
                          "no fresh diagnostics for '" + id +
                              "'; check the diagnostics feed");
                break;
            case HealthState::Healthy: break;
        }
        if (a.hasReason("error-burst") || a.hasReason("error-burst-critical"))
            recommend(70, hal2::Severity::Error, "error-burst", id, 0,
                      "transport error burst on '" + id + "': " +
                          errorRemediation(cat));
        if (a.hasReason("frame-stale") || a.hasReason("frame-stale-critical"))
            recommend(65, hal2::Severity::Warning, "frame-stale", id, 0,
                      "output enabled on '" + id +
                          "' but frames stopped; check the output loop/watchdog");
        for (const auto& issue : in.descriptorIssues)
            if (issue.severity == hal2::Severity::Error)
                recommend(60, hal2::Severity::Error, "descriptor-" + issue.code,
                          id, 0, issue.message);
    }
    std::set<int> spofSeen;
    for (const auto& d : decisions) {
        if (!d.activeAdapterId) {
            rep.uncoveredUniverses.push_back(d.logicalUniverse);
            recommend(95, hal2::Severity::Error, "universe-uncovered", "",
                      d.logicalUniverse,
                      "universe " + std::to_string(d.logicalUniverse) +
                          " has no eligible carrier; restore an adapter or "
                          "add a backup route");
        } else if (d.awaitingEnable) {
            rep.awaitingEnableUniverses.push_back(d.logicalUniverse);
            recommend(55, hal2::Severity::Warning, "awaiting-enable",
                      *d.activeAdapterId, d.logicalUniverse,
                      "carrier '" + *d.activeAdapterId + "' for universe " +
                          std::to_string(d.logicalUniverse) +
                          " has output OFF; enable it explicitly if intended");
        }
        if (d.damped)
            recommend(45, hal2::Severity::Warning, "failover-damped",
                      d.activeAdapterId.value_or(""), d.logicalUniverse,
                      "failover for universe " +
                          std::to_string(d.logicalUniverse) +
                          " is damped: " + d.message);
        // Single point of failure: only one eligible-or-not carrier route.
        int carrierRoutes = 0;
        for (const auto& v : d.verdicts)
            if (v.reason.find("mirror") == std::string::npos &&
                v.reason != "route disabled")
                ++carrierRoutes;
        if (carrierRoutes == 1 && spofSeen.insert(d.logicalUniverse).second)
            recommend(30, hal2::Severity::Info, "single-point-of-failure",
                      d.activeAdapterId.value_or(""), d.logicalUniverse,
                      "universe " + std::to_string(d.logicalUniverse) +
                          " has no backup route");
    }
    std::sort(rep.recommendations.begin(), rep.recommendations.end(),
              [](const Recommendation& a, const Recommendation& b) {
                  if (a.priority != b.priority) return a.priority > b.priority;
                  if (a.adapterId != b.adapterId) return a.adapterId < b.adapterId;
                  return a.code < b.code;
              });
    return rep;
}

FleetReport buildFleetReport(const std::vector<hal::DeviceDescriptor>& descriptors,
                             const std::vector<AdapterMonitor>& monitors,
                             const std::vector<FailoverDecision>& decisions,
                             std::int64_t nowMs) {
    std::map<std::string, const AdapterMonitor*> byId;
    for (const auto& m : monitors) byId[m.adapterId()] = &m;
    std::vector<AdapterReportInput> inputs;
    std::set<std::string> covered;
    for (const auto& d : descriptors) {
        AdapterReportInput in;
        in.descriptor = d;
        covered.insert(d.id);
        const auto it = byId.find(d.id);
        in.assessment = it != byId.end() ? it->second->assess(nowMs) : Assessment{};
        if (it == byId.end()) in.assessment.adapterId = d.id;
        inputs.push_back(std::move(in));
    }
    for (const auto& m : monitors) {
        if (covered.count(m.adapterId())) continue;
        AdapterReportInput in;
        in.descriptor.id = m.adapterId();
        in.descriptor.name = m.adapterId();
        in.assessment = m.assess(nowMs);
        inputs.push_back(std::move(in));
    }
    return buildFleetReport(std::move(inputs), decisions, nowMs);
}

// --- Redaction --------------------------------------------------------------

std::string redactSerial(const std::string& serial) {
    if (serial.empty()) return serial;
    if (serial.size() <= 2) return "**";
    return serial.substr(0, 2) + std::string(serial.size() - 2, '*');
}
std::string redactIp(const std::string& ip) {
    if (ip.empty()) return ip;
    const std::size_t dot = ip.find('.');
    if (dot == std::string::npos) return "***";
    return ip.substr(0, dot) + ".*.*.*";
}
std::string redactPortPath(const std::string& path) {
    if (path.empty()) return path;
    // Keep only the device family, drop the identifying instance number.
    std::string out;
    for (char c : path) {
        if (c >= '0' && c <= '9') out += '*';
        else out += c;
    }
    return out;
}

// --- Exports ----------------------------------------------------------------

std::string exportReportText(const FleetReport& r, ExportOptions opt) {
    std::string out = "LUMEN adapter diagnostics at " + std::to_string(r.atMs) +
                      " ms\nfleet: " + healthStateName(r.fleetState) +
                      " score=" + fmtScore(r.fleetScore) + " adapters=" +
                      std::to_string(r.adapters) + " connected=" +
                      std::to_string(r.connected) + " output-enabled=" +
                      std::to_string(r.outputEnabled) + "\n";
    for (const auto& row : r.rows) {
        const Assessment& a = row.assessment;
        out += "- " + row.descriptor.id + " [" +
               hal::adapterKindName(row.descriptor.kind) + "] " +
               healthStateName(a.state) + " score=" + fmtScore(a.score) +
               (a.connected ? " connected" : " disconnected") +
               (a.outputEnabled ? " output-on" : " output-off");
        if (!row.descriptor.serial.empty()) out += " serial=" + shownSerial(row, opt);
        if (!row.descriptor.ipAddress.empty()) out += " ip=" + shownIp(row, opt);
        if (!row.descriptor.portPath.empty()) out += " path=" + shownPath(row, opt);
        if (!a.reasons.empty()) out += " reasons=" + reasonsText(a);
        if (!a.lastError.empty() && !opt.redact) out += " last-error=\"" + a.lastError + "\"";
        else if (!a.lastError.empty())
            out += std::string(" last-error-category=") +
                   errorCategoryName(classifyError(a.lastError));
        out += "\n";
    }
    if (opt.includeRecommendations && !r.recommendations.empty()) {
        out += "recommendations:\n";
        for (const auto& rec : r.recommendations)
            out += "  [" + std::to_string(rec.priority) + "] " + rec.code +
                   (rec.adapterId.empty() ? "" : " " + rec.adapterId) + ": " +
                   rec.action + "\n";
    }
    return out;
}

std::string exportReportMarkdown(const FleetReport& r, ExportOptions opt) {
    std::string out = "# LUMEN adapter diagnostics\n\nFleet: **" +
                      std::string(healthStateName(r.fleetState)) + "** (score " +
                      fmtScore(r.fleetScore) + ", " + std::to_string(r.adapters) +
                      " adapters, " + std::to_string(r.connected) +
                      " connected, " + std::to_string(r.outputEnabled) +
                      " output-enabled)\n\n"
                      "| Adapter | Kind | Health | Score | Connected | Output | Reasons |\n"
                      "|---|---|---|---:|---|---|---|\n";
    for (const auto& row : r.rows) {
        const Assessment& a = row.assessment;
        out += "| " + row.descriptor.id + " | " +
               hal::adapterKindName(row.descriptor.kind) + " | " +
               healthStateName(a.state) + " | " + fmtScore(a.score) + " | " +
               (a.connected ? "yes" : "no") + " | " +
               (a.outputEnabled ? "on" : "off") + " | " + reasonsText(a) + " |\n";
    }
    if (opt.includeRecommendations && !r.recommendations.empty()) {
        out += "\n## Recommendations\n\n";
        for (const auto& rec : r.recommendations)
            out += "- [" + std::to_string(rec.priority) + "] `" + rec.code +
                   "` " + rec.action + "\n";
    }
    return out;
}

std::string exportReportCsv(const FleetReport& r, ExportOptions opt) {
    std::string out =
        "adapter_id,kind,health,score,connected,output_enabled,serial,ip,"
        "port_path,frames_window,dropped_window,errors_window,reasons\n";
    for (const auto& row : r.rows) {
        const Assessment& a = row.assessment;
        out += csvField(row.descriptor.id) + "," +
               csvField(hal::adapterKindName(row.descriptor.kind)) + "," +
               healthStateName(a.state) + "," + fmtScore(a.score) + "," +
               (a.connected ? "1" : "0") + "," + (a.outputEnabled ? "1" : "0") +
               "," + csvField(shownSerial(row, opt)) + "," +
               csvField(shownIp(row, opt)) + "," + csvField(shownPath(row, opt)) +
               "," + std::to_string(a.window.framesDelta) + "," +
               std::to_string(a.window.droppedDelta) + "," +
               std::to_string(a.window.errorsDelta) + "," +
               csvField(reasonsText(a)) + "\n";
    }
    return out;
}

std::string exportReportJson(const FleetReport& r, ExportOptions opt) {
    std::string out = "{\"atMs\":" + std::to_string(r.atMs) +
                      ",\"fleetState\":" + jsonString(healthStateName(r.fleetState)) +
                      ",\"fleetScore\":" + fmtScore(r.fleetScore) +
                      ",\"adapters\":[";
    bool first = true;
    for (const auto& row : r.rows) {
        const Assessment& a = row.assessment;
        if (!first) out += ",";
        first = false;
        out += "{\"id\":" + jsonString(row.descriptor.id) +
               ",\"kind\":" + jsonString(hal::adapterKindName(row.descriptor.kind)) +
               ",\"health\":" + jsonString(healthStateName(a.state)) +
               ",\"score\":" + fmtScore(a.score) +
               ",\"connected\":" + (a.connected ? "true" : "false") +
               ",\"outputEnabled\":" + (a.outputEnabled ? "true" : "false") +
               ",\"serial\":" + jsonString(shownSerial(row, opt)) +
               ",\"ip\":" + jsonString(shownIp(row, opt)) +
               ",\"portPath\":" + jsonString(shownPath(row, opt)) +
               ",\"framesWindow\":" + std::to_string(a.window.framesDelta) +
               ",\"droppedWindow\":" + std::to_string(a.window.droppedDelta) +
               ",\"errorsWindow\":" + std::to_string(a.window.errorsDelta) +
               ",\"reasons\":[";
        bool firstReason = true;
        for (const auto& reason : a.reasons) {
            if (!firstReason) out += ",";
            firstReason = false;
            out += jsonString(reason.code);
        }
        out += "]}";
    }
    out += "],\"recommendations\":[";
    first = true;
    if (opt.includeRecommendations)
        for (const auto& rec : r.recommendations) {
            if (!first) out += ",";
            first = false;
            out += "{\"priority\":" + std::to_string(rec.priority) +
                   ",\"code\":" + jsonString(rec.code) +
                   ",\"adapterId\":" + jsonString(rec.adapterId) +
                   ",\"logicalUniverse\":" + std::to_string(rec.logicalUniverse) +
                   ",\"action\":" + jsonString(rec.action) + "}";
        }
    out += "]}\n";
    return out;
}

std::string exportSupportBundle(const FleetReport& r,
                                const std::vector<FailoverEvent>& events,
                                ExportOptions opt) {
    std::string out =
        "LUMEN support bundle (diagnostics only; no frame data, no credentials)\n";
    out += exportReportText(r, opt);
    if (!events.empty()) {
        out += "failover events:\n";
        for (const auto& e : events)
            out += "  " + std::to_string(e.atMs) + " U" +
                   std::to_string(e.logicalUniverse) + " " + e.code + " " +
                   e.fromAdapterId + "->" + e.toAdapterId + " " + e.message + "\n";
    }
    return out;
}

}  // namespace lumen::hal4
