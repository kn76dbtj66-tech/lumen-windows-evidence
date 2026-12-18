// LUMEN led8 sync/latency alignment. Planning only, demo mode: no output
// path, no clock access, no transmission (see common.hpp).
#include "lumen/led8/sync_timing.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace lumen::led8 {

double framePeriodMs(double fps) {
    return positiveFinite(fps) ? 1000.0 / fps : 0.0;
}

double phaseInFrameMs(double timeMs, double fps) {
    const double period = framePeriodMs(fps);
    if (period <= 0.0 || !std::isfinite(timeMs)) return 0.0;
    double p = std::fmod(timeMs, period);
    if (p < 0.0) p += period;
    return p;
}

double phaseFraction(double timeMs, double fps) {
    const double period = framePeriodMs(fps);
    if (period <= 0.0) return 0.0;
    return phaseInFrameMs(timeMs, fps) / period;
}

double phaseErrorDeg(double offsetMs, double fps) {
    const double period = framePeriodMs(fps);
    if (period <= 0.0 || !std::isfinite(offsetMs)) return 0.0;
    double deg = std::fmod(offsetMs / period * 360.0, 360.0);
    if (deg <= -180.0) deg += 360.0;
    if (deg > 180.0) deg -= 360.0;
    return deg;
}

double offsetMsForPhaseDeg(double deg, double fps) {
    const double period = framePeriodMs(fps);
    if (period <= 0.0 || !std::isfinite(deg)) return 0.0;
    return deg / 360.0 * period;
}

bool updateWouldTear(double timeMs, double fps, double blankingFraction) {
    if (framePeriodMs(fps) <= 0.0 || !finiteIn(blankingFraction, 0.0, 1.0) ||
        blankingFraction >= 1.0)
        return false;
    // Active scan occupies [0, 1-blanking) of the frame; an update landing
    // there is seen part-old / part-new.
    return phaseFraction(timeMs, fps) < 1.0 - blankingFraction;
}

int requiredBufferFrames(double jitterMs, double fps,
                         double safetyMarginMs) {
    const double period = framePeriodMs(fps);
    if (period <= 0.0 || !nonNegativeFinite(jitterMs) ||
        !nonNegativeFinite(safetyMarginMs))
        return 0;
    const double need = jitterMs + safetyMarginMs;
    if (need <= 0.0) return 0;
    // A jitter span of exactly one period still needs a whole frame held.
    return static_cast<int>(std::ceil(need / period - 1e-9));
}

double frameQuantizedDelayMs(double delayMs, double fps) {
    const double period = framePeriodMs(fps);
    if (period <= 0.0 || !positiveFinite(delayMs)) return 0.0;
    return std::ceil(delayMs / period - 1e-9) * period;
}

double driftMsOver(double driftPpm, double durationSec) {
    if (!std::isfinite(driftPpm) || !nonNegativeFinite(durationSec))
        return 0.0;
    return driftPpm * 1e-6 * durationSec * 1000.0;
}

std::optional<double> resyncIntervalSec(double driftPpm, double budgetMs) {
    if (!std::isfinite(driftPpm) || driftPpm == 0.0 ||
        !positiveFinite(budgetMs))
        return std::nullopt;
    // budgetMs = |ppm| * 1e-6 * t * 1000  =>  t = budget / (|ppm| * 1e-3)
    return budgetMs / (std::abs(driftPpm) * 1e-3);
}

