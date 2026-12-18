#pragma once
// LUMEN hal11 -- fibre-optic link planning (depth layer).
//
// hal9 planned copper cable stock and hal10 the RS-485 waveform; long
// console-to-stage runs increasingly leave copper behind. This module
// plans the optical hop: fibre attenuation by type/wavelength, connector
// and splice loss, dirty-connector penalty, received power vs receiver
// sensitivity *and* overload, modal-bandwidth headroom for multimode,
// chromatic dispersion spread, propagation delay, and the maximum length
// a stated power budget can carry.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): arithmetic only. Nothing here
// lights a laser/LED, opens a transceiver, measures optical power,
// transmits, or enables output. Attenuation/bandwidth figures are
// labelled planning heuristics per fibre class, not a datasheet for a
// specific cable and not a substitute for an OTDR/power-meter check.
#include <string>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal11 {

enum class FibreKind { Om3, Om4, Om5, Os2 };
[[nodiscard]] const char* fibreKindName(FibreKind k);
[[nodiscard]] bool isMultimode(FibreKind k);
// Heuristic attenuation dB/km: multimode 3.0 @850nm / 1.0 @1300nm,
// OS2 0.35 @1310nm / 0.22 @1550nm (off-window wavelengths penalised).
[[nodiscard]] double attenuationDbPerKm(FibreKind k, int wavelengthNm);
// Effective modal bandwidth, MHz*km (multimode only; OS2 -> 0 = n/a).
[[nodiscard]] double modalBandwidthMhzKm(FibreKind k);
// Chromatic dispersion coefficient ps/(nm*km), heuristic by window.
[[nodiscard]] double dispersionPsPerNmKm(FibreKind k, int wavelengthNm);

// Total passive loss: fibre + connectors + splices (+ dirty penalty).
[[nodiscard]] double linkLossDb(FibreKind k, int wavelengthNm, double lengthM,
                                int connectors, int splices, bool dirtyConnectors = false,
                                double connectorLossDb = 0.5, double spliceLossDb = 0.1);
// tx - loss - sensitivity; positive margin means the receiver can see it.
[[nodiscard]] double opticalMarginDb(double txPowerDbm, double lossDb,
                                     double sensitivityDbm);
// Longest run (m) whose loss fits the budget after fixed connector /
// splice loss; 0 when fixed loss alone busts the budget.
[[nodiscard]] double maxLengthM(FibreKind k, int wavelengthNm, double budgetDb,
                                int connectors, int splices,
                                double connectorLossDb = 0.5, double spliceLossDb = 0.1);
// Propagation delay at group index 1.47 (~4.90 ns/m).
[[nodiscard]] double propagationDelayNs(double lengthM, double groupIndex = 1.47);
// Pulse spread from chromatic dispersion: D * length(km) * spectral width.
[[nodiscard]] double dispersionSpreadPs(FibreKind k, int wavelengthNm, double lengthM,
                                        double spectralWidthNm = 1.0);
// Modal bandwidth available over a run (MHz); OS2 -> +inf (not modal-limited).
[[nodiscard]] double availableBandwidthMhz(FibreKind k, double lengthM);

struct FibreLink {
    std::string id;
    FibreKind kind = FibreKind::Om4;
    int wavelengthNm = 850;
    double lengthM = 100.0;
    int connectors = 2;        // mated pairs in the path
    int splices = 0;
    bool dirtyConnectors = false;
    double txPowerDbm = -4.0;
    double rxSensitivityDbm = -14.0;
    double rxOverloadDbm = -1.0;   // receiver saturates above this
    double dataRateGbps = 1.0;
    bool critical = false;
};

struct FibreTargets {
    double minMarginDb = 3.0;      // ageing/repair headroom wanted
    double bandwidthFactor = 0.7;  // usable fraction of modal bandwidth
};

enum class FibreVerdict { Healthy, Tight, Failing, Blind };
[[nodiscard]] const char* fibreVerdictName(FibreVerdict v);

struct FibreEvaluation {
    double lossDb = 0.0;
    double receivedDbm = 0.0;
    double marginDb = 0.0;          // over sensitivity
    double overloadHeadroomDb = 0.0;  // overload point - received
    double delayNs = 0.0;
    double dispersionPs = 0.0;
    double bandwidthMhz = 0.0;      // available modal bandwidth
    double requiredBandwidthMhz = 0.0;  // ~0.7 * bit rate (NRZ heuristic)
    FibreVerdict verdict = FibreVerdict::Healthy;
    std::vector<hal2::Issue> issues;
};

[[nodiscard]] FibreEvaluation evaluateLink(const FibreLink& link,
                                           const FibreTargets& targets = {});

class FibrePlan {
public:
    bool addLink(const FibreLink& link, std::string* error = nullptr);
    bool removeLink(const std::string& id);
    [[nodiscard]] const std::vector<FibreLink>& links() const { return links_; }
    [[nodiscard]] const FibreLink* findLink(const std::string& id) const;

    [[nodiscard]] std::vector<FibreEvaluation> evaluateAll(
        const FibreTargets& targets = {}) const;
    [[nodiscard]] std::string worstLinkId(const FibreTargets& targets = {}) const;
    [[nodiscard]] double totalLengthM() const;
    [[nodiscard]] int countVerdict(FibreVerdict v, const FibreTargets& targets = {}) const;

    // What-ifs (copies): clean every connector, or re-spec every link to
    // another fibre kind at its natural window (850 MM / 1310 SM).
    [[nodiscard]] FibrePlan withCleanConnectors() const;
    [[nodiscard]] FibrePlan withKind(FibreKind k) const;

    [[nodiscard]] std::vector<hal2::Issue> validate() const;
    [[nodiscard]] std::string summary(const FibreTargets& targets = {}) const;
    [[nodiscard]] std::string toCsv(const FibreTargets& targets = {}) const;

private:
    std::vector<FibreLink> links_;
};

}  // namespace lumen::hal11
