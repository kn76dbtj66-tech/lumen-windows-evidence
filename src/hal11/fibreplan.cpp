// LUMEN hal11 -- fibre-optic link planning. Arithmetic only: nothing
// here lights a transceiver, measures optical power, transmits, or
// enables output (AGENTS.md S39 / SAFETY.md).
#include "lumen/hal11/fibreplan.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace lumen::hal11 {
namespace {

bool finitePositive(double v) { return std::isfinite(v) && v > 0.0; }

hal2::Issue issue(hal2::Severity sev, const char* code, std::string msg,
                  const std::string& ctx) {
    return {sev, code, std::move(msg), ctx};
}

std::string fmt(const char* pattern, double a) {
    char buf[128];
    std::snprintf(buf, sizeof(buf), pattern, a);
    return buf;
}

constexpr double kDirtyConnectorPenaltyDb = 1.5;  // per mated pair, heuristic

}  // namespace

const char* fibreKindName(FibreKind k) {
    switch (k) {
        case FibreKind::Om3: return "om3";
        case FibreKind::Om4: return "om4";
        case FibreKind::Om5: return "om5";
        case FibreKind::Os2: return "os2";
    }
    return "unknown";
}

bool isMultimode(FibreKind k) { return k != FibreKind::Os2; }

double attenuationDbPerKm(FibreKind k, int wavelengthNm) {
    if (isMultimode(k)) {
        if (wavelengthNm <= 900) return 3.0;    // 850 nm window
        if (wavelengthNm <= 1400) return 1.0;   // 1300 nm window
        return 2.0;                             // off-window penalty
    }
    if (wavelengthNm < 1200) return 2.0;        // OS2 at 850: off-window
    if (wavelengthNm <= 1400) return 0.35;      // 1310 nm window
    return 0.22;                                // 1550 nm window
}

double modalBandwidthMhzKm(FibreKind k) {
    switch (k) {
        case FibreKind::Om3: return 2000.0;
        case FibreKind::Om4: return 4700.0;
        case FibreKind::Om5: return 4700.0;
        case FibreKind::Os2: return 0.0;  // single-mode: not modal-limited
    }
    return 0.0;
}

double dispersionPsPerNmKm(FibreKind k, int wavelengthNm) {
    if (isMultimode(k)) return wavelengthNm <= 900 ? 100.0 : 5.0;
    return wavelengthNm <= 1400 ? 3.5 : 17.0;  // OS2: near-zero at 1310
}

double linkLossDb(FibreKind k, int wavelengthNm, double lengthM, int connectors,
                  int splices, bool dirtyConnectors, double connectorLossDb,
                  double spliceLossDb) {
    double loss = 0.0;
    if (finitePositive(lengthM))
        loss += attenuationDbPerKm(k, wavelengthNm) * (lengthM / 1000.0);
    const int c = std::max(0, connectors);
    const int s = std::max(0, splices);
    if (finitePositive(connectorLossDb)) loss += c * connectorLossDb;
    if (finitePositive(spliceLossDb)) loss += s * spliceLossDb;
    if (dirtyConnectors) loss += c * kDirtyConnectorPenaltyDb;
    return loss;
}

double opticalMarginDb(double txPowerDbm, double lossDb, double sensitivityDbm) {
    if (!std::isfinite(txPowerDbm) || !std::isfinite(lossDb) ||
        !std::isfinite(sensitivityDbm))
        return 0.0;
    return txPowerDbm - lossDb - sensitivityDbm;
}

double maxLengthM(FibreKind k, int wavelengthNm, double budgetDb, int connectors,
                  int splices, double connectorLossDb, double spliceLossDb) {
    if (!finitePositive(budgetDb)) return 0.0;
    const double fixed = linkLossDb(k, wavelengthNm, 0.0, connectors, splices, false,
                                    connectorLossDb, spliceLossDb);
    const double remaining = budgetDb - fixed;
    if (remaining <= 0.0) return 0.0;
    return remaining / attenuationDbPerKm(k, wavelengthNm) * 1000.0;
}

double propagationDelayNs(double lengthM, double groupIndex) {
    if (!finitePositive(lengthM) || !finitePositive(groupIndex)) return 0.0;
    constexpr double kSpeedOfLightMPerNs = 0.299792458;
    return lengthM * groupIndex / kSpeedOfLightMPerNs;
}

double dispersionSpreadPs(FibreKind k, int wavelengthNm, double lengthM,
                          double spectralWidthNm) {
    if (!finitePositive(lengthM) || !finitePositive(spectralWidthNm)) return 0.0;
    return dispersionPsPerNmKm(k, wavelengthNm) * (lengthM / 1000.0) * spectralWidthNm;
}

