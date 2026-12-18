#pragma once
// LUMEN hal8 -- wireless-DMX RF planning (depth layer).
//
// hal6 modelled wired topology and hal7 the address/latency plan; this
// module plans the *radio* hop some rigs put between console and fixtures:
// free-space link budgets, fade margin, first-Fresnel-zone clearance,
// regional EIRP caps (planning heuristics), pairwise channel-overlap /
// interference scoring, and a deterministic greedy frequency-coordination
// assignment over caller-supplied candidate centres.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): arithmetic only. Nothing here opens a
// radio, scans spectrum, transmits RF, or enables output. EIRP caps and
// propagation numbers are planning estimates, not regulatory advice and not
// a substitute for a site survey / local rules check.
#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal8 {

enum class RfBand { Mhz868, Mhz900, Ghz24, Ghz58 };
[[nodiscard]] const char* rfBandName(RfBand b);
// Usable planning range (lowMHz, highMHz) for the band; heuristic.
[[nodiscard]] std::pair<double, double> rfBandRangeMHz(RfBand b);

enum class RfRegion { Eu, Us, Jp, Other };
[[nodiscard]] const char* rfRegionName(RfRegion r);
// Heuristic EIRP cap in dBm for band+region (planning only, verify locally).
[[nodiscard]] double eirpCapDbm(RfBand b, RfRegion r);

// Free-space path loss: 32.44 + 20log10(freqMHz) + 20log10(distKm).
// Non-positive inputs return +inf (no usable path modelled).
[[nodiscard]] double freeSpacePathLossDb(double freqMHz, double distanceM);
// First Fresnel zone radius at a point d1M from TX and d2M from RX.
[[nodiscard]] double fresnelRadiusM(double freqMHz, double d1M, double d2M);
// 60% of the first zone is the usual planning clearance target.
[[nodiscard]] double requiredClearanceM(double freqMHz, double d1M, double d2M);
// Inverse FSPL: range at which `marginDb` of fade margin remains.
[[nodiscard]] double maxRangeM(double freqMHz, double eirpDbm, double rxGainDbi,
                               double cableLossDb, double rxSensitivityDbm,
                               double marginDb);

struct RfLink {
    std::string id;
    RfBand band = RfBand::Ghz24;
    double centreMHz = 2437.0;      // channel centre
    double bandwidthMHz = 20.0;     // occupied bandwidth
    double txPowerDbm = 14.0;       // conducted, before antenna
    double txGainDbi = 2.0;
    double rxGainDbi = 2.0;
    double cableLossDb = 1.0;       // both ends combined
    double distanceM = 30.0;
    double rxSensitivityDbm = -90.0;
    double clearanceM = 5.0;        // free height above worst obstacle at midpoint
    double txXM = 0.0;              // transmitter position (interference coupling)
    double txYM = 0.0;
    int criticality = 3;            // 1 (nice) .. 5 (show-critical)
};

enum class LinkVerdict { Robust, Marginal, Fragile, Unusable };
[[nodiscard]] const char* linkVerdictName(LinkVerdict v);

struct LinkBudget {
    double fsplDb = 0.0;
    double eirpDbm = 0.0;
    double rxPowerDbm = 0.0;
    double fadeMarginDb = 0.0;      // rxPower - sensitivity
    double fresnelM = 0.0;          // first-zone radius at midpoint
    double clearanceRatio = 0.0;    // clearanceM / requiredClearanceM
    LinkVerdict verdict = LinkVerdict::Unusable;
    std::vector<hal2::Issue> issues;
};

// Margin >= 15 dB robust, >= 8 marginal, >= 0 fragile, else unusable;
// clearance below the 60% target downgrades one step, below 30% two steps.
[[nodiscard]] LinkBudget evaluateLink(const RfLink& link, RfRegion region);

// Spectral overlap 0..1 of two links (trapezoid-free rectangular model:
// overlap width over the narrower bandwidth). 0 across bands.
[[nodiscard]] double channelOverlap(const RfLink& a, const RfLink& b);
// Spatial coupling 0..1 from transmitter separation: 50/(50+sepM).
[[nodiscard]] double spatialCoupling(const RfLink& a, const RfLink& b);
// Weighted interference a<->b: overlap * coupling * mean criticality/5.
[[nodiscard]] double interferenceScore(const RfLink& a, const RfLink& b);

struct InterferencePair {
    std::string a;
    std::string b;
    double score = 0.0;
    double overlap = 0.0;
};

struct ChannelAssignment {
    std::string linkId;
    double centreMHz = 0.0;
    double residualInterference = 0.0;  // summed score vs already-placed links
};

class RfPlan {
public:
    bool addLink(const RfLink& link, std::string* error = nullptr);
    bool removeLink(const std::string& id);
    [[nodiscard]] const std::vector<RfLink>& links() const { return links_; }
    [[nodiscard]] const RfLink* find(const std::string& id) const;

    // All pairs scoring at/above `threshold`, worst first (stable by id).
    [[nodiscard]] std::vector<InterferencePair> interferencePairs(double threshold = 0.05) const;
    [[nodiscard]] double totalInterference() const;

    // Greedy frequency coordination: most-coupled link first, each takes the
    // candidate centre minimising weighted interference with placed links
    // (ties: lowest centre). Deterministic; does not mutate the plan.
    // Candidates outside a link's band range are skipped for that link; a
    // link with no in-band candidate keeps its centre (residual = -1 flag
    // is avoided: residual reports interference at the kept centre).
    [[nodiscard]] std::vector<ChannelAssignment> assignChannels(
        const std::vector<double>& candidateCentresMHz) const;
    // Apply an assignment back into the plan (unknown ids ignored).
    std::size_t applyAssignment(const std::vector<ChannelAssignment>& assignments);

    [[nodiscard]] std::vector<hal2::Issue> validate(RfRegion region) const;
    [[nodiscard]] std::string summary(RfRegion region) const;
    [[nodiscard]] std::string toCsv(RfRegion region) const;

private:
    std::vector<RfLink> links_;
};

}  // namespace lumen::hal8
