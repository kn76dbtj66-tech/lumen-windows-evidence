// LUMEN diag2: combined diagnostics session + report implementation.
#include "lumen/diag2/report.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::diag2 {
namespace {

std::string num(double v, const char* pattern = "%.3f") {
    char buf[64];
    std::snprintf(buf, sizeof buf, pattern, v);
    return buf;
}

std::string jsonEscape(const std::string& s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", c);
                    out += buf;
                } else out += c;
        }
    }
    return out;
}

int severityRank(Severity s) {
    return s == Severity::Blocker ? 0 : s == Severity::Warning ? 1 : 2;
}

}  // namespace

const char* DiagReport::grade() const {
    if (healthScore >= 90) return "A";
    if (healthScore >= 75) return "B";
    if (healthScore >= 60) return "C";
    if (healthScore >= 40) return "D";
    return "F";
}

FrameAnalysis DiagnosticsSession::observe(const core::FrameSnapshot& snap) {
    timing_.observe(snap.timeSeconds);
    return monitor_.observe(snap);
}

void DiagnosticsSession::reset() {
    monitor_.reset();
    timing_.reset();
}

DiagReport DiagnosticsSession::report(double nowSeconds,
                                      double timingWindowSeconds) const {
    DiagReport r;
    r.framesObserved = monitor_.framesObserved();
    if (monitor_.latest()) { r.hasFrame = true; r.latest = *monitor_.latest(); }
    if (monitor_.lastDiff()) { r.hasDiff = true; r.lastDiff = *monitor_.lastDiff(); }
    r.timing = timing_.statsForWindow(timingWindowSeconds);
    r.issues = monitor_.issues(nowSeconds);
    // Timing findings join the same issue list with stable codes.
    const TimingStats& t = r.timing;
    if (t.stallCount > 0)
        r.issues.push_back({Severity::Warning, "timing.stall",
                            std::to_string(t.stallCount) + " frame stall(s), longest " +
                                num(t.longestStallSeconds * 1000.0, "%.1f") +
                                " ms (target " +
                                num(t.targetPeriodSeconds * 1000.0, "%.1f") + " ms)",
                            0, 0});
    if (t.intervals >= 20 && t.lateFraction() > 0.05)
        r.issues.push_back({Severity::Warning, "timing.late_frames",
                            num(t.lateFraction() * 100.0, "%.1f") +
                                "% of frames late (p95 " +
                                num(t.p95 * 1000.0, "%.1f") + " ms)",
                            0, 0});
    if (t.droppedEstimate > 0)
        r.issues.push_back({Severity::Info, "timing.dropped_estimate",
                            "Estimated " + std::to_string(t.droppedEstimate) +
                                " dropped frame(s) inside long gaps",
                            0, 0});
    if (timing_.rejected() > 0)
        r.issues.push_back({Severity::Info, "timing.out_of_order",
                            std::to_string(timing_.rejected()) +
                                " out-of-order timestamp(s) rejected",
                            0, 0});
    std::sort(r.issues.begin(), r.issues.end(), [](const Issue& a, const Issue& b) {
        if (severityRank(a.severity) != severityRank(b.severity))
            return severityRank(a.severity) < severityRank(b.severity);
        if (a.universe != b.universe) return a.universe < b.universe;
        if (a.channel != b.channel) return a.channel < b.channel;
        return a.code < b.code;
    });
    for (const Issue& i : r.issues) {
        if (i.severity == Severity::Blocker) ++r.blockers;
        else if (i.severity == Severity::Warning) ++r.warnings;
        else ++r.infos;
    }
    // Health: issue deductions blended with timing health. A blocker caps
    // the grade no matter how clean the timing is.
    double score = 100.0 - 25.0 * double(r.blockers) -
                   6.0 * double(std::min<std::size_t>(r.warnings, 8)) -
                   1.0 * double(std::min<std::size_t>(r.infos, 5));
    if (t.intervals > 0) score = 0.7 * score + 0.3 * double(t.healthScore);
    if (r.blockers > 0) score = std::min(score, 59.0);
    r.healthScore = int(std::lround(std::clamp(score, 0.0, 100.0)));
    return r;
}

