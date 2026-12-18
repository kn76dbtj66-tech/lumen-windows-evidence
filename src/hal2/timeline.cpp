// LUMEN hal2 diagnostics timeline. Recording/query only (see timeline.hpp).
#include "lumen/hal2/timeline.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace lumen::hal2 {
namespace {

bool entryOrder(const TimelineEntry& a, const TimelineEntry& b) {
    if (a.atMs != b.atMs) return a.atMs < b.atMs;
    return a.sequence < b.sequence;
}

std::string csvField(const std::string& s) {
    if (s.find_first_of(",\"\r\n") == std::string::npos) return s;
    std::string out = "\"";
    for (char c : s) {
        if (c == '"') out += "\"\"";
        else out += c;
    }
    return out + '"';
}

std::uint64_t droppedTotal(const hal::AdapterDiagnostics& d) {
    return d.framesDroppedDisabled + d.framesDroppedWatchdog +
           d.framesDroppedDisconnected;
}

}  // namespace

const char* diagCategoryName(DiagCategory c) {
    switch (c) {
        case DiagCategory::Lifecycle: return "lifecycle";
        case DiagCategory::Output: return "output";
        case DiagCategory::Transport: return "transport";
        case DiagCategory::Safety: return "safety";
        case DiagCategory::Routing: return "routing";
        case DiagCategory::Profile: return "profile";
        case DiagCategory::System: return "system";
    }
    return "unknown";
}
const char* diagSeverityName(DiagSeverity s) {
    switch (s) {
        case DiagSeverity::Info: return "info";
        case DiagSeverity::Warning: return "warning";
        case DiagSeverity::Error: return "error";
        case DiagSeverity::Critical: return "critical";
    }
    return "unknown";
}

TimelineEntry DiagnosticsTimeline::record(TimelineEntry entry) {
    entry.sequence = nextSequence_++;
    entries_.push_back(entry);
    while (entries_.size() > capacity_) {
        entries_.erase(entries_.begin());
        ++evicted_;
    }
    return entry;
}

TimelineEntry DiagnosticsTimeline::recordHotPlug(const hal::HotPlugEvent& event) {
    using Type = hal::HotPlugEvent::Type;
    TimelineEntry e;
    e.atMs = event.atMs;
    e.adapterId = event.adapterId;
    e.message = event.detail;
    switch (event.type) {
        case Type::Plugged:
            e.category = DiagCategory::Lifecycle;
            e.severity = DiagSeverity::Info;
            e.code = "plugged";
            if (e.message.empty()) e.message = "adapter plugged (output OFF)";
            break;
        case Type::Unplugged:
            e.category = DiagCategory::Lifecycle;
            e.severity = DiagSeverity::Warning;
            e.code = "unplugged";
            if (e.message.empty()) e.message = "adapter unplugged (fail-safe blackout)";
            break;
        case Type::OutputEnabled:
            e.category = DiagCategory::Output;
            e.severity = DiagSeverity::Info;
            e.code = "output-enabled";
            if (e.message.empty()) e.message = "output explicitly enabled by operator";
            break;
        case Type::OutputDisabled:
            e.category = DiagCategory::Output;
            e.severity = DiagSeverity::Info;
            e.code = "output-disabled";
            if (e.message.empty()) e.message = "output disabled";
            break;
        case Type::WatchdogTripped:
            e.category = DiagCategory::Safety;
            e.severity = DiagSeverity::Critical;
            e.code = "watchdog-tripped";
            if (e.message.empty()) e.message = "watchdog tripped; output latched to blackout";
            break;
        case Type::TransportError:
            e.category = DiagCategory::Transport;
            e.severity = DiagSeverity::Error;
            e.code = "transport-error";
            if (e.message.empty()) e.message = "transport error";
            break;
    }
    return record(std::move(e));
}