SyncReport evaluateSync(const std::vector<SyncNode>& nodes,
                        const SyncSpec& spec) {
    SyncReport r;
    r.framePeriodMs = framePeriodMs(spec.fps);
    if (r.framePeriodMs <= 0.0) {
        addIssue(r.issues, Severity::Error, "sync.bad_fps",
                 "frame rate must be positive and finite");
        return r;
    }
    if (!nonNegativeFinite(spec.skewBudgetMs) ||
        !nonNegativeFinite(spec.showDurationMin) ||
        !nonNegativeFinite(spec.compensationStepMs) ||
        !nonNegativeFinite(spec.maxCompensationMs) ||
        !nonNegativeFinite(spec.jitterSafetyMarginMs)) {
        addIssue(r.issues, Severity::Error, "sync.bad_spec",
                 "skew budget, show duration, compensation step/limit and "
                 "jitter margin must be non-negative and finite");
        return r;
    }

    std::vector<SyncNode> valid;
    std::set<std::string> seen;
    for (const auto& n : nodes) {
        if (n.id.empty()) {
            addIssue(r.issues, Severity::Error, "sync.empty_id",
                     "sync node with empty id excluded");
            continue;
        }
        if (!seen.insert(n.id).second) {
            addIssue(r.issues, Severity::Error, "sync.duplicate_id",
                     "duplicate sync node id excluded", n.id);
            continue;
        }
        if (!nonNegativeFinite(n.latencyMs) ||
            !nonNegativeFinite(n.jitterMs) || !std::isfinite(n.driftPpm) ||
            n.bufferFrames < 0) {
            addIssue(r.issues, Severity::Error, "sync.bad_node",
                     "latency/jitter must be non-negative, drift finite, "
                     "buffer frames non-negative; node excluded",
                     n.id);
            continue;
        }
        valid.push_back(n);
    }
    if (valid.empty()) {
        addIssue(r.issues, Severity::Error, "sync.no_nodes",
                 "no valid sync nodes to align");
        return r;
    }

    const auto fastest = std::min_element(
        valid.begin(), valid.end(),
        [](const SyncNode& a, const SyncNode& b) {
            return a.latencyMs < b.latencyMs;
        });
    const auto slowest = std::max_element(
        valid.begin(), valid.end(),
        [](const SyncNode& a, const SyncNode& b) {
            return a.latencyMs < b.latencyMs;
        });
    r.fastestId = fastest->id;
    r.slowestId = slowest->id;
    r.rawSkewMs = slowest->latencyMs - fastest->latencyMs;

    double target = slowest->latencyMs;
    if (!spec.referenceId.empty()) {
        const auto ref = std::find_if(
            valid.begin(), valid.end(),
            [&](const SyncNode& n) { return n.id == spec.referenceId; });
        if (ref == valid.end()) {
            addIssue(r.issues, Severity::Error, "sync.unknown_reference",
                     "reference node not found; aligning to slowest instead",
                     spec.referenceId);
        } else {
            target = ref->latencyMs;
        }
    }
    r.alignmentTargetMs = target;

    std::vector<double> latencies;
    for (const auto& n : valid) latencies.push_back(n.latencyMs);
    r.meanLatencyMs = meanOf(latencies);
    r.latencyStdDevMs = stdDevOf(latencies);

    double compMin = 0.0, compMax = 0.0;
    bool first = true;
    r.allWithinBudget = true;
    for (const auto& n : valid) {
        NodeSync ns;
        ns.id = n.id;
        ns.latencyMs = n.latencyMs;
        ns.skewVsFastestMs = n.latencyMs - fastest->latencyMs;

        double delay = target - n.latencyMs;
        if (delay < 0.0) {
            // Slower than the reference: delay lines cannot advance it.
            addIssue(r.issues, Severity::Warning, "sync.slower_than_reference",
                     "node is slower than the alignment reference and "
                     "cannot be advanced; residual skew stands",
                     n.id);
            delay = 0.0;
        }
        if (spec.compensationStepMs > 0.0 && delay > 0.0)
            delay = std::ceil(delay / spec.compensationStepMs - 1e-9) *
                    spec.compensationStepMs;
        if (spec.maxCompensationMs > 0.0 &&
            delay > spec.maxCompensationMs) {
            addIssue(r.issues, Severity::Warning,
                     "sync.compensation_over_limit",
                     "required compensation delay exceeds the stated "
                     "hardware limit; clamped to the limit",
                     n.id);
            delay = spec.maxCompensationMs;
        }
        ns.compensationDelayMs = delay;
        ns.compensatedLatencyMs = n.latencyMs + delay;
        ns.residualVsTargetMs = ns.compensatedLatencyMs - target;
        ns.withinSkewBudget =
            std::abs(ns.residualVsTargetMs) <= spec.skewBudgetMs + 1e-9;
        if (!ns.withinSkewBudget) {
            r.allWithinBudget = false;
            addIssue(r.issues, Severity::Warning, "sync.residual_skew",
                     "residual skew after compensation exceeds the budget",
                     n.id);
        }

        ns.requiredBufferFrames = requiredBufferFrames(
            n.jitterMs, spec.fps, spec.jitterSafetyMarginMs);
        ns.bufferLatencyMs = ns.requiredBufferFrames * r.framePeriodMs;
        ns.bufferSufficient = n.bufferFrames >= ns.requiredBufferFrames;
        if (!ns.bufferSufficient)
            addIssue(r.issues, Severity::Warning, "sync.buffer_short",
                     "configured frame buffer cannot absorb the stated "
                     "jitter; expect dropped/repeated frames",
                     n.id);
        if (n.jitterMs > r.framePeriodMs)
            addIssue(r.issues, Severity::Warning, "sync.jitter_over_frame",
                     "peak-to-peak jitter exceeds one frame period", n.id);
        ns.worstCaseLatencyMs = ns.compensatedLatencyMs + ns.bufferLatencyMs;
        r.worstCaseLatencyMs =
            std::max(r.worstCaseLatencyMs, ns.worstCaseLatencyMs);

        const double drift =
            driftMsOver(n.driftPpm, spec.showDurationMin * 60.0);
        ns.driftOverShowMs = std::abs(drift);
        ns.driftFramesOverShow = ns.driftOverShowMs / r.framePeriodMs;
        if (ns.driftOverShowMs > spec.skewBudgetMs)
            addIssue(r.issues, Severity::Warning, "sync.drift_over_budget",
                     "free-running drift over the show exceeds the skew "
                     "budget; genlock or resync is needed",
                     n.id);

        if (first) {
            compMin = compMax = ns.compensatedLatencyMs;
            first = false;
        } else {
            compMin = std::min(compMin, ns.compensatedLatencyMs);
            compMax = std::max(compMax, ns.compensatedLatencyMs);
        }
        r.nodes.push_back(std::move(ns));
    }
    r.residualSkewMs = compMax - compMin;
    if (valid.size() == 1)
        addIssue(r.issues, Severity::Info, "sync.single_node",
                 "a single node is trivially in sync with itself");
    return r;
}