double availableBandwidthMhz(FibreKind k, double lengthM) {
    if (!isMultimode(k)) return std::numeric_limits<double>::infinity();
    if (!finitePositive(lengthM)) return 0.0;
    return modalBandwidthMhzKm(k) / (lengthM / 1000.0);
}

const char* fibreVerdictName(FibreVerdict v) {
    switch (v) {
        case FibreVerdict::Healthy: return "healthy";
        case FibreVerdict::Tight: return "tight";
        case FibreVerdict::Failing: return "failing";
        case FibreVerdict::Blind: return "blind";
    }
    return "unknown";
}

FibreEvaluation evaluateLink(const FibreLink& link, const FibreTargets& targets) {
    FibreEvaluation ev;
    ev.lossDb = linkLossDb(link.kind, link.wavelengthNm, link.lengthM, link.connectors,
                           link.splices, link.dirtyConnectors);
    ev.receivedDbm = link.txPowerDbm - ev.lossDb;
    ev.marginDb = opticalMarginDb(link.txPowerDbm, ev.lossDb, link.rxSensitivityDbm);
    ev.overloadHeadroomDb = link.rxOverloadDbm - ev.receivedDbm;
    ev.delayNs = propagationDelayNs(link.lengthM);
    ev.dispersionPs = dispersionSpreadPs(link.kind, link.wavelengthNm, link.lengthM);
    ev.bandwidthMhz = availableBandwidthMhz(link.kind, link.lengthM);
    ev.requiredBandwidthMhz =
        finitePositive(link.dataRateGbps) ? 700.0 * link.dataRateGbps : 0.0;

    if (!finitePositive(link.lengthM))
        ev.issues.push_back(issue(hal2::Severity::Error, "fibre.bad-length",
                                  "length must be positive", link.id));
    const bool offWindow = (isMultimode(link.kind) && link.wavelengthNm > 1400) ||
                           (!isMultimode(link.kind) && link.wavelengthNm < 1200);
    if (offWindow)
        ev.issues.push_back(issue(hal2::Severity::Warning, "fibre.off-window",
                                  std::string(fibreKindName(link.kind)) + " at " +
                                      std::to_string(link.wavelengthNm) +
                                      " nm is outside its usual window; attenuation "
                                      "penalised",
                                  link.id));
    if (link.dirtyConnectors)
        ev.issues.push_back(issue(hal2::Severity::Warning, "fibre.dirty-connectors",
                                  "dirty connectors modelled at +1.5 dB per mated "
                                  "pair; clean and inspect",
                                  link.id));
    if (ev.overloadHeadroomDb < 0.0)
        ev.issues.push_back(issue(hal2::Severity::Error, "fibre.receiver-overload",
                                  "received " + fmt("%.1f dBm", ev.receivedDbm) +
                                      " exceeds receiver overload point; add an "
                                      "attenuator or a longer run",
                                  link.id));
    const double usableBw = ev.bandwidthMhz * std::clamp(targets.bandwidthFactor, 0.0, 1.0);
    const bool bwShort = isMultimode(link.kind) && ev.requiredBandwidthMhz > usableBw;
    if (bwShort)
        ev.issues.push_back(issue(hal2::Severity::Error, "fibre.bandwidth-short",
                                  "modal bandwidth over this run is below the data "
                                  "rate need; shorten, upgrade fibre or go "
                                  "single-mode",
                                  link.id));
    if (ev.marginDb >= 0.0 && ev.marginDb < targets.minMarginDb)
        ev.issues.push_back(issue(hal2::Severity::Warning, "fibre.margin-thin",
                                  "optical margin " + fmt("%.1f dB", ev.marginDb) +
                                      " below the " +
                                      fmt("%.1f dB", targets.minMarginDb) +
                                      " ageing/repair headroom target",
                                  link.id));

    if (ev.marginDb < 0.0) ev.verdict = FibreVerdict::Blind;
    else if (bwShort || ev.overloadHeadroomDb < 0.0) ev.verdict = FibreVerdict::Failing;
    else if (ev.marginDb < targets.minMarginDb) ev.verdict = FibreVerdict::Tight;
    else ev.verdict = FibreVerdict::Healthy;
    if (ev.verdict == FibreVerdict::Blind)
        ev.issues.push_back(issue(hal2::Severity::Error, "fibre.blind",
                                  "received power below sensitivity by " +
                                      fmt("%.1f dB", -ev.marginDb) +
                                      "; the link will not come up",
                                  link.id));
    return ev;
}

bool FibrePlan::addLink(const FibreLink& link, std::string* error) {
    if (!hal2::isValidId(link.id)) {
        if (error) *error = "invalid link id: " + link.id;
        return false;
    }
    if (findLink(link.id) != nullptr) {
        if (error) *error = "duplicate link id: " + link.id;
        return false;
    }
    links_.push_back(link);
    return true;
}