int DiagnosticsTimeline::recordSnapshot(const std::string& adapterId,
                                        const hal::AdapterDiagnostics& diag,
                                        std::int64_t atMs) {
    int produced = 0;
    const auto prevIt = lastSnapshot_.find(adapterId);
    if (prevIt == lastSnapshot_.end()) {
        firstSnapshot_[adapterId] = {diag, atMs};
        record({atMs, adapterId, DiagCategory::System, DiagSeverity::Info,
                "snapshot-baseline",
                "diagnostics baseline: " + std::to_string(diag.framesSent) +
                    " frames sent",
                0});
        ++produced;
    } else {
        const hal::AdapterDiagnostics& prev = prevIt->second.diag;
        const auto delta = [](std::uint64_t now, std::uint64_t before) {
            return now >= before ? now - before : std::uint64_t{0};
        };
        if (diag.connected != prev.connected) {
            record({atMs, adapterId, DiagCategory::Lifecycle,
                    diag.connected ? DiagSeverity::Info : DiagSeverity::Warning,
                    diag.connected ? "plugged" : "unplugged",
                    diag.connected ? "adapter connected (snapshot)"
                                   : "adapter disconnected (snapshot)",
                    0});
            ++produced;
        }
        if (diag.outputEnabled != prev.outputEnabled) {
            record({atMs, adapterId, DiagCategory::Output, DiagSeverity::Info,
                    diag.outputEnabled ? "output-enabled" : "output-disabled",
                    diag.outputEnabled ? "output enabled (snapshot)"
                                       : "output disabled (snapshot)",
                    0});
            ++produced;
        }
        if (const std::uint64_t n = delta(diag.transportErrors, prev.transportErrors)) {
            record({atMs, adapterId, DiagCategory::Transport, DiagSeverity::Error,
                    "transport-error",
                    std::to_string(n) + " new transport error(s)" +
                        (diag.lastError.empty() ? "" : ": " + diag.lastError),
                    0});
            ++produced;
        }
        if (const std::uint64_t n = delta(diag.failSafeBlackouts, prev.failSafeBlackouts)) {
            record({atMs, adapterId, DiagCategory::Safety, DiagSeverity::Critical,
                    "fail-safe-blackout",
                    std::to_string(n) + " fail-safe blackout(s)", 0});
            ++produced;
        }
        if (const std::uint64_t n = delta(droppedTotal(diag), droppedTotal(prev))) {
            record({atMs, adapterId, DiagCategory::Output, DiagSeverity::Warning,
                    "frames-dropped",
                    std::to_string(n) + " frame(s) dropped (disabled " +
                        std::to_string(delta(diag.framesDroppedDisabled,
                                             prev.framesDroppedDisabled)) +
                        ", watchdog " +
                        std::to_string(delta(diag.framesDroppedWatchdog,
                                             prev.framesDroppedWatchdog)) +
                        ", disconnected " +
                        std::to_string(delta(diag.framesDroppedDisconnected,
                                             prev.framesDroppedDisconnected)) +
                        ")",
                    0});
            ++produced;
        }
    }
    lastSnapshot_[adapterId] = {diag, atMs};
    return produced;
}

std::vector<TimelineEntry> DiagnosticsTimeline::entries() const {
    std::vector<TimelineEntry> out = entries_;
    std::sort(out.begin(), out.end(), entryOrder);
    return out;
}

std::vector<TimelineEntry> DiagnosticsTimeline::query(const TimelineQuery& q) const {
    std::vector<TimelineEntry> out;
    for (const TimelineEntry& e : entries()) {
        if (!q.adapterId.empty() && e.adapterId != q.adapterId) continue;
        if (q.category && e.category != *q.category) continue;
        if (static_cast<int>(e.severity) < static_cast<int>(q.minSeverity)) continue;
        if (e.atMs < q.fromMs || e.atMs > q.toMs) continue;
        if (!q.text.empty() && !containsNoCase(e.code, q.text) &&
            !containsNoCase(e.message, q.text))
            continue;
        out.push_back(e);
    }
    if (q.limit > 0 && out.size() > q.limit)
        out.erase(out.begin(), out.end() - static_cast<std::ptrdiff_t>(q.limit));
    return out;
}

std::vector<std::string> DiagnosticsTimeline::adapterIds() const {
    std::set<std::string> seen;
    for (const TimelineEntry& e : entries_)
        if (!e.adapterId.empty()) seen.insert(e.adapterId);
    for (const auto& [id, mark] : lastSnapshot_) {
        (void)mark;
        seen.insert(id);
    }
    return {seen.begin(), seen.end()};
}

std::map<DiagSeverity, std::size_t> DiagnosticsTimeline::countBySeverity() const {
    std::map<DiagSeverity, std::size_t> out;
    for (const TimelineEntry& e : entries_) ++out[e.severity];
    return out;
}

std::map<DiagCategory, std::size_t> DiagnosticsTimeline::countByCategory() const {
    std::map<DiagCategory, std::size_t> out;
    for (const TimelineEntry& e : entries_) ++out[e.category];
    return out;
}

std::optional<TimelineEntry> DiagnosticsTimeline::latest(
    const std::string& adapterId) const {
    TimelineQuery q;
    q.adapterId = adapterId;
    q.limit = 1;
    const std::vector<TimelineEntry> found = query(q);
    if (found.empty()) return std::nullopt;
    return found.front();
}

