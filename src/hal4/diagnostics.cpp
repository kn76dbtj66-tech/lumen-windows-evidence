// LUMEN hal4 diagnostics: sample rings, window stats, health assessment,
// descriptor/snapshot checks, error classification. No I/O, no transmit.
#include "lumen/hal4/diagnostics.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::hal4 {
namespace {

std::string fmt(const char* pattern, double v) {
    char buf[128];
    std::snprintf(buf, sizeof(buf), pattern, v);
    return buf;
}
bool isUsbKind(hal::AdapterKind k) {
    using K = hal::AdapterKind;
    return k == K::EnttecOpen || k == K::EnttecPro || k == K::EnttecProMk2 ||
           k == K::Udmx || k == K::GenericSerial || k == K::FtdiGeneric;
}
bool isNetworkKind(hal::AdapterKind k) {
    return k == hal::AdapterKind::ArtNet || k == hal::AdapterKind::Sacn;
}
// Delta of a cumulative counter; a decrease means the counter reset, so
// only the post-reset value counts as new traffic.
std::uint64_t counterDelta(std::uint64_t from, std::uint64_t to, bool* reset) {
    if (to >= from) return to - from;
    if (reset) *reset = true;
    return to;
}

}  // namespace

const char* healthStateName(HealthState s) {
    switch (s) {
        case HealthState::Unknown: return "unknown";
        case HealthState::Healthy: return "healthy";
        case HealthState::Degraded: return "degraded";
        case HealthState::Critical: return "critical";
        case HealthState::Offline: return "offline";
    }
    return "unknown";
}
int healthSeverityRank(HealthState s) {
    switch (s) {
        case HealthState::Healthy: return 0;
        case HealthState::Unknown: return 1;
        case HealthState::Degraded: return 2;
        case HealthState::Critical: return 3;
        case HealthState::Offline: return 4;
    }
    return 1;
}
HealthState worstHealth(HealthState a, HealthState b) {
    return healthSeverityRank(a) >= healthSeverityRank(b) ? a : b;
}

std::vector<hal2::Issue> validateThresholds(const DiagThresholds& t) {
    std::vector<hal2::Issue> out;
    auto err = [&](const char* code, const std::string& msg) {
        out.push_back({hal2::Severity::Error, code, msg, ""});
    };
    if (t.staleFrameWarnMs < 0 || t.staleFrameCritMs < t.staleFrameWarnMs)
        err("threshold-stale-frame", "stale frame crit must be >= warn >= 0");
    if (t.sampleStaleMs <= 0) err("threshold-sample-stale", "sampleStaleMs must be > 0");
    if (t.windowMs <= 0) err("threshold-window", "windowMs must be > 0");
    auto ratio = [&](double warn, double crit, const char* code, const char* what) {
        if (warn < 0.0 || crit < warn || crit > 1.0)
            err(code, std::string(what) + " ratios must satisfy 0 <= warn <= crit <= 1");
    };
    ratio(t.dropRatioWarn, t.dropRatioCrit, "threshold-drop-ratio", "drop");
    ratio(t.errorRatioWarn, t.errorRatioCrit, "threshold-error-ratio", "error");
    if (t.errorBurstCrit < t.errorBurstWarn)
        err("threshold-error-burst", "error burst crit must be >= warn");
    if (t.minFpsWarn < 0.0) err("threshold-min-fps", "minFpsWarn must be >= 0");
    return out;
}

AdapterSample fromDiagnostics(const std::string& adapterId,
                              const hal::AdapterDiagnostics& d, std::int64_t atMs) {
    AdapterSample s;
    s.adapterId = adapterId;
    s.atMs = atMs;
    s.connected = d.connected;
    s.outputEnabled = d.outputEnabled;
    s.framesSent = d.framesSent;
    s.framesDroppedDisabled = d.framesDroppedDisabled;
    s.framesDroppedWatchdog = d.framesDroppedWatchdog;
    s.framesDroppedDisconnected = d.framesDroppedDisconnected;
    s.framesDropped = d.framesDroppedDisabled + d.framesDroppedWatchdog +
                      d.framesDroppedDisconnected;
    s.bytesSent = d.bytesSent;
    s.transportErrors = d.transportErrors;
    s.failSafeBlackouts = d.failSafeBlackouts;
    s.lastFrameMs = d.lastFrameMs;
    s.lastError = d.lastError;
    return s;
}