JitterStats analyseJitter(const std::vector<double>& samplesMs) {
    JitterStats s;
    std::vector<double> f;
    for (double x : samplesMs) {
        if (std::isfinite(x))
            f.push_back(x);
        else
            ++s.rejected;
    }
    s.count = f.size();
    if (s.rejected > 0)
        addIssue(s.issues, Severity::Warning, "jitter.rejected_samples",
                 "non-finite jitter samples were excluded");
    if (f.empty()) {
        addIssue(s.issues, Severity::Error, "jitter.no_samples",
                 "no finite jitter samples to analyse");
        return s;
    }
    s.meanMs = meanOf(f);
    s.stdDevMs = stdDevOf(f);
    const auto [lo, hi] = std::minmax_element(f.begin(), f.end());
    s.minMs = *lo;
    s.maxMs = *hi;
    s.peakToPeakMs = s.maxMs - s.minMs;
    s.p50Ms = percentileOf(f, 50.0);
    s.p95Ms = percentileOf(f, 95.0);
    s.p99Ms = percentileOf(f, 99.0);
    if (s.stdDevMs > 0.0)
        for (double x : f)
            if (std::abs(x - s.meanMs) > 3.0 * s.stdDevMs) ++s.outliers;
    if (s.outliers > 0)
        addIssue(s.issues, Severity::Warning, "jitter.outliers",
                 "samples beyond mean +/- 3 sigma present; size buffers "
                 "from percentiles, not the mean");
    return s;
}

LatencyChainReport evaluateLatencyChain(
    const std::vector<LatencyStage>& stages, double fps, double budgetMs) {
    LatencyChainReport r;
    const double period = framePeriodMs(fps);
    if (period <= 0.0) {
        addIssue(r.issues, Severity::Error, "latency.bad_fps",
                 "frame rate must be positive and finite");
        return r;
    }
    double running = 0.0, best = -1.0;
    for (const auto& st : stages) {
        if (!nonNegativeFinite(st.fixedMs) || !nonNegativeFinite(st.frames)) {
            addIssue(r.issues, Severity::Error, "latency.bad_stage",
                     "stage fixed delay and frames must be non-negative; "
                     "stage counted as zero",
                     st.name);
            r.stageMs.push_back(0.0);
            r.cumulativeMs.push_back(running);
            continue;
        }
        const double ms = st.fixedMs + st.frames * period;
        running += ms;
        r.stageMs.push_back(ms);
        r.cumulativeMs.push_back(running);
        if (ms > best) {
            best = ms;
            r.dominantStage = st.name;
        }
    }
    r.totalMs = running;
    r.totalFrames = running / period;
    r.dominantShare = running > 0.0 && best > 0.0 ? best / running : 0.0;
    r.withinBudget = budgetMs <= 0.0 || running <= budgetMs + 1e-9;
    if (!r.withinBudget)
        addIssue(r.issues, Severity::Warning, "latency.over_budget",
                 "latency chain total exceeds the stated budget");
    if (stages.empty())
        addIssue(r.issues, Severity::Warning, "latency.empty_chain",
                 "no latency stages given");
    return r;
}