AdapterHealth DiagnosticsTimeline::health(const std::string& adapterId,
                                          std::int64_t nowMs) const {
    AdapterHealth h;
    h.adapterId = adapterId;

    TimelineQuery q;
    q.adapterId = adapterId;
    const std::vector<TimelineEntry> mine = query(q);
    const auto snapIt = lastSnapshot_.find(adapterId);
    h.known = !mine.empty() || snapIt != lastSnapshot_.end();
    if (!h.known) {
        h.score = 0.0;
        h.deductions.push_back("no diagnostics recorded for this adapter");
        return h;
    }

    // Lifecycle intervals from plugged/unplugged entries (hot-plug or
    // snapshot transitions). State before the first lifecycle entry is
    // unknown and excluded from the observed span.
    std::int64_t spanStart = -1;
    std::int64_t connectedSince = -1;
    std::int64_t connectedMs = 0;
    bool connected = false;
    bool sawLifecycle = false;
    for (const TimelineEntry& e : mine) {
        if (e.code == "unplugged") ++h.disconnects;
        if (e.code == "watchdog-tripped") ++h.watchdogTrips;
        if (e.code != "plugged" && e.code != "unplugged") continue;
        sawLifecycle = true;
        if (spanStart < 0) spanStart = e.atMs;
        if (e.code == "plugged" && !connected) {
            connected = true;
            connectedSince = e.atMs;
        } else if (e.code == "unplugged" && connected) {
            connected = false;
            connectedMs += e.atMs - connectedSince;
            connectedSince = -1;
        }
    }
    if (snapIt != lastSnapshot_.end()) {
        const hal::AdapterDiagnostics& d = snapIt->second.diag;
        h.connected = d.connected;
        h.outputEnabled = d.outputEnabled;
        h.transportErrors = d.transportErrors;
        h.lastFrameMs = d.lastFrameMs;
        h.lastError = d.lastError;
        const std::uint64_t dropped = droppedTotal(d);
        if (d.framesSent + dropped > 0)
            h.dropRatio = double(dropped) / double(d.framesSent + dropped);
        const auto firstIt = firstSnapshot_.find(adapterId);
        if (firstIt != firstSnapshot_.end() && snapIt->second.atMs > firstIt->second.atMs &&
            d.framesSent >= firstIt->second.diag.framesSent) {
            const double seconds = (snapIt->second.atMs - firstIt->second.atMs) / 1000.0;
            h.framesPerSecond =
                double(d.framesSent - firstIt->second.diag.framesSent) / seconds;
        }
    } else {
        h.connected = connected;
    }
    if (sawLifecycle && spanStart >= 0 && nowMs > spanStart) {
        std::int64_t total = connectedMs;
        if (connected && connectedSince >= 0) total += nowMs - connectedSince;
        h.uptimeRatio = std::clamp(double(total) / double(nowMs - spanStart), 0.0, 1.0);
    }

    double score = 100.0;
    const auto deduct = [&](double points, const std::string& why) {
        score -= points;
        h.deductions.push_back("-" + std::to_string(int(std::lround(points))) + " " + why);
    };
    if (!h.connected) deduct(25, "currently disconnected");
    if (h.disconnects > 0)
        deduct(std::min(20.0, 5.0 * double(h.disconnects)),
               std::to_string(h.disconnects) + " disconnect(s) in timeline");
    if (h.transportErrors > 0)
        deduct(std::min(30.0, 10.0 * double(h.transportErrors)),
               std::to_string(h.transportErrors) + " transport error(s)");
    if (h.watchdogTrips > 0)
        deduct(std::min(20.0, 10.0 * double(h.watchdogTrips)),
               std::to_string(h.watchdogTrips) + " watchdog trip(s)");
    if (h.dropRatio && *h.dropRatio > 0.10)
        deduct(30, "over 10% of frames dropped");
    else if (h.dropRatio && *h.dropRatio > 0.01)
        deduct(15, "over 1% of frames dropped");
    if (h.uptimeRatio && *h.uptimeRatio < 0.90)
        deduct(10, "uptime below 90% of observed span");
    h.score = std::clamp(score, 0.0, 100.0);
    return h;
}

std::vector<AdapterHealth> DiagnosticsTimeline::summary(std::int64_t nowMs) const {
    std::vector<AdapterHealth> out;
    for (const std::string& id : adapterIds()) out.push_back(health(id, nowMs));
    std::sort(out.begin(), out.end(), [](const AdapterHealth& a, const AdapterHealth& b) {
        if (a.score != b.score) return a.score < b.score;  // worst first
        return a.adapterId < b.adapterId;
    });
    return out;
}

std::size_t DiagnosticsTimeline::pruneBefore(std::int64_t cutoffMs) {
    const std::size_t before = entries_.size();
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                  [&](const TimelineEntry& e) {
                                      return e.atMs < cutoffMs;
                                  }),
                   entries_.end());
    return before - entries_.size();
}

void DiagnosticsTimeline::clear() {
    entries_.clear();
    firstSnapshot_.clear();
    lastSnapshot_.clear();
    evicted_ = 0;
}

std::string DiagnosticsTimeline::exportText() const {
    std::string out;
    for (const TimelineEntry& e : entries()) {
        out += std::to_string(e.atMs) + " [" + diagSeverityName(e.severity) + "] " +
               diagCategoryName(e.category) + " " +
               (e.adapterId.empty() ? std::string("-") : e.adapterId) + " " + e.code +
               ": " + e.message + "\n";
    }
    return out;
}

std::string DiagnosticsTimeline::exportCsv() const {
    std::string out = "at_ms,adapter_id,category,severity,code,message\n";
    for (const TimelineEntry& e : entries()) {
        out += std::to_string(e.atMs) + "," + csvField(e.adapterId) + "," +
               diagCategoryName(e.category) + "," + diagSeverityName(e.severity) + "," +
               csvField(e.code) + "," + csvField(e.message) + "\n";
    }
    return out;
}

}  // namespace lumen::hal2