bool Assessment::hasReason(const std::string& code) const {
    return std::any_of(reasons.begin(), reasons.end(),
                       [&](const HealthReason& r) { return r.code == code; });
}

std::optional<AdapterSample> AdapterMonitor::latest() const {
    if (samples_.empty()) return std::nullopt;
    return samples_.back();
}

bool AdapterMonitor::ingest(AdapterSample sample) {
    if (sample.adapterId != adapterId_) { ++rejected_; return false; }
    if (!samples_.empty()) {
        if (sample.atMs < samples_.back().atMs) { ++rejected_; return false; }
        if (sample.atMs == samples_.back().atMs) {
            samples_.back() = std::move(sample);
            return true;
        }
    }
    samples_.push_back(std::move(sample));
    while (samples_.size() > capacity_) {
        samples_.erase(samples_.begin());
        ++evicted_;
    }
    return true;
}

void AdapterMonitor::clear() {
    samples_.clear();
    evicted_ = 0;
    rejected_ = 0;
}

WindowStats AdapterMonitor::windowStats(std::int64_t nowMs,
                                        std::int64_t windowMs) const {
    WindowStats w;
    if (samples_.empty() || windowMs < 0) return w;
    const std::int64_t fromMs = nowMs - windowMs;
    // Window is (fromMs, nowMs]. The last sample at/before fromMs is the
    // counter baseline (anchor), so traffic at the edge is neither lost
    // nor double-counted; legs run anchor->...->last sample at/before now.
    std::size_t first = samples_.size();
    for (std::size_t i = 0; i < samples_.size(); ++i)
        if (samples_[i].atMs > fromMs && samples_[i].atMs <= nowMs) { first = i; break; }
    std::size_t last = samples_.size();
    for (std::size_t i = samples_.size(); i-- > 0;)
        if (samples_[i].atMs <= nowMs) { last = i; break; }
    if (last == samples_.size() || first == samples_.size() || first > last)
        return w;
    const std::size_t anchor = (first > 0) ? first - 1 : first;
    w.samples = last - first + 1;
    w.spanMs = samples_[last].atMs - samples_[anchor].atMs;
    bool reset = false;
    for (std::size_t i = anchor + 1; i <= last; ++i) {
        const AdapterSample& a = samples_[i - 1];
        const AdapterSample& b = samples_[i];
        bool r = false;
        w.framesDelta += counterDelta(a.framesSent, b.framesSent, &r);
        w.droppedDelta += counterDelta(a.framesDropped, b.framesDropped, &r);
        w.bytesDelta += counterDelta(a.bytesSent, b.bytesSent, &r);
        w.errorsDelta += counterDelta(a.transportErrors, b.transportErrors, &r);
        w.blackoutsDelta += counterDelta(a.failSafeBlackouts, b.failSafeBlackouts, &r);
        if (r) { ++w.counterResets; reset = true; }
        if (a.connected && !b.connected) ++w.disconnects;
        if (!a.connected && b.connected) ++w.reconnects;
        if (a.outputEnabled != b.outputEnabled) ++w.enableTransitions;
    }
    (void)reset;
    const std::uint64_t attempts = w.framesDelta + w.droppedDelta;
    if (w.spanMs > 0)
        w.framesPerSecond = static_cast<double>(w.framesDelta) * 1000.0 /
                            static_cast<double>(w.spanMs);
    if (attempts > 0) {
        w.dropRatio = static_cast<double>(w.droppedDelta) /
                      static_cast<double>(attempts);
        w.errorRatio = static_cast<double>(w.errorsDelta) /
                       static_cast<double>(attempts);
    }
    if (w.framesDelta > 0)
        w.bytesPerFrame = static_cast<double>(w.bytesDelta) /
                          static_cast<double>(w.framesDelta);
    return w;
}

