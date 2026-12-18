// LUMEN hal8 rfplan implementation. Planning arithmetic only: no radio is
// opened, no spectrum scanned, nothing transmitted (AGENTS.md S39).
#include "lumen/hal8/rfplan.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numeric>

namespace lumen::hal8 {
namespace {

hal2::Issue issue(hal2::Severity sev, const char* code, std::string msg, std::string ctx) {
    return {sev, code, std::move(msg), std::move(ctx)};
}
std::string fmt(const char* pattern, double a) {
    char buf[160];
    std::snprintf(buf, sizeof buf, pattern, a);
    return buf;
}
LinkVerdict verdictFromRank(int r) {
    return r <= 0 ? LinkVerdict::Robust
         : r == 1 ? LinkVerdict::Marginal
         : r == 2 ? LinkVerdict::Fragile : LinkVerdict::Unusable;
}

}  // namespace

const char* rfBandName(RfBand b) {
    switch (b) {
        case RfBand::Mhz868: return "868MHz";
        case RfBand::Mhz900: return "900MHz";
        case RfBand::Ghz24: return "2.4GHz";
        case RfBand::Ghz58: return "5.8GHz";
    }
    return "?";
}
std::pair<double, double> rfBandRangeMHz(RfBand b) {
    switch (b) {
        case RfBand::Mhz868: return {863.0, 870.0};
        case RfBand::Mhz900: return {902.0, 928.0};
        case RfBand::Ghz24: return {2400.0, 2483.5};
        case RfBand::Ghz58: return {5725.0, 5875.0};
    }
    return {0.0, 0.0};
}
const char* rfRegionName(RfRegion r) {
    switch (r) {
        case RfRegion::Eu: return "EU";
        case RfRegion::Us: return "US";
        case RfRegion::Jp: return "JP";
        case RfRegion::Other: return "other";
    }
    return "?";
}
double eirpCapDbm(RfBand b, RfRegion r) {
    // Heuristic planning caps (dBm EIRP); verify against local rules.
    switch (b) {
        case RfBand::Mhz868: return r == RfRegion::Eu ? 14.0 : 20.0;
        case RfBand::Mhz900: return r == RfRegion::Us ? 36.0 : 20.0;
        case RfBand::Ghz24:
            return r == RfRegion::Eu ? 20.0 : r == RfRegion::Jp ? 20.0 : 36.0;
        case RfBand::Ghz58: return r == RfRegion::Eu ? 23.0 : 36.0;
    }
    return 20.0;
}

double freeSpacePathLossDb(double freqMHz, double distanceM) {
    if (freqMHz <= 0.0 || distanceM <= 0.0)
        return std::numeric_limits<double>::infinity();
    return 32.44 + 20.0 * std::log10(freqMHz) + 20.0 * std::log10(distanceM / 1000.0);
}
double fresnelRadiusM(double freqMHz, double d1M, double d2M) {
    if (freqMHz <= 0.0 || d1M <= 0.0 || d2M <= 0.0) return 0.0;
    const double lambdaM = 299.792458 / freqMHz;  // c / f, f in MHz
    return std::sqrt(lambdaM * d1M * d2M / (d1M + d2M));
}
double requiredClearanceM(double freqMHz, double d1M, double d2M) {
    return 0.6 * fresnelRadiusM(freqMHz, d1M, d2M);
}
double maxRangeM(double freqMHz, double eirpDbm, double rxGainDbi,
                 double cableLossDb, double rxSensitivityDbm, double marginDb) {
    if (freqMHz <= 0.0) return 0.0;
    const double budgetDb = eirpDbm + rxGainDbi - cableLossDb - rxSensitivityDbm - marginDb;
    const double distKm = std::pow(10.0, (budgetDb - 32.44 - 20.0 * std::log10(freqMHz)) / 20.0);
    return distKm * 1000.0;
}

const char* linkVerdictName(LinkVerdict v) {
    switch (v) {
        case LinkVerdict::Robust: return "robust";
        case LinkVerdict::Marginal: return "marginal";
        case LinkVerdict::Fragile: return "fragile";
        case LinkVerdict::Unusable: return "unusable";
    }
    return "?";
}

LinkBudget evaluateLink(const RfLink& link, RfRegion region) {
    LinkBudget out;
    out.fsplDb = freeSpacePathLossDb(link.centreMHz, link.distanceM);
    out.eirpDbm = link.txPowerDbm + link.txGainDbi;
    out.rxPowerDbm = out.eirpDbm - out.fsplDb + link.rxGainDbi - link.cableLossDb;
    out.fadeMarginDb = out.rxPowerDbm - link.rxSensitivityDbm;
    const double half = link.distanceM / 2.0;
    out.fresnelM = fresnelRadiusM(link.centreMHz, half, half);
    const double req = requiredClearanceM(link.centreMHz, half, half);
    out.clearanceRatio = req > 0.0 ? link.clearanceM / req : 1.0;

    int rank = out.fadeMarginDb >= 15.0 ? 0
             : out.fadeMarginDb >= 8.0  ? 1
             : out.fadeMarginDb >= 0.0  ? 2 : 3;
    if (out.clearanceRatio < 0.5) rank += 2;       // <30% of first zone free
    else if (out.clearanceRatio < 1.0) rank += 1;  // below 60% target
    out.verdict = verdictFromRank(std::min(rank, 3));

    const auto [lo, hi] = rfBandRangeMHz(link.band);
    if (link.centreMHz < lo || link.centreMHz > hi)
        out.issues.push_back(issue(hal2::Severity::Error, "rf.centre-out-of-band",
            "centre " + fmt("%.1f", link.centreMHz) + " MHz outside " +
            rfBandName(link.band) + " planning range", link.id));
    if (link.bandwidthMHz <= 0.0)
        out.issues.push_back(issue(hal2::Severity::Error, "rf.bad-bandwidth",
            "occupied bandwidth must be positive", link.id));
    else if (link.centreMHz - link.bandwidthMHz / 2.0 < lo ||
             link.centreMHz + link.bandwidthMHz / 2.0 > hi)
        out.issues.push_back(issue(hal2::Severity::Warning, "rf.channel-straddles-band-edge",
            "channel edges extend beyond the band planning range", link.id));
    const double cap = eirpCapDbm(link.band, region);
    if (out.eirpDbm > cap)
        out.issues.push_back(issue(hal2::Severity::Error, "rf.eirp-over-cap",
            "EIRP " + fmt("%.1f", out.eirpDbm) + " dBm over " + rfRegionName(region) +
            " planning cap " + fmt("%.0f", cap) + " dBm (verify local rules)", link.id));
    if (link.distanceM <= 0.0)
        out.issues.push_back(issue(hal2::Severity::Error, "rf.bad-distance",
            "distance must be positive", link.id));
    if (out.fadeMarginDb < 0.0)
        out.issues.push_back(issue(hal2::Severity::Error, "rf.no-fade-margin",
            "received power below sensitivity by " + fmt("%.1f", -out.fadeMarginDb) +
            " dB in free space; link will not close", link.id));
    else if (out.fadeMarginDb < 8.0)
        out.issues.push_back(issue(hal2::Severity::Warning, "rf.low-fade-margin",
            "fade margin only " + fmt("%.1f", out.fadeMarginDb) +
            " dB; bodies/multipath can drop this link", link.id));
    if (out.clearanceRatio < 1.0)
        out.issues.push_back(issue(
            out.clearanceRatio < 0.5 ? hal2::Severity::Error : hal2::Severity::Warning,
            "rf.fresnel-obstructed",
            "midpoint clearance " + fmt("%.1f", link.clearanceM) + " m is " +
            fmt("%.0f", out.clearanceRatio * 100.0) +
            "% of the 60%-Fresnel target; raise antennas or shorten the hop", link.id));
    if (link.criticality < 1 || link.criticality > 5)
        out.issues.push_back(issue(hal2::Severity::Warning, "rf.bad-criticality",
            "criticality outside 1..5", link.id));
    return out;
}

double channelOverlap(const RfLink& a, const RfLink& b) {
    if (a.band != b.band || a.bandwidthMHz <= 0.0 || b.bandwidthMHz <= 0.0) return 0.0;
    const double overlapWidth =
        (a.bandwidthMHz + b.bandwidthMHz) / 2.0 - std::fabs(a.centreMHz - b.centreMHz);
    if (overlapWidth <= 0.0) return 0.0;
    return std::min(1.0, overlapWidth / std::min(a.bandwidthMHz, b.bandwidthMHz));
}
double spatialCoupling(const RfLink& a, const RfLink& b) {
    const double sep = std::hypot(a.txXM - b.txXM, a.txYM - b.txYM);
    return 50.0 / (50.0 + sep);
}
double interferenceScore(const RfLink& a, const RfLink& b) {
    const double crit = (std::clamp(a.criticality, 1, 5) + std::clamp(b.criticality, 1, 5)) / 10.0;
    return channelOverlap(a, b) * spatialCoupling(a, b) * crit;
}

bool RfPlan::addLink(const RfLink& link, std::string* error) {
    auto fail = [&](const char* m) { if (error) *error = m; return false; };
    if (!hal2::isValidId(link.id)) return fail("invalid link id");
    if (find(link.id)) return fail("duplicate link id");
    links_.push_back(link);
    return true;
}
bool RfPlan::removeLink(const std::string& id) {
    const auto it = std::remove_if(links_.begin(), links_.end(),
                                   [&](const RfLink& l) { return l.id == id; });
    if (it == links_.end()) return false;
    links_.erase(it, links_.end());
    return true;
}
const RfLink* RfPlan::find(const std::string& id) const {
    for (const auto& l : links_) if (l.id == id) return &l;
    return nullptr;
}

std::vector<InterferencePair> RfPlan::interferencePairs(double threshold) const {
    std::vector<InterferencePair> out;
    for (std::size_t i = 0; i < links_.size(); ++i)
        for (std::size_t j = i + 1; j < links_.size(); ++j) {
            const double s = interferenceScore(links_[i], links_[j]);
            if (s >= threshold)
                out.push_back({links_[i].id, links_[j].id, s,
                               channelOverlap(links_[i], links_[j])});
        }
    std::sort(out.begin(), out.end(), [](const InterferencePair& x, const InterferencePair& y) {
        if (x.score != y.score) return x.score > y.score;
        return x.a != y.a ? x.a < y.a : x.b < y.b;
    });
    return out;
}
double RfPlan::totalInterference() const {
    double total = 0.0;
    for (std::size_t i = 0; i < links_.size(); ++i)
        for (std::size_t j = i + 1; j < links_.size(); ++j)
            total += interferenceScore(links_[i], links_[j]);
    return total;
}

std::vector<ChannelAssignment> RfPlan::assignChannels(
    const std::vector<double>& candidateCentresMHz) const {
    // Most-coupled first: sum of coupling*criticality weight to all others.
    std::vector<std::size_t> order(links_.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    auto weight = [&](std::size_t i) {
        double w = 0.0;
        for (std::size_t j = 0; j < links_.size(); ++j)
            if (j != i && links_[j].band == links_[i].band)
                w += spatialCoupling(links_[i], links_[j]) *
                     std::clamp(links_[j].criticality, 1, 5);
        return w;
    };
    std::sort(order.begin(), order.end(), [&](std::size_t x, std::size_t y) {
        const double wx = weight(x), wy = weight(y);
        return wx != wy ? wx > wy : links_[x].id < links_[y].id;
    });

    std::vector<RfLink> placed;  // copies with chosen centres
    std::vector<ChannelAssignment> out;
    for (const std::size_t idx : order) {
        RfLink probe = links_[idx];
        const auto [lo, hi] = rfBandRangeMHz(probe.band);
        std::vector<double> candidates;
        for (const double c : candidateCentresMHz)
            if (c >= lo && c <= hi) candidates.push_back(c);
        if (candidates.empty()) candidates.push_back(probe.centreMHz);
        std::sort(candidates.begin(), candidates.end());

        double bestCentre = candidates.front();
        double bestScore = std::numeric_limits<double>::infinity();
        for (const double c : candidates) {
            probe.centreMHz = c;
            double score = 0.0;
            for (const auto& p : placed) score += interferenceScore(probe, p);
            if (score < bestScore - 1e-12) { bestScore = score; bestCentre = c; }
        }
        probe.centreMHz = bestCentre;
        placed.push_back(probe);
        out.push_back({probe.id, bestCentre, bestScore});
    }
    std::sort(out.begin(), out.end(),
              [](const ChannelAssignment& x, const ChannelAssignment& y) {
                  return x.linkId < y.linkId;
              });
    return out;
}

std::size_t RfPlan::applyAssignment(const std::vector<ChannelAssignment>& assignments) {
    std::size_t applied = 0;
    for (const auto& a : assignments)
        for (auto& l : links_)
            if (l.id == a.linkId) { l.centreMHz = a.centreMHz; ++applied; break; }
    return applied;
}

std::vector<hal2::Issue> RfPlan::validate(RfRegion region) const {
    std::vector<hal2::Issue> out;
    if (links_.empty())
        out.push_back(issue(hal2::Severity::Warning, "rf.empty-plan",
                            "no RF links planned", ""));
    for (const auto& l : links_) {
        auto budget = evaluateLink(l, region);
        out.insert(out.end(), budget.issues.begin(), budget.issues.end());
    }
    for (const auto& p : interferencePairs(0.25))
        out.push_back(issue(hal2::Severity::Warning, "rf.strong-interference",
            "links " + p.a + " and " + p.b + " interfere (score " +
            fmt("%.2f", p.score) + ", overlap " + fmt("%.0f", p.overlap * 100.0) +
            "%); re-coordinate channels or separate transmitters", p.a));
    return out;
}

std::string RfPlan::summary(RfRegion region) const {
    std::string s = "RF plan (" + std::string(rfRegionName(region)) + "): " +
                    std::to_string(links_.size()) + " link(s), total interference " +
                    fmt("%.3f", totalInterference()) + "\n";
    for (const auto& l : links_) {
        const auto b = evaluateLink(l, region);
        s += "  " + l.id + " " + rfBandName(l.band) + " " + fmt("%.1f", l.centreMHz) +
             "MHz margin " + fmt("%.1f", b.fadeMarginDb) + "dB " +
             linkVerdictName(b.verdict) + "\n";
    }
    return s;
}
std::string RfPlan::toCsv(RfRegion region) const {
    std::string s = "id,band,centre_mhz,bandwidth_mhz,eirp_dbm,fspl_db,rx_dbm,"
                    "fade_margin_db,fresnel_m,clearance_ratio,verdict\n";
    char buf[320];
    for (const auto& l : links_) {
        const auto b = evaluateLink(l, region);
        std::snprintf(buf, sizeof buf, "%s,%s,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.2f,%.2f,%s\n",
                      l.id.c_str(), rfBandName(l.band), l.centreMHz, l.bandwidthMHz,
                      b.eirpDbm, b.fsplDb, b.rxPowerDbm, b.fadeMarginDb, b.fresnelM,
                      b.clearanceRatio, linkVerdictName(b.verdict));
        s += buf;
    }
    return s;
}

}  // namespace lumen::hal8
