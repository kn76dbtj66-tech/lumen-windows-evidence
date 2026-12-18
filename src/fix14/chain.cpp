#include "lumen/fix14/chain.hpp"

#include <cmath>
#include <set>

namespace lumen::fix14 {
namespace {
bool fin(double v) { return std::isfinite(v); }
} // namespace

std::vector<ChainIssue> validateChainLimits(const ChainLimits& limits) {
    std::vector<ChainIssue> issues;
    if (limits.maxFixturesPerRun && *limits.maxFixturesPerRun < 1)
        issues.push_back({"invalid_max_fixtures", "maxFixturesPerRun must be >= 1"});
    if (limits.maxRunLengthM && (!fin(*limits.maxRunLengthM) || *limits.maxRunLengthM <= 0.0))
        issues.push_back({"invalid_max_length", "maxRunLengthM must be > 0"});
    return issues;
}

ChainReport planChains(const std::vector<ChainFixture>& fixtures, const ChainLimits& limits) {
    ChainReport rep;
    rep.fixtureCount = fixtures.size();
    const auto limitIssues = validateChainLimits(limits);
    bool invalid = !limitIssues.empty();
    rep.issues.insert(rep.issues.end(), limitIssues.begin(), limitIssues.end());
    const bool limitsDeclared = limits.maxFixturesPerRun.has_value() ||
                                limits.maxRunLengthM.has_value();
    bool exceeds = false;
    bool anyUnknown = false;
    std::set<std::string> seen;

    for (const auto& fx : fixtures) {
        bool fxInvalid = false;
        if (fx.id.empty()) {
            fxInvalid = true;
            rep.issues.push_back({"empty_id", "chain fixture with empty id"});
        } else if (!seen.insert(fx.id).second) {
            fxInvalid = true;
            rep.issues.push_back({"duplicate_id", "duplicate chain fixture id '" + fx.id + "'"});
        }
        if (fx.cableFromPreviousM &&
            (!fin(*fx.cableFromPreviousM) || *fx.cableFromPreviousM < 0.0)) {
            fxInvalid = true;
            rep.issues.push_back(
                {"invalid_cable", "'" + fx.id + "' cable length must be >= 0"});
        }
        invalid = invalid || fxInvalid;
        if (!fx.cableFromPreviousM) anyUnknown = true;

        // Decide whether a new run starts before this fixture.
        bool newRun = rep.runs.empty();
        if (!newRun && limitIssues.empty()) {
            const ChainRun& cur = rep.runs.back();
            if (limits.maxFixturesPerRun &&
                static_cast<long long>(cur.fixtureIds.size()) >= *limits.maxFixturesPerRun)
                newRun = true;
            if (!newRun && limits.maxRunLengthM && fx.cableFromPreviousM &&
                cur.unknownSegments == 0 &&
                cur.knownLengthM + *fx.cableFromPreviousM > *limits.maxRunLengthM)
                newRun = true;
        }
        if (newRun) rep.runs.push_back(ChainRun{});
        ChainRun& run = rep.runs.back();
        run.fixtureIds.push_back(fx.id);
        if (fx.cableFromPreviousM && fin(*fx.cableFromPreviousM) &&
            *fx.cableFromPreviousM >= 0.0) {
            run.knownLengthM += *fx.cableFromPreviousM;
            rep.knownCableTotalM += *fx.cableFromPreviousM;
            // A lone segment over the declared run limit cannot be split.
            if (limits.maxRunLengthM && run.fixtureIds.size() == 1 &&
                *fx.cableFromPreviousM > *limits.maxRunLengthM) {
                exceeds = true;
                rep.issues.push_back({"segment_exceeds_run_limit",
                                      "'" + fx.id + "' segment alone exceeds declared "
                                                    "maxRunLengthM"});
            }
        } else {
            // Unknown or invalid segment: run length cannot be known.
            ++run.unknownSegments;
            if (!fx.cableFromPreviousM) ++rep.unknownSegmentCount;
        }
    }

    for (auto& run : rep.runs) {
        if (run.unknownSegments == 0) {
            run.lengthM = run.knownLengthM;
            if (!rep.longestRunM || run.knownLengthM > *rep.longestRunM)
                rep.longestRunM = run.knownLengthM;
        }
    }
    rep.terminatorsNeeded = rep.runs.size();
    rep.splitterPortsNeeded = rep.runs.size();

    if (invalid)
        rep.verdict = ChainVerdict::Invalid;
    else if (exceeds)
        rep.verdict = ChainVerdict::Exceeds;
    else if (!limitsDeclared || anyUnknown)
        rep.verdict = ChainVerdict::Unknown;
    else
        rep.verdict = ChainVerdict::Ready;
    if (!limitsDeclared && !fixtures.empty())
        rep.issues.push_back(
            {"no_limits_declared", "no chain limit entered; plan is unjudged, not Ready"});
    return rep;
}

std::optional<long long> minRunsByCount(long long fixtureCount, int maxFixturesPerRun) {
    if (fixtureCount < 0 || maxFixturesPerRun < 1) return std::nullopt;
    if (fixtureCount == 0) return 0;
    return (fixtureCount + maxFixturesPerRun - 1) / maxFixturesPerRun;
}

std::optional<double> chainRunHeadroomM(double runLengthM, double maxRunLengthM) {
    if (!fin(runLengthM) || !fin(maxRunLengthM) || runLengthM < 0.0 || maxRunLengthM <= 0.0)
        return std::nullopt;
    return maxRunLengthM - runLengthM;
}

std::optional<double> cableWithSlackM(double lengthM, double slackFraction) {
    if (!fin(lengthM) || !fin(slackFraction) || lengthM < 0.0 || slackFraction < 0.0)
        return std::nullopt;
    return lengthM * (1.0 + slackFraction);
}

std::optional<CutList> cableCutList(const std::vector<double>& segmentsM, double slackFraction) {
    if (!fin(slackFraction) || slackFraction < 0.0) return std::nullopt;
    CutList out;
    for (double seg : segmentsM) {
        const auto cut = cableWithSlackM(seg, slackFraction);
        if (!cut) return std::nullopt;
        out.cutsM.push_back(*cut);
        out.totalM += *cut;
        if (!out.longestCutM || *cut > *out.longestCutM) out.longestCutM = *cut;
    }
    return out;
}

std::optional<long long> cableEnds(long long segmentCount) {
    if (segmentCount < 0) return std::nullopt;
    return 2 * segmentCount;
}

} // namespace lumen::fix14