LipSyncReport evaluateLipSync(double videoLatencyMs, double audioLatencyMs,
                              double toleranceMs) {
    LipSyncReport r;
    if (!nonNegativeFinite(videoLatencyMs) ||
        !nonNegativeFinite(audioLatencyMs) ||
        !nonNegativeFinite(toleranceMs)) {
        addIssue(r.issues, Severity::Error, "lipsync.bad_input",
                 "video/audio latency and tolerance must be non-negative");
        return r;
    }
    r.offsetMs = videoLatencyMs - audioLatencyMs;
    r.audioDelayNeededMs = std::max(0.0, r.offsetMs);
    r.residualOffsetMs = r.offsetMs - r.audioDelayNeededMs;
    r.withinTolerance = std::abs(r.residualOffsetMs) <= toleranceMs + 1e-9;
    if (r.offsetMs < 0.0)
        addIssue(r.issues, Severity::Warning, "lipsync.audio_late",
                 "audio is already later than video; delaying audio "
                 "cannot fix it -- delay video or shorten the audio path");
    if (!r.withinTolerance)
        addIssue(r.issues, Severity::Warning, "lipsync.out_of_tolerance",
                 "residual lip-sync offset exceeds the tolerance");
    return r;
}

// ------------------------------------------------------------------ export
std::string syncCsv(const SyncReport& report) {
    std::string out =
        "node,latency_ms,skew_vs_fastest_ms,compensation_delay_ms,"
        "compensated_latency_ms,residual_vs_target_ms,"
        "required_buffer_frames,buffer_latency_ms,worst_case_latency_ms,"
        "drift_over_show_ms,within_skew_budget,buffer_sufficient\n";
    for (const auto& n : report.nodes) {
        out += csvField(n.id) + "," + num(n.latencyMs) + "," +
               num(n.skewVsFastestMs) + "," + num(n.compensationDelayMs) +
               "," + num(n.compensatedLatencyMs) + "," +
               num(n.residualVsTargetMs) + "," +
               std::to_string(n.requiredBufferFrames) + "," +
               num(n.bufferLatencyMs) + "," + num(n.worstCaseLatencyMs) +
               "," + num(n.driftOverShowMs) + "," +
               (n.withinSkewBudget ? "yes" : "no") + "," +
               (n.bufferSufficient ? "yes" : "no") + "\n";
    }
    return out;
}

std::string syncJson(const SyncReport& report, const JitterStats& jitter,
                     const LatencyChainReport& chain) {
    std::string out = "{\"framePeriodMs\":" + num(report.framePeriodMs) +
                      ",\"alignmentTargetMs\":" +
                      num(report.alignmentTargetMs) + ",\"fastestId\":\"" +
                      jsonEscape(report.fastestId) + "\",\"slowestId\":\"" +
                      jsonEscape(report.slowestId) +
                      "\",\"rawSkewMs\":" + num(report.rawSkewMs) +
                      ",\"residualSkewMs\":" + num(report.residualSkewMs) +
                      ",\"worstCaseLatencyMs\":" +
                      num(report.worstCaseLatencyMs) +
                      ",\"allWithinBudget\":" +
                      (report.allWithinBudget ? "true" : "false") +
                      ",\"nodes\":[";
    bool first = true;
    for (const auto& n : report.nodes) {
        if (!first) out += ",";
        first = false;
        out += "{\"id\":\"" + jsonEscape(n.id) +
               "\",\"latencyMs\":" + num(n.latencyMs) +
               ",\"compensationDelayMs\":" + num(n.compensationDelayMs) +
               ",\"residualVsTargetMs\":" + num(n.residualVsTargetMs) +
               ",\"requiredBufferFrames\":" +
               std::to_string(n.requiredBufferFrames) +
               ",\"driftOverShowMs\":" + num(n.driftOverShowMs) + "}";
    }
    out += "],\"jitter\":{\"count\":" + std::to_string(jitter.count) +
           ",\"meanMs\":" + num(jitter.meanMs) +
           ",\"p95Ms\":" + num(jitter.p95Ms) +
           ",\"peakToPeakMs\":" + num(jitter.peakToPeakMs) +
           "},\"latencyChain\":{\"totalMs\":" + num(chain.totalMs) +
           ",\"totalFrames\":" + num(chain.totalFrames) +
           ",\"dominantStage\":\"" + jsonEscape(chain.dominantStage) +
           "\"}}";
    return out;
}