Assessment AdapterMonitor::assess(std::int64_t nowMs) const {
    Assessment a;
    a.adapterId = adapterId_;
    a.window = windowStats(nowMs);
    const auto last = latest();
    if (!last) {
        a.reasons.push_back({"no-samples", hal2::Severity::Warning, 0.0,
                             "no diagnostics samples recorded yet"});
        return a;
    }
    a.known = true;
    a.connected = last->connected;
    a.outputEnabled = last->outputEnabled;
    a.sampleAgeMs = nowMs - last->atMs;
    a.frameAgeMs = last->lastFrameMs >= 0 ? nowMs - last->lastFrameMs : -1;
    a.lastError = last->lastError;

    if (!last->connected) {
        a.state = HealthState::Offline;
        a.score = 0.0;
        a.reasons.push_back({"disconnected", hal2::Severity::Error, 100.0,
                             "adapter is disconnected"});
        if (!last->lastError.empty())
            a.reasons.push_back({"last-error", hal2::Severity::Error, 0.0,
                                 "last transport error: " + last->lastError});
        return a;
    }
    if (a.sampleAgeMs > thresholds_.sampleStaleMs) {
        a.state = HealthState::Unknown;
        a.score = 0.0;
        a.reasons.push_back({"samples-stale", hal2::Severity::Warning, 0.0,
                             "newest diagnostics sample is " +
                                 std::to_string(a.sampleAgeMs) + " ms old"});
        return a;
    }

    double score = 100.0;
    auto deduct = [&](const char* code, hal2::Severity sev, double points,
                      std::string msg) {
        score -= points;
        a.reasons.push_back({code, sev, points, std::move(msg)});
    };
    const WindowStats& w = a.window;

    if (w.dropRatio && *w.dropRatio >= thresholds_.dropRatioCrit)
        deduct("drop-ratio-critical", hal2::Severity::Error, 35.0,
               "drop ratio " + fmt("%.1f%%", *w.dropRatio * 100.0) + " in window");
    else if (w.dropRatio && *w.dropRatio >= thresholds_.dropRatioWarn)
        deduct("drop-ratio-high", hal2::Severity::Warning, 15.0,
               "drop ratio " + fmt("%.1f%%", *w.dropRatio * 100.0) + " in window");

    if (w.errorsDelta >= thresholds_.errorBurstCrit && thresholds_.errorBurstCrit > 0)
        deduct("error-burst-critical", hal2::Severity::Error, 35.0,
               std::to_string(w.errorsDelta) + " transport errors in window");
    else if (w.errorsDelta >= thresholds_.errorBurstWarn && thresholds_.errorBurstWarn > 0)
        deduct("error-burst", hal2::Severity::Warning, 15.0,
               std::to_string(w.errorsDelta) + " transport errors in window");
    else if (w.errorRatio && *w.errorRatio >= thresholds_.errorRatioCrit)
        deduct("error-ratio-critical", hal2::Severity::Error, 25.0,
               "error ratio " + fmt("%.2f%%", *w.errorRatio * 100.0) + " in window");
    else if (w.errorRatio && *w.errorRatio >= thresholds_.errorRatioWarn &&
             w.errorsDelta > 0)
        deduct("error-ratio-high", hal2::Severity::Warning, 10.0,
               "error ratio " + fmt("%.2f%%", *w.errorRatio * 100.0) + " in window");

    if (w.blackoutsDelta > 0)
        deduct("failsafe-blackout", hal2::Severity::Error, 20.0,
               std::to_string(w.blackoutsDelta) +
                   " fail-safe blackout(s) in window");
    if (w.disconnects > 0)
        deduct("disconnects-in-window", hal2::Severity::Warning,
               std::min(20.0, 8.0 * static_cast<double>(w.disconnects)),
               std::to_string(w.disconnects) + " disconnect(s) in window");
    if (w.counterResets > 0)
        deduct("counter-reset", hal2::Severity::Info, 0.0,
               "diagnostics counters reset in window (adapter re-created?)");

    // Frame staleness only faults an adapter that should be sending:
    // connected AND output enabled. OFF is the safe default, never a fault.
    if (last->outputEnabled) {
        if (a.frameAgeMs < 0)
            deduct("no-frame-yet", hal2::Severity::Warning, 10.0,
                   "output enabled but no frame has been sent yet");
        else if (a.frameAgeMs >= thresholds_.staleFrameCritMs)
            deduct("frame-stale-critical", hal2::Severity::Error, 40.0,
                   "last frame " + std::to_string(a.frameAgeMs) + " ms ago");
        else if (a.frameAgeMs >= thresholds_.staleFrameWarnMs)
            deduct("frame-stale", hal2::Severity::Warning, 15.0,
                   "last frame " + std::to_string(a.frameAgeMs) + " ms ago");
        if (w.framesPerSecond && w.spanMs >= 2000 &&
            *w.framesPerSecond < thresholds_.minFpsWarn && a.frameAgeMs >= 0 &&
            a.frameAgeMs < thresholds_.staleFrameWarnMs)
            deduct("frame-rate-low", hal2::Severity::Warning, 10.0,
                   "frame rate " + fmt("%.1f", *w.framesPerSecond) +
                       " fps in window");
    }
    if (last->outputEnabled && last->framesDroppedWatchdog > 0 &&
        w.droppedDelta > 0)
        deduct("watchdog-drops", hal2::Severity::Warning, 10.0,
               "watchdog dropped frames (output loop stalled?)");

    std::sort(a.reasons.begin(), a.reasons.end(),
              [](const HealthReason& x, const HealthReason& y) {
                  return x.deduction > y.deduction;
              });
    a.score = std::clamp(score, 0.0, 100.0);
    const bool anyError = std::any_of(
        a.reasons.begin(), a.reasons.end(), [](const HealthReason& r) {
            return r.severity == hal2::Severity::Error;
        });
    if (anyError || a.score < 50.0) a.state = HealthState::Critical;
    else if (!a.reasons.empty() && a.score < 90.0) a.state = HealthState::Degraded;
    else a.state = HealthState::Healthy;
    return a;
}

