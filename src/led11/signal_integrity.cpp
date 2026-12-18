#include "lumen/led11/signal_integrity.hpp"

namespace lumen::led11 {

IssueList validateLink(const LinkSpec& link) {
    IssueList issues;
    if (!nonNegativeFinite(link.lengthM))
        addIssue(issues, Severity::Error, "signal.length",
                 "length must be non-negative", link.id);
    if (!nonNegativeFinite(link.attenuationDbPerKm))
        addIssue(issues, Severity::Error, "signal.attenuation",
                 "attenuation must be non-negative", link.id);
    if (link.connectors < 0 || link.splices < 0)
        addIssue(issues, Severity::Error, "signal.counts",
                 "connector/splice counts must be non-negative", link.id);
    if (!nonNegativeFinite(link.connectorLossDb) ||
        !nonNegativeFinite(link.spliceLossDb))
        addIssue(issues, Severity::Error, "signal.fixed_loss",
                 "connector/splice losses must be non-negative", link.id);
    if (!std::isfinite(link.txPowerDbm) || !std::isfinite(link.rxSensitivityDbm))
        addIssue(issues, Severity::Error, "signal.power",
                 "tx power and sensitivity must be finite", link.id);
    if (!nonNegativeFinite(link.requiredMarginDb))
        addIssue(issues, Severity::Error, "signal.margin",
                 "required margin must be non-negative", link.id);
    return issues;
}

static double fixedLossDb(const LinkSpec& l) {
    return l.connectors * l.connectorLossDb + l.splices * l.spliceLossDb;
}

LinkBudget analyzeLink(const LinkSpec& link) {
    LinkBudget b;
    b.issues = validateLink(link);
    if (hasErrors(b.issues)) return b;
    b.ok = true;
    b.fiberLossDb = link.attenuationDbPerKm * link.lengthM / 1000.0;
    b.fixedLossDb = fixedLossDb(link);
    b.totalLossDb = b.fiberLossDb + b.fixedLossDb;
    b.receivedDbm = link.txPowerDbm - b.totalLossDb;
    b.marginDb = b.receivedDbm - link.rxSensitivityDbm;
    b.spareDb = b.marginDb - link.requiredMarginDb;
    b.meetsMargin = b.spareDb >= 0.0;
    if (b.marginDb < 0.0)
        addIssue(b.issues, Severity::Error, "signal.below_sensitivity",
                 "received power is below receiver sensitivity", link.id);
    else if (!b.meetsMargin)
        addIssue(b.issues, Severity::Warning, "signal.margin_short",
                 "link works but holds less than the required margin", link.id);
    return b;
}

std::optional<double> maxLinkLengthM(const LinkSpec& link) {
    if (hasErrors(validateLink(link))) return std::nullopt;
    const double budgetDb = link.txPowerDbm - link.rxSensitivityDbm -
                            link.requiredMarginDb - fixedLossDb(link);
    if (budgetDb < 0.0) return std::nullopt;          // fixed losses bust it
    if (link.attenuationDbPerKm <= 0.0) return std::nullopt;  // unbounded
    return budgetDb / link.attenuationDbPerKm * 1000.0;
}

double dbmToMw(double dbm) {
    if (!std::isfinite(dbm)) return 0.0;
    return std::pow(10.0, dbm / 10.0);
}
double mwToDbm(double mw) {
    if (!positiveFinite(mw)) return -300.0;  // documented floor, never NaN
    return 10.0 * std::log10(mw);
}

JitterBudget analyzeJitter(const JitterSpec& spec) {
    JitterBudget b;
    if (!positiveFinite(spec.bitrateGbps))
        addIssue(b.issues, Severity::Error, "signal.bitrate",
                 "bitrate must be positive");
    if (!nonNegativeFinite(spec.berQ))
        addIssue(b.issues, Severity::Error, "signal.ber_q",
                 "BER Q factor must be non-negative");
    std::size_t dropped = 0;
    double rjSq = 0.0, dj = 0.0;
    for (double v : spec.randomPs) {
        if (nonNegativeFinite(v)) rjSq += v * v; else ++dropped;
    }
    for (double v : spec.deterministicPs) {
        if (nonNegativeFinite(v)) dj += v; else ++dropped;
    }
    if (dropped)
        addIssue(b.issues, Severity::Warning, "signal.jitter_dropped",
                 num(static_cast<double>(dropped)) +
                     " invalid jitter contributor(s) excluded");
    if (hasErrors(b.issues)) return b;
    b.ok = true;
    b.unitIntervalPs = 1000.0 / spec.bitrateGbps;
    b.randomRmsPs = std::sqrt(rjSq);
    b.deterministicPpPs = dj;
    b.totalPpPs = dj + 2.0 * spec.berQ * b.randomRmsPs;
    b.totalUi01 = b.totalPpPs / b.unitIntervalPs;
    b.eyeOpening01 = 1.0 - b.totalUi01;
    if (b.eyeOpening01 <= 0.0)
        addIssue(b.issues, Severity::Error, "signal.eye_closed",
                 "total jitter closes the eye at this bitrate/BER");
    else if (b.eyeOpening01 < 0.3)
        addIssue(b.issues, Severity::Warning, "signal.eye_narrow",
                 "eye opening below 30% of a unit interval");
    return b;
}

std::optional<double> maxBitrateGbps(double totalJitterPpPs, double minEye01) {
    if (!positiveFinite(totalJitterPpPs) || !finiteIn(minEye01, 0.0, 1.0) ||
        minEye01 >= 1.0)
        return std::nullopt;
    const double minUiPs = totalJitterPpPs / (1.0 - minEye01);
    return 1000.0 / minUiPs;
}

double berForQ(double q) {
    if (!std::isfinite(q)) return 0.0;
    return 0.5 * std::erfc(q / std::sqrt(2.0));
}
std::optional<double> qForBer(double ber) {
    if (!std::isfinite(ber) || ber <= 0.0 || ber >= 0.5) return std::nullopt;
    double lo = 0.0, hi = 15.0;
    if (berForQ(hi) > ber) return std::nullopt;  // below reachable floor
    for (int i = 0; i < 200; ++i) {
        const double mid = 0.5 * (lo + hi);
        if (berForQ(mid) > ber) lo = mid; else hi = mid;
    }
    return 0.5 * (lo + hi);
}

RepeaterPlan planRepeaters(double totalLengthM, double maxSegmentM) {
    RepeaterPlan p;
    if (!nonNegativeFinite(totalLengthM))
        addIssue(p.issues, Severity::Error, "signal.total_length",
                 "total length must be non-negative");
    if (!positiveFinite(maxSegmentM))
        addIssue(p.issues, Severity::Error, "signal.max_segment",
                 "max segment length must be positive");
    if (hasErrors(p.issues)) return p;
    p.ok = true;
    p.segments = totalLengthM <= 0.0
        ? 1
        : static_cast<int>(std::ceil(totalLengthM / maxSegmentM - 1e-12));
    if (p.segments < 1) p.segments = 1;
    p.repeaters = p.segments - 1;
    p.segmentLengthM = totalLengthM / p.segments;
    for (int i = 1; i < p.segments; ++i)
        p.positionsM.push_back(p.segmentLengthM * i);
    return p;
}

DiversityReport analyzeDiversity(const PathPair& pair) {
    DiversityReport r;
    r.primary = analyzeLink(pair.primary);
    r.secondary = analyzeLink(pair.secondary);
    for (auto& i : r.primary.issues) r.issues.push_back(i);
    for (auto& i : r.secondary.issues) r.issues.push_back(i);
    const double shorter = std::min(pair.primary.lengthM, pair.secondary.lengthM);
    if (!nonNegativeFinite(pair.sharedLengthM) || pair.sharedLengthM > shorter)
        addIssue(r.issues, Severity::Error, "signal.shared_route",
                 "shared length must be within the shorter path");
    if (!r.primary.ok || !r.secondary.ok || hasErrors(r.issues)) {
        // Below-sensitivity is an Error on a leg but the report is still
        // meaningful; only structural invalidity blocks it.
        const bool structural =
            !r.primary.ok || !r.secondary.ok ||
            [&] { for (auto& i : r.issues)
                      if (i.code == "signal.shared_route") return true;
                  return false; }();
        if (structural) return r;
    }
    r.ok = true;
    r.disjoint01 = shorter > 0.0 ? 1.0 - pair.sharedLengthM / shorter : 1.0;
    r.worstMarginDb = std::min(r.primary.marginDb, r.secondary.marginDb);
    r.bothMeetMargin = r.primary.meetsMargin && r.secondary.meetsMargin;
    if (pair.sharedLengthM > 0.0)
        addIssue(r.issues, Severity::Warning, "signal.shared_route_present",
                 "paths share route: one cut can kill both legs");
    if (!r.bothMeetMargin)
        addIssue(r.issues, Severity::Warning, "signal.weak_leg",
                 "at least one leg holds less than the required margin");
    return r;
}

std::string linkCsv(const std::vector<LinkSpec>& links) {
    std::string out =
        "id,length_m,total_loss_db,received_dbm,margin_db,spare_db,meets_margin\n";
    for (const auto& l : links) {
        const auto b = analyzeLink(l);
        out += csvField(l.id) + ',' + num(l.lengthM) + ',' +
               num(b.totalLossDb) + ',' + num(b.receivedDbm) + ',' +
               num(b.marginDb) + ',' + num(b.spareDb) + ',' +
               (b.meetsMargin ? "true" : "false") + '\n';
    }
    return out;
}
std::string signalJson(const LinkSpec& link, const LinkBudget& budget,
                       const JitterBudget& jitter) {
    return "{\"id\":\"" + jsonEscape(link.id) +
           "\",\"lengthM\":" + num(link.lengthM) +
           ",\"totalLossDb\":" + num(budget.totalLossDb) +
           ",\"receivedDbm\":" + num(budget.receivedDbm) +
           ",\"marginDb\":" + num(budget.marginDb) +
           ",\"meetsMargin\":" + (budget.meetsMargin ? "true" : "false") +
           ",\"jitterPpPs\":" + num(jitter.totalPpPs) +
           ",\"eyeOpening\":" + num(jitter.eyeOpening01) + "}";
}
std::string signalReport(const LinkSpec& link, const LinkBudget& budget,
                         const JitterBudget& jitter,
                         const RepeaterPlan& repeaters) {
    std::string out = "Signal integrity plan (demo, planning only)\n";
    out += "Link " + link.id + ": " + num(link.lengthM) + " m, loss " +
           num(budget.totalLossDb) + " dB, received " +
           num(budget.receivedDbm) + " dBm, margin " + num(budget.marginDb) +
           " dB (required " + num(link.requiredMarginDb) + " dB)\n";
    out += "Jitter: " + num(jitter.totalPpPs) + " ps p-p of " +
           num(jitter.unitIntervalPs) + " ps UI, eye opening " +
           num(jitter.eyeOpening01 * 100.0) + "%\n";
    out += "Repeaters: " + num(repeaters.repeaters) + " (" +
           num(repeaters.segments) + " segments of " +
           num(repeaters.segmentLengthM) + " m)\n";
    for (const auto& i : budget.issues)
        out += std::string("[") + toString(i.severity) + "] " + i.code +
               ": " + i.message + "\n";
    for (const auto& i : jitter.issues)
        out += std::string("[") + toString(i.severity) + "] " + i.code +
               ": " + i.message + "\n";
    return out;
}
std::string explainSignalAI(const LinkBudget& budget, const JitterBudget& jitter) {
    if (!budget.ok) return "Link budget is invalid; fix the reported issues first.";
    std::string out = "The link arrives at " + num(budget.receivedDbm) +
        " dBm with " + num(budget.marginDb) + " dB of margin";
    out += budget.meetsMargin ? ", meeting the reserve requirement"
                              : ", short of the reserve requirement";
    if (jitter.ok)
        out += "; jitter leaves " + num(jitter.eyeOpening01 * 100.0) +
               "% of the eye open";
    out += ". Suggestion only; applying it is an explicit operator action.";
    return out;
}

}  // namespace lumen::led11