std::string syncReportText(const SyncReport& report,
                           const JitterStats& jitter,
                           const LatencyChainReport& chain) {
    std::string out = "LUMEN led8 sync plan (demo, planning only)\n";
    out += "frame period " + num(report.framePeriodMs) +
           " ms, align to " + num(report.alignmentTargetMs) + " ms (" +
           report.slowestId + " slowest, " + report.fastestId +
           " fastest)\n";
    out += "raw skew " + num(report.rawSkewMs) + " ms -> residual " +
           num(report.residualSkewMs) + " ms; worst-case latency " +
           num(report.worstCaseLatencyMs) + " ms\n";
    for (const auto& n : report.nodes)
        out += "  " + n.id + ": latency " + num(n.latencyMs) +
               " ms, delay +" + num(n.compensationDelayMs) +
               " ms, buffer " + std::to_string(n.requiredBufferFrames) +
               " frame(s), drift/show " + num(n.driftOverShowMs) + " ms\n";
    out += "jitter: n=" + std::to_string(jitter.count) + " mean " +
           num(jitter.meanMs) + " ms p95 " + num(jitter.p95Ms) +
           " ms peak-to-peak " + num(jitter.peakToPeakMs) + " ms\n";
    out += "latency chain: " + num(chain.totalMs) + " ms (" +
           num(chain.totalFrames) + " frames), dominant stage " +
           chain.dominantStage + "\n";
    for (const auto& i : report.issues)
        out += std::string("[") + toString(i.severity) + "] " + i.code +
               (i.subjectId.empty() ? "" : " (" + i.subjectId + ")") + ": " +
               i.message + "\n";
    return out;
}

std::string explainSync(const SyncReport& report) {
    if (report.nodes.empty())
        return "No valid sync nodes: give each processor/wall path a "
               "planning latency first.";
    std::string out = "Raw skew across " +
                      std::to_string(report.nodes.size()) + " path(s) is " +
                      num(report.rawSkewMs) + " ms (" + report.fastestId +
                      " fastest, " + report.slowestId +
                      " slowest). Delaying the faster paths to the " +
                      num(report.alignmentTargetMs) +
                      " ms target leaves " + num(report.residualSkewMs) +
                      " ms residual skew";
    out += report.allWithinBudget
               ? ", inside budget. "
               : ", outside budget for at least one path -- a finer delay "
                 "step or aligning to a different reference would help. ";
    const NodeSync* worstDrift = &report.nodes.front();
    const NodeSync* worstBuffer = &report.nodes.front();
    for (const auto& n : report.nodes) {
        if (n.driftOverShowMs > worstDrift->driftOverShowMs) worstDrift = &n;
        if (n.requiredBufferFrames > worstBuffer->requiredBufferFrames)
            worstBuffer = &n;
    }
    if (worstDrift->driftOverShowMs > 0.0)
        out += "Largest free-running drift is " + worstDrift->id + " at " +
               num(worstDrift->driftOverShowMs) +
               " ms over the show; genlock it or plan resyncs. ";
    if (worstBuffer->requiredBufferFrames > 0)
        out += "Jitter needs up to " +
               std::to_string(worstBuffer->requiredBufferFrames) +
               " frame(s) of buffer (" + worstBuffer->id +
               "), which is already counted in the " +
               num(report.worstCaseLatencyMs) + " ms worst-case latency.";
    return out;
}

}  // namespace lumen::led8