// --- Static checks ----------------------------------------------------------

bool isPlausibleIpv4(const std::string& s) {
    int parts = 0;
    std::size_t i = 0;
    while (i < s.size()) {
        if (s[i] < '0' || s[i] > '9') return false;
        int value = 0, digits = 0;
        while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
            value = value * 10 + (s[i] - '0');
            ++i;
            if (++digits > 3 || value > 255) return false;
        }
        ++parts;
        if (parts == 4) return i == s.size();
        if (i >= s.size() || s[i] != '.') return false;
        ++i;
    }
    return false;
}

std::vector<hal2::Issue> checkDescriptor(const hal::DeviceDescriptor& d) {
    std::vector<hal2::Issue> out;
    auto add = [&](hal2::Severity sev, const char* code, std::string msg) {
        out.push_back({sev, code, std::move(msg), d.id});
    };
    if (d.id.empty())
        add(hal2::Severity::Error, "descriptor-id", "adapter id is empty");
    if (d.name.empty())
        add(hal2::Severity::Warning, "descriptor-name", "adapter name is empty");
    if (d.universeCount < 1 || d.universeCount > 64)
        add(hal2::Severity::Error, "descriptor-ports",
            "universeCount " + std::to_string(d.universeCount) + " out of range 1..64");
    if (d.kind == hal::AdapterKind::EnttecProMk2 && d.universeCount != 2)
        add(hal2::Severity::Error, "descriptor-mk2-ports",
            "Enttec Pro Mk2 must report exactly 2 ports");
    if (isUsbKind(d.kind)) {
        if (d.vid == 0 || d.pid == 0)
            add(hal2::Severity::Warning, "descriptor-vidpid",
                "USB adapter without VID/PID cannot be re-identified on replug");
        if (d.portPath.empty())
            add(hal2::Severity::Warning, "descriptor-port-path",
                "USB/serial adapter without a device path");
        if (d.serial.empty())
            add(hal2::Severity::Info, "descriptor-serial",
                "no serial number: identical adapters may swap identity");
    }
    if (isNetworkKind(d.kind)) {
        if (!d.ipAddress.empty() && !isPlausibleIpv4(d.ipAddress))
            add(hal2::Severity::Error, "descriptor-ip",
                "target IP '" + d.ipAddress + "' is not a valid IPv4 address");
        if (!d.portPath.empty())
            add(hal2::Severity::Info, "descriptor-port-path-network",
                "network adapter also carries a serial port path (ignored?)");
    }
    if (d.supportsRdm && d.kind != hal::AdapterKind::EnttecPro &&
        d.kind != hal::AdapterKind::EnttecProMk2 &&
        d.kind != hal::AdapterKind::ArtNet && d.kind != hal::AdapterKind::Sacn)
        add(hal2::Severity::Warning, "descriptor-rdm",
            std::string(hal::adapterKindName(d.kind)) +
                " cannot carry RDM but claims support");
    if (d.kind == hal::AdapterKind::VirtualDemo && d.supportsRdm)
        add(hal2::Severity::Warning, "descriptor-rdm",
            "virtual demo adapter cannot carry RDM");
    return out;
}