std::string toText(const DiagReport& r) {
    std::string out = "LUMEN diagnostics: health " +
                      std::to_string(r.healthScore) + "/100 (grade " + r.grade() +
                      "), " + std::to_string(r.framesObserved) + " frame(s), " +
                      std::to_string(r.blockers) + " blocker(s), " +
                      std::to_string(r.warnings) + " warning(s), " +
                      std::to_string(r.infos) + " info\n";
    if (r.hasFrame) {
        const FrameAnalysis& f = r.latest;
        out += "DMX: " + std::to_string(f.universes.size()) + " universe(s), " +
               std::to_string(f.totalActive) + "/" +
               std::to_string(f.totalChannels) + " channels active (" +
               num(f.activeFraction() * 100.0, "%.1f") + "%), peak " +
               std::to_string(f.peak) + ", grand master " +
               num(f.grandMaster * 100.0, "%.0f") + "%" +
               (f.blackout ? ", BLACKOUT" : "") + "\n";
        for (const UniverseStats& u : f.universes)
            out += "  U" + std::to_string(u.universe) + ": active " +
                   std::to_string(u.active) + ", full " + std::to_string(u.full) +
                   ", mean " + num(u.mean, "%.1f") + ", entropy " +
                   num(u.entropyBits, "%.2f") + " bits, " +
                   std::to_string(u.runs.size()) + " run(s)" +
                   (u.hasRequested
                        ? ", master transmission " +
                              num(u.masterTransmission * 100.0, "%.0f") + "%"
                        : "") +
                   "\n";
    }
    if (r.hasDiff)
        out += "Last frame diff: " + std::to_string(r.lastDiff.changed) +
               " changed (" + std::to_string(r.lastDiff.turnedOn) + " on, " +
               std::to_string(r.lastDiff.turnedOff) + " off), max delta " +
               std::to_string(r.lastDiff.maxAbsDelta) + "\n";
    const TimingStats& t = r.timing;
    if (t.intervals > 0)
        out += "Timing: " + num(t.fpsMedian, "%.1f") + " fps median (target " +
               num(1.0 / t.targetPeriodSeconds, "%.1f") + "), p95 " +
               num(t.p95 * 1000.0, "%.1f") + " ms, jitter " +
               num(t.jitter * 1000.0, "%.2f") + " ms, late " +
               std::to_string(t.lateCount) + ", stalls " +
               std::to_string(t.stallCount) + ", dropped est. " +
               std::to_string(t.droppedEstimate) + ", timing health " +
               std::to_string(t.healthScore) + " (" + t.grade() + ")\n";
    for (const Issue& i : r.issues)
        out += "[" + std::string(toString(i.severity)) + "] " + i.code + ": " +
               i.message + "\n";
    return out;
}