bool FibrePlan::removeLink(const std::string& id) {
    const auto it = std::find_if(links_.begin(), links_.end(),
                                 [&](const FibreLink& l) { return l.id == id; });
    if (it == links_.end()) return false;
    links_.erase(it);
    return true;
}

const FibreLink* FibrePlan::findLink(const std::string& id) const {
    for (const auto& l : links_)
        if (l.id == id) return &l;
    return nullptr;
}

std::vector<FibreEvaluation> FibrePlan::evaluateAll(const FibreTargets& targets) const {
    std::vector<FibreEvaluation> out;
    out.reserve(links_.size());
    for (const auto& l : links_) out.push_back(evaluateLink(l, targets));
    return out;
}

std::string FibrePlan::worstLinkId(const FibreTargets& targets) const {
    std::string worst;
    double worstMargin = 0.0;
    for (const auto& l : links_) {
        const double m = evaluateLink(l, targets).marginDb;
        if (worst.empty() || m < worstMargin) { worst = l.id; worstMargin = m; }
    }
    return worst;
}

double FibrePlan::totalLengthM() const {
    double total = 0.0;
    for (const auto& l : links_)
        if (finitePositive(l.lengthM)) total += l.lengthM;
    return total;
}

int FibrePlan::countVerdict(FibreVerdict v, const FibreTargets& targets) const {
    int n = 0;
    for (const auto& e : evaluateAll(targets))
        if (e.verdict == v) ++n;
    return n;
}

FibrePlan FibrePlan::withCleanConnectors() const {
    FibrePlan copy = *this;
    for (auto& l : copy.links_) l.dirtyConnectors = false;
    return copy;
}

FibrePlan FibrePlan::withKind(FibreKind k) const {
    FibrePlan copy = *this;
    for (auto& l : copy.links_) {
        l.kind = k;
        l.wavelengthNm = isMultimode(k) ? 850 : 1310;
    }
    return copy;
}

std::vector<hal2::Issue> FibrePlan::validate() const {
    std::vector<hal2::Issue> out;
    for (const auto& l : links_) {
        if (!hal2::isValidId(l.id))
            out.push_back(issue(hal2::Severity::Error, "fibre.bad-id",
                                "link id is not a valid identifier", l.id));
        if (l.connectors < 0 || l.splices < 0)
            out.push_back(issue(hal2::Severity::Error, "fibre.bad-counts",
                                "connector/splice counts cannot be negative", l.id));
        if (l.rxOverloadDbm <= l.rxSensitivityDbm)
            out.push_back(issue(hal2::Severity::Error, "fibre.bad-receiver-range",
                                "overload point must be above sensitivity", l.id));
        if (!finitePositive(l.dataRateGbps))
            out.push_back(issue(hal2::Severity::Warning, "fibre.bad-rate",
                                "data rate not modelled", l.id));
    }
    return out;
}

std::string FibrePlan::summary(const FibreTargets& targets) const {
    std::string out = "Fibre plan: " + std::to_string(links_.size()) + " link(s), " +
                      fmt("%.0f m", totalLengthM()) + " total";
    if (!links_.empty()) out += ", worst " + worstLinkId(targets);
    out += ", blind " + std::to_string(countVerdict(FibreVerdict::Blind, targets)) +
           ", failing " + std::to_string(countVerdict(FibreVerdict::Failing, targets)) +
           "\n";
    for (std::size_t i = 0; i < links_.size(); ++i) {
        const auto ev = evaluateLink(links_[i], targets);
        out += "  " + links_[i].id + " (" + fibreKindName(links_[i].kind) + "): " +
               fibreVerdictName(ev.verdict) + ", margin " + fmt("%.1f dB", ev.marginDb) +
               ", loss " + fmt("%.1f dB", ev.lossDb) + "\n";
    }
    return out;
}

std::string FibrePlan::toCsv(const FibreTargets& targets) const {
    std::string out =
        "id,kind,wavelength_nm,length_m,loss_db,received_dbm,margin_db,verdict\n";
    char buf[256];
    for (const auto& l : links_) {
        const auto ev = evaluateLink(l, targets);
        std::snprintf(buf, sizeof(buf), "%s,%s,%d,%.1f,%.2f,%.2f,%.2f,%s\n", l.id.c_str(),
                      fibreKindName(l.kind), l.wavelengthNm, l.lengthM, ev.lossDb,
                      ev.receivedDbm, ev.marginDb, fibreVerdictName(ev.verdict));
        out += buf;
    }
    return out;
}

}  // namespace lumen::hal11