std::vector<hal2::Issue> checkSnapshot(const AdapterSample& s, std::int64_t nowMs) {
    std::vector<hal2::Issue> out;
    auto add = [&](hal2::Severity sev, const char* code, std::string msg) {
        out.push_back({sev, code, std::move(msg), s.adapterId});
    };
    if (s.outputEnabled && !s.connected)
        add(hal2::Severity::Error, "snapshot-enabled-disconnected",
            "output enabled while disconnected (enable gate violated)");
    if (s.framesSent > 0 && s.lastFrameMs < 0)
        add(hal2::Severity::Warning, "snapshot-no-last-frame",
            "frames sent but no last-frame timestamp recorded");
    if (s.lastFrameMs > nowMs)
        add(hal2::Severity::Warning, "snapshot-frame-future",
            "last-frame timestamp is in the future (clock mismatch?)");
    if (s.atMs > nowMs)
        add(hal2::Severity::Warning, "snapshot-future",
            "sample timestamp is in the future (clock mismatch?)");
    if (s.failSafeBlackouts > 0 && s.transportErrors == 0 && s.connected)
        add(hal2::Severity::Info, "snapshot-blackout-unexplained",
            "fail-safe blackouts without transport errors or disconnect");
    if (!s.connected && s.lastError.empty() && s.framesSent > 0)
        add(hal2::Severity::Info, "snapshot-disconnect-unexplained",
            "disconnected after sending frames, with no recorded error");
    return out;
}

// --- Error classification ---------------------------------------------------

const char* errorCategoryName(ErrorCategory c) {
    switch (c) {
        case ErrorCategory::None: return "none";
        case ErrorCategory::Permission: return "permission";
        case ErrorCategory::DeviceGone: return "device-gone";
        case ErrorCategory::Busy: return "busy";
        case ErrorCategory::Timeout: return "timeout";
        case ErrorCategory::InvalidConfig: return "invalid-config";
        case ErrorCategory::Network: return "network";
        case ErrorCategory::Unknown: return "unknown";
    }
    return "unknown";
}

ErrorCategory classifyError(const std::string& error) {
    if (hal2::trim(error).empty()) return ErrorCategory::None;
    auto has = [&](const char* needle) {
        return hal2::containsNoCase(error, needle);
    };
    if (has("permission") || has("access denied") || has("not permitted") ||
        has("eperm") || has("eacces"))
        return ErrorCategory::Permission;
    if (has("no such") || has("not found") || has("disconnected") ||
        has("device gone") || has("removed") || has("enoent") || has("enodev"))
        return ErrorCategory::DeviceGone;
    if (has("busy") || has("in use") || has("already open") || has("ebusy"))
        return ErrorCategory::Busy;
    if (has("timeout") || has("timed out") || has("etimedout"))
        return ErrorCategory::Timeout;
    if (has("invalid") || has("unsupported") || has("einval") ||
        has("bad address") || has("out of range"))
        return ErrorCategory::InvalidConfig;
    if (has("network") || has("unreachable") || has("socket") ||
        has("econnrefused") || has("enetunreach") || has("ehostunreach"))
        return ErrorCategory::Network;
    return ErrorCategory::Unknown;
}

const char* errorRemediation(ErrorCategory c) {
    switch (c) {
        case ErrorCategory::None: return "no error recorded";
        case ErrorCategory::Permission:
            return "check OS permissions/driver binding for the device, then replug";
        case ErrorCategory::DeviceGone:
            return "check the USB/network connection and replug; output stays OFF until re-enabled";
        case ErrorCategory::Busy:
            return "another application holds the device; close it and retry";
        case ErrorCategory::Timeout:
            return "device stopped responding; check cabling/power, then replug";
        case ErrorCategory::InvalidConfig:
            return "review adapter profile, universe/address mapping and port settings";
        case ErrorCategory::Network:
            return "check network interface, IP target and switch/VLAN for Art-Net/sACN";
        case ErrorCategory::Unknown:
            return "capture the full error text in a support bundle and inspect the timeline";
    }
    return "";
}

}  // namespace lumen::hal4