std::string toJson(const DiagReport& r) {
    std::string out = "{\"healthScore\":" + std::to_string(r.healthScore) +
                      ",\"grade\":\"" + r.grade() + "\"" +
                      ",\"framesObserved\":" + std::to_string(r.framesObserved) +
                      ",\"blockers\":" + std::to_string(r.blockers) +
                      ",\"warnings\":" + std::to_string(r.warnings) +
                      ",\"infos\":" + std::to_string(r.infos);
    if (r.hasFrame) {
        out += ",\"dmx\":{\"universes\":" +
               std::to_string(r.latest.universes.size()) +
               ",\"totalActive\":" + std::to_string(r.latest.totalActive) +
               ",\"totalChannels\":" + std::to_string(r.latest.totalChannels) +
               ",\"peak\":" + std::to_string(r.latest.peak) +
               ",\"blackout\":" + (r.latest.blackout ? "true" : "false") +
               ",\"darkWhileRequested\":" +
               (r.latest.darkWhileRequested ? "true" : "false") + "}";
    }
    const TimingStats& t = r.timing;
    out += ",\"timing\":{\"intervals\":" + std::to_string(t.intervals) +
           ",\"fpsMedian\":" + num(t.fpsMedian) +
           ",\"medianMs\":" + num(t.median * 1000.0) +
           ",\"p95Ms\":" + num(t.p95 * 1000.0) +
           ",\"p99Ms\":" + num(t.p99 * 1000.0) +
           ",\"jitterMs\":" + num(t.jitter * 1000.0) +
           ",\"lateCount\":" + std::to_string(t.lateCount) +
           ",\"stallCount\":" + std::to_string(t.stallCount) +
           ",\"droppedEstimate\":" + std::to_string(t.droppedEstimate) +
           ",\"healthScore\":" + std::to_string(t.healthScore) + "}";
    out += ",\"issues\":[";
    bool first = true;
    for (const Issue& i : r.issues) {
        if (!first) out += ",";
        first = false;
        out += "{\"severity\":\"" + std::string(toString(i.severity)) +
               "\",\"code\":\"" + jsonEscape(i.code) + "\",\"message\":\"" +
               jsonEscape(i.message) + "\",\"universe\":" +
               std::to_string(i.universe) + ",\"channel\":" +
               std::to_string(i.channel) + "}";
    }
    out += "]}";
    return out;
}

std::vector<std::string> explain(const DiagReport& r) {
    std::vector<std::string> out;
    for (const Issue& i : r.issues) {
        const std::string& c = i.code;
        if (c == "dmx.dark_while_requested")
            out.push_back("Stage is dark but a look is requested: check blackout "
                          "and grand master before touching fixtures.");
        else if (c == "dmx.stuck_channel")
            out.push_back(i.message +
                          " -- check for a parked channel, a held executor, or "
                          "an LTP source that stopped updating.");
        else if (c == "dmx.flicker")
            out.push_back(i.message +
                          " -- check for two sources fighting (HTP/LTP merge), "
                          "a strobe effect left running, or audio-reactive "
                          "modulation at full depth.");
        else if (c == "dmx.saturation")
            out.push_back(i.message +
                          " -- many channels at full usually means an "
                          "over-driven look or a highlight/identify mode left on.");
        else if (c == "dmx.suppressed_by_master")
            out.push_back(i.message +
                          " -- raise the grand master if the look should be "
                          "visible at full strength.");
        else if (c == "dmx.rapid_change")
            out.push_back(i.message +
                          " -- expected on a snap cue or blackout; otherwise "
                          "look for a chase or effect restarting.");
        else if (c == "timing.stall")
            out.push_back(i.message +
                          " -- a stall this long is visible as a freeze; look "
                          "for UI-thread work, disk I/O or GC-style pauses in "
                          "the output loop.");
        else if (c == "timing.late_frames")
            out.push_back(i.message +
                          " -- sustained lateness makes fades steppy; check "
                          "CPU load and reduce per-frame work or universe count.");
        else if (c == "timing.dropped_estimate")
            out.push_back(i.message +
                          " -- dropped frames inside gaps are estimated from "
                          "the target period, not counted from hardware.");
        else if (c == "timing.out_of_order")
            out.push_back(i.message +
                          " -- the clock feeding diagnostics went backwards; "
                          "use a monotonic clock for frame timestamps.");
        else if (c == "dmx.all_zero")
            out.push_back("Nothing is requested and output is zero: this is "
                          "the expected idle state.");
        // ".more" roll-ups are already explained by their base code lines.
    }
    if (r.timing.intervals > 0 && r.timing.stallCount == 0 &&
        r.timing.lateFraction() <= 0.05)
        out.push_back("Frame timing is healthy: " + num(r.timing.fpsMedian, "%.1f") +
                      " fps median, p95 " + num(r.timing.p95 * 1000.0, "%.1f") +
                      " ms.");
    if (out.empty())
        out.push_back("All clear: no DMX or timing findings.");
    return out;
}

}  // namespace lumen::diag2
