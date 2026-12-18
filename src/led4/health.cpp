// led4 health implementation. Demo mode: caller-supplied data, no polling,
// no output paths. Deterministic, input-order stable where documented.
#include "lumen/led4/health.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <sstream>
#include <utility>

namespace lumen::led4 {

const char* toString(HealthState s) {
    switch (s) {
        case HealthState::Unknown: return "unknown";
        case HealthState::Ok: return "ok";
        case HealthState::Warning: return "warning";
        case HealthState::Critical: return "critical";
        case HealthState::Stale: return "stale";
    }
    return "unknown";
}
const char* toString(DefectKind k) {
    switch (k) {
        case DefectKind::Dead: return "dead";
        case DefectKind::StuckOn: return "stuck-on";
        case DefectKind::StuckColour: return "stuck-colour";
        case DefectKind::Dim: return "dim";
    }
    return "dead";
}

const PanelHealth* TelemetryReport::find(const std::string& id) const {
    for (const auto& p : panels)
        if (p.panelId == id) return &p;
    return nullptr;
}

namespace {
// One debounced alarm channel: raises after N consecutive breaches, clears
// after N consecutive in-band samples. `breach`/`clear` are tri-state via
// two booleans so the hysteresis band (neither) holds the current state.
struct AlarmChannel {
    bool active = false;
    int breachRun = 0, clearRun = 0;
    void update(bool breach, bool clear, int debounce) {
        if (breach) {
            ++breachRun; clearRun = 0;
            if (breachRun >= debounce) active = true;
        } else if (clear) {
            ++clearRun; breachRun = 0;
            if (clearRun >= debounce) active = false;
        } else {  // inside hysteresis band: hold state, reset runs
            breachRun = 0; clearRun = 0;
        }
    }
};
}  // namespace

TelemetryReport evaluateTelemetry(const std::vector<TelemetrySample>& samples,
                                  const AlarmThresholds& th, double nowSec) {
    TelemetryReport report;
    const int debounce = std::max(1, th.debounceSamples);
    std::map<std::string, std::vector<TelemetrySample>> byPanel;
    for (const auto& s : samples) {
        if (s.panelId.empty() || !std::isfinite(s.tSec) ||
            !std::isfinite(s.tempC) || !std::isfinite(s.voltageV)) {
            addIssue(report.issues, Severity::Warning, "telemetry.bad-sample",
                     "sample with empty panel id or non-finite value skipped",
                     s.panelId);
            continue;
        }
        byPanel[s.panelId].push_back(s);
    }
    for (auto& [id, list] : byPanel) {
        std::stable_sort(list.begin(), list.end(),
                         [](const TelemetrySample& a, const TelemetrySample& b) {
                             return a.tSec < b.tSec;
                         });
        PanelHealth ph;
        ph.panelId = id;
        AlarmChannel tempWarn, tempCrit, volt, fan;
        double tempSum = 0.0;
        std::optional<double> prevT;
        std::optional<std::int64_t> prevErrors;
        bool burst = false;
        for (const auto& s : list) {
            if (prevT && s.tSec == *prevT) {
                addIssue(report.issues, Severity::Warning,
                         "telemetry.duplicate-timestamp",
                         "duplicate timestamp sample skipped", id);
                continue;
            }
            prevT = s.tSec;
            ++ph.samplesUsed;
            tempSum += s.tempC;
            ph.peakTempC = ph.samplesUsed == 1 ? s.tempC
                                                : std::max(ph.peakTempC, s.tempC);
            ph.lastTempC = s.tempC;
            ph.lastVoltageV = s.voltageV;
            ph.lastSampleSec = s.tSec;
            ph.linkErrorsTotal = s.linkErrors;
            tempWarn.update(s.tempC >= th.tempWarnC,
                            s.tempC < th.tempWarnC - th.tempHysteresisC, debounce);
            tempCrit.update(s.tempC >= th.tempCritC,
                            s.tempC < th.tempCritC - th.tempHysteresisC, debounce);
            const bool vOut = s.voltageV < th.voltageMinV || s.voltageV > th.voltageMaxV;
            const bool vIn = s.voltageV >= th.voltageMinV + th.voltageHysteresisV &&
                             s.voltageV <= th.voltageMaxV - th.voltageHysteresisV;
            volt.update(vOut, vIn, debounce);
            if (s.fanRpm && std::isfinite(*s.fanRpm))
                fan.update(*s.fanRpm < th.fanMinRpm,
                           *s.fanRpm >= th.fanMinRpm * 1.1, debounce);
            if (prevErrors && s.linkErrors >= *prevErrors &&
                s.linkErrors - *prevErrors >= th.linkErrorBurst)
                burst = true;
            if (prevErrors && s.linkErrors < *prevErrors)
                addIssue(report.issues, Severity::Info, "telemetry.counter-reset",
                         "link error counter went backwards (panel reboot?)", id);
            prevErrors = s.linkErrors;
            if (tempCrit.active) ph.everCritical = true;
        }
        if (ph.samplesUsed == 0) {
            ph.state = HealthState::Unknown;
            ++report.unknown;
            report.panels.push_back(std::move(ph));
            continue;
        }
        ph.meanTempC = tempSum / static_cast<double>(ph.samplesUsed);
        ph.ageSec = std::isfinite(nowSec) ? nowSec - ph.lastSampleSec : 0.0;
        if (tempCrit.active) ph.activeAlarms.push_back("temp-critical");
        else if (tempWarn.active) ph.activeAlarms.push_back("temp-warning");
        if (volt.active) ph.activeAlarms.push_back("voltage-out-of-range");
        if (fan.active) ph.activeAlarms.push_back("fan-low");
        if (burst) ph.activeAlarms.push_back("link-error-burst");
        std::sort(ph.activeAlarms.begin(), ph.activeAlarms.end());
        const bool stale = ph.ageSec > th.staleAfterSec;
        if (tempCrit.active) ph.state = HealthState::Critical;
        else if (stale) ph.state = HealthState::Stale;
        else if (!ph.activeAlarms.empty()) ph.state = HealthState::Warning;
        else ph.state = HealthState::Ok;
        switch (ph.state) {
            case HealthState::Ok: ++report.ok; break;
            case HealthState::Warning: ++report.warning; break;
            case HealthState::Critical: ++report.critical; break;
            case HealthState::Stale: ++report.stale; break;
            case HealthState::Unknown: ++report.unknown; break;
        }
        if (stale)
            addIssue(report.issues, Severity::Warning, "telemetry.stale",
                     "no telemetry for " + num(ph.ageSec) + " s", id);
        if (tempCrit.active)
            addIssue(report.issues, Severity::Error, "telemetry.temp-critical",
                     "panel temperature at/above critical threshold", id);
        report.panels.push_back(std::move(ph));
    }
    return report;
}

// ------------------------------------------------------------------- trends
LinearTrend linearTrend(const std::vector<double>& t, const std::vector<double>& y) {
    LinearTrend out;
    const std::size_t n = std::min(t.size(), y.size());
    double st = 0, sy = 0;
    std::size_t used = 0;
    for (std::size_t i = 0; i < n; ++i)
        if (std::isfinite(t[i]) && std::isfinite(y[i])) { st += t[i]; sy += y[i]; ++used; }
    out.points = used;
    if (used < 2) return out;
    const double mt = st / used, my = sy / used;
    double sxx = 0, sxy = 0, syy = 0;
    for (std::size_t i = 0; i < n; ++i) {
        if (!std::isfinite(t[i]) || !std::isfinite(y[i])) continue;
        const double dt = t[i] - mt, dy = y[i] - my;
        sxx += dt * dt; sxy += dt * dy; syy += dy * dy;
    }
    if (sxx <= 0) return out;
    out.slopePerSec = sxy / sxx;
    out.intercept = my - out.slopePerSec * mt;
    out.r2 = syy > 0 ? (sxy * sxy) / (sxx * syy) : 1.0;
    out.valid = true;
    return out;
}

LimitForecast forecastTimeToLimit(const std::vector<double>& t,
                                  const std::vector<double>& y, double limit,
                                  double minR2) {
    LimitForecast f;
    const LinearTrend tr = linearTrend(t, y);
    f.r2 = tr.r2;
    f.slopePerMin = tr.slopePerSec * 60.0;
    if (!tr.valid || !std::isfinite(limit)) {
        f.explain = "not enough data to forecast";
        return f;
    }
    // Last finite sample anchors "already over" and the ETA origin.
    double lastT = 0, lastY = 0;
    bool have = false;
    for (std::size_t i = 0; i < std::min(t.size(), y.size()); ++i)
        if (std::isfinite(t[i]) && std::isfinite(y[i]) && (!have || t[i] >= lastT)) {
            lastT = t[i]; lastY = y[i]; have = true;
        }
    if (have && lastY >= limit) {
        f.valid = true; f.alreadyOver = true; f.secondsToLimit = 0.0;
        f.explain = "already at/over the limit";
        return f;
    }
    if (tr.slopePerSec <= 1e-12) {
        f.explain = "series is flat or falling; no crossing predicted";
        return f;
    }
    if (tr.r2 < minR2) {
        f.explain = "trend too noisy (r2=" + num(tr.r2) + ") to forecast";
        return f;
    }
    const double crossT = (limit - tr.intercept) / tr.slopePerSec;
    f.secondsToLimit = std::max(0.0, crossT - lastT);
    f.valid = true;
    f.explain = "rising " + num(f.slopePerMin) + "/min; limit in ~" +
                num(f.secondsToLimit / 60.0) + " min";
    return f;
}

// ------------------------------------------------------------------ defects
DefectReport analyseDefects(const std::vector<PixelDefect>& defects,
                            std::int64_t panelW, std::int64_t panelH,
                            double replacePpm, std::size_t replaceCluster) {
    DefectReport report;
    if (panelW <= 0 || panelH <= 0) {
        addIssue(report.issues, Severity::Error, "defects.bad-panel-size",
                 "panel pixel dimensions must be positive");
        return report;
    }
    std::map<std::string, std::vector<PixelDefect>> byPanel;
    std::set<std::tuple<std::string, std::int64_t, std::int64_t, int>> seen;
    for (const auto& d : defects) {
        if (d.panelId.empty() || d.x < 0 || d.y < 0 || d.x >= panelW || d.y >= panelH) {
            addIssue(report.issues, Severity::Warning, "defects.out-of-bounds",
                     "defect outside panel bounds skipped", d.panelId);
            continue;
        }
        const auto key = std::make_tuple(d.panelId, d.x, d.y, static_cast<int>(d.kind));
        if (!seen.insert(key).second) {
            addIssue(report.issues, Severity::Info, "defects.duplicate",
                     "duplicate defect entry de-duplicated", d.panelId);
            continue;
        }
        byPanel[d.panelId].push_back(d);
    }
    const double panelPixels = static_cast<double>(panelW) * panelH;
    auto weight = [](DefectKind k) {
        switch (k) {
            case DefectKind::StuckOn: return 5.0;
            case DefectKind::StuckColour: return 3.0;
            case DefectKind::Dead: return 2.0;
            case DefectKind::Dim: return 1.0;
        }
        return 1.0;
    };
    for (auto& [id, list] : byPanel) {
        PanelDefects pd;
        pd.panelId = id;
        pd.total = list.size();
        report.totalDefects += list.size();
        std::set<std::pair<std::int64_t, std::int64_t>> cells;
        std::set<std::pair<std::int64_t, std::int64_t>> stuckOnCells;
        for (const auto& d : list) {
            switch (d.kind) {
                case DefectKind::Dead: ++pd.dead; break;
                case DefectKind::StuckOn: ++pd.stuckOn; stuckOnCells.emplace(d.x, d.y); break;
                case DefectKind::StuckColour: ++pd.stuckColour; break;
                case DefectKind::Dim: ++pd.dim; break;
            }
            pd.severityScore += weight(d.kind);
            cells.emplace(d.x, d.y);
        }
        // 4-connected components over defect cells (any kind).
        auto components = [](std::set<std::pair<std::int64_t, std::int64_t>> cells) {
            std::size_t comps = 0, largest = 0;
            while (!cells.empty()) {
                ++comps;
                std::size_t size = 0;
                std::vector<std::pair<std::int64_t, std::int64_t>> stack{*cells.begin()};
                cells.erase(cells.begin());
                while (!stack.empty()) {
                    const auto [x, y] = stack.back(); stack.pop_back(); ++size;
                    const std::pair<std::int64_t, std::int64_t> nb[4] = {
                        {x + 1, y}, {x - 1, y}, {x, y + 1}, {x, y - 1}};
                    for (const auto& c : nb)
                        if (cells.erase(c)) stack.push_back(c);
                }
                largest = std::max(largest, size);
            }
            return std::pair{comps, largest};
        };
        const auto [comps, largest] = components(cells);
        pd.clusters = comps;
        pd.largestCluster = largest;
        const auto stuckLargest = components(stuckOnCells).second;
        // Cluster bonus: each defect beyond the first in the biggest blob.
        if (largest > 1) pd.severityScore += 2.0 * static_cast<double>(largest - 1);
        pd.ppm = static_cast<double>(pd.total) / panelPixels * 1e6;
        pd.replaceRecommended = pd.ppm >= replacePpm ||
                                largest >= replaceCluster || stuckLargest >= 2;
        if (pd.replaceRecommended) {
            ++report.panelsToReplace;
            addIssue(report.issues, Severity::Warning, "defects.replace",
                     "panel defect level recommends replacement (" + num(pd.ppm) +
                         " ppm, largest cluster " + std::to_string(largest) + ")",
                     id);
        }
        report.panels.push_back(std::move(pd));
    }
    std::sort(report.panels.begin(), report.panels.end(),
              [](const PanelDefects& a, const PanelDefects& b) {
                  if (a.severityScore != b.severityScore)
                      return a.severityScore > b.severityScore;
                  return a.panelId < b.panelId;
              });
    return report;
}

// ------------------------------------------------------------------- spares
double SwapPlan::coverage() const {
    const std::size_t total = assignments.size() + unfilled.size();
    return total == 0 ? 1.0 : static_cast<double>(assignments.size()) / total;
}

SwapPlan planSwaps(const std::vector<SwapRequest>& requests,
                   const std::vector<SparePanel>& spares, const SwapOptions& opt) {
    SwapPlan plan;
    std::set<std::string> used;
    for (const auto& req : requests) {
        const SparePanel* best = nullptr;
        int bestScore = -1;
        std::vector<std::string> bestNotes;
        for (const auto& sp : spares) {
            if (used.count(sp.id)) continue;
            const bool batchOk = req.batch.empty() || sp.batch == req.batch;
            const bool fwOk = req.firmware.empty() || sp.firmware == req.firmware;
            if (opt.requireSameBatch && !batchOk) continue;
            if (opt.requireSameFirmware && !fwOk) continue;
            if (opt.requireCalibrated && !sp.calibrated) continue;
            int score = 0;
            std::vector<std::string> notes;
            if (batchOk && !req.batch.empty()) score += 40;
            else if (!batchOk) notes.push_back("different batch: colour may differ");
            if (fwOk && !req.firmware.empty()) score += 30;
            else if (!fwOk) notes.push_back("different firmware: update before show");
            if (sp.calibrated) score += 20;
            else notes.push_back("not calibrated: run calibration after swap");
            // Fresher spares preferred, up to +10 for a new panel.
            score += static_cast<int>(std::max(0.0, 10.0 - sp.hoursUsed / 1000.0));
            if (score > bestScore ||
                (score == bestScore && best && sp.id < best->id)) {
                best = &sp; bestScore = score; bestNotes = std::move(notes);
            }
        }
        if (!best) {
            plan.unfilled.push_back(req.panelId);
            addIssue(plan.issues, Severity::Error, "spares.unfilled",
                     "no eligible spare for panel", req.panelId);
        } else {
            used.insert(best->id);
            plan.assignments.push_back(
                SwapAssignment{req.panelId, best->id, bestScore, bestNotes});
        }
    }
    for (const auto& sp : spares)
        if (!used.count(sp.id)) plan.remainingSpares.push_back(sp.id);
    return plan;
}

int sparesNeeded(int panelCount, double pFail, double confidence) {
    if (panelCount < 0 || !finiteIn(pFail, 0.0, 1.0) ||
        !finiteIn(confidence, 0.0, 1.0) || confidence == 0.0)
        return -1;
    if (panelCount == 0 || pFail == 0.0) return 0;
    if (pFail >= 1.0) return panelCount;
    // Exact binomial CDF by PMF recurrence (stable for the small p of
    // planning use); smallest k with P(X <= k) >= confidence.
    double pmf = std::pow(1.0 - pFail, panelCount);  // P(X=0)
    double cdf = pmf;
    for (int k = 0; k < panelCount; ++k) {
        if (cdf >= confidence) return k;
        pmf *= (static_cast<double>(panelCount - k) / (k + 1)) *
               (pFail / (1.0 - pFail));
        cdf += pmf;
    }
    return panelCount;
}

// -------------------------------------------------------------- maintenance
std::vector<MaintenanceDue> maintenanceDue(
    const std::vector<MaintenanceRecord>& records, double todayDay,
    const MaintenancePolicy& policy) {
    std::vector<MaintenanceDue> due;
    for (const auto& r : records) {
        MaintenanceDue d;
        d.panelId = r.panelId;
        const double serviceAge = todayDay - r.lastServiceDay;
        if (serviceAge >= policy.serviceIntervalDays) {
            d.reasons.push_back("service-days");
            d.overdueDays = std::max(d.overdueDays,
                                     serviceAge - policy.serviceIntervalDays);
        }
        const double calAge = todayDay - r.lastCalibrationDay;
        if (calAge >= policy.calibrationIntervalDays) {
            d.reasons.push_back("calibration");
            d.overdueDays = std::max(d.overdueDays,
                                     calAge - policy.calibrationIntervalDays);
        }
        const double hoursSince = r.operatingHours - r.hoursAtLastService;
        if (hoursSince >= policy.serviceIntervalHours) {
            d.reasons.push_back("service-hours");
            d.overdueHours = hoursSince - policy.serviceIntervalHours;
        }
        if (!d.reasons.empty()) due.push_back(std::move(d));
    }
    std::sort(due.begin(), due.end(), [](const MaintenanceDue& a, const MaintenanceDue& b) {
        if (a.overdueDays != b.overdueDays) return a.overdueDays > b.overdueDays;
        if (a.overdueHours != b.overdueHours) return a.overdueHours > b.overdueHours;
        return a.panelId < b.panelId;
    });
    return due;
}

// -------------------------------------------------------------- wall score
WallHealth wallHealthScore(const TelemetryReport& tel, const DefectReport& def,
                           std::size_t maintenanceDueCount) {
    WallHealth wall;
    double score = 100.0;
    auto deduct = [&](double points, std::string why) {
        if (points <= 0) return;
        score -= points;
        wall.deductions.push_back("-" + num(points) + " " + std::move(why));
    };
    const std::size_t panels = std::max<std::size_t>(1, tel.panels.size());
    deduct(25.0 * static_cast<double>(tel.critical) / panels, "critical panels");
    deduct(10.0 * static_cast<double>(tel.stale) / panels, "stale telemetry");
    deduct(5.0 * static_cast<double>(tel.warning) / panels, "panels in warning");
    double defectSeverity = 0.0;
    for (const auto& p : def.panels) defectSeverity += p.severityScore;
    deduct(std::min(20.0, defectSeverity * 0.5), "pixel defects");
    deduct(std::min(10.0, 2.0 * static_cast<double>(def.panelsToReplace)),
           "panels recommended for replacement");
    deduct(std::min(10.0, 1.0 * static_cast<double>(maintenanceDueCount)),
           "maintenance overdue");
    wall.score = clampd(score, 0.0, 100.0);
    wall.grade = wall.score >= 90 ? "A" : wall.score >= 75 ? "B"
                 : wall.score >= 60 ? "C" : wall.score >= 40 ? "D" : "F";
    return wall;
}

// ------------------------------------------------------------------ exports
std::string telemetryCsv(const TelemetryReport& report) {
    std::ostringstream out;
    out << "panel,state,samples,last_temp_c,peak_temp_c,mean_temp_c,last_voltage_v,"
           "age_s,link_errors,alarms\n";
    for (const auto& p : report.panels) {
        std::string alarms;
        for (const auto& a : p.activeAlarms) alarms += (alarms.empty() ? "" : ";") + a;
        out << csvField(p.panelId) << ',' << toString(p.state) << ',' << p.samplesUsed
            << ',' << num(p.lastTempC) << ',' << num(p.peakTempC) << ','
            << num(p.meanTempC) << ',' << num(p.lastVoltageV) << ',' << num(p.ageSec)
            << ',' << p.linkErrorsTotal << ',' << csvField(alarms) << '\n';
    }
    return out.str();
}
std::string defectsCsv(const DefectReport& report) {
    std::ostringstream out;
    out << "panel,total,dead,stuck_on,stuck_colour,dim,ppm,clusters,largest_cluster,"
           "severity,replace\n";
    for (const auto& p : report.panels)
        out << csvField(p.panelId) << ',' << p.total << ',' << p.dead << ','
            << p.stuckOn << ',' << p.stuckColour << ',' << p.dim << ',' << num(p.ppm)
            << ',' << p.clusters << ',' << p.largestCluster << ','
            << num(p.severityScore) << ',' << (p.replaceRecommended ? "yes" : "no")
            << '\n';
    return out.str();
}
std::string healthJson(const TelemetryReport& tel, const DefectReport& def,
                       const WallHealth& wall) {
    std::ostringstream out;
    out << "{\"score\":" << num(wall.score) << ",\"grade\":\"" << wall.grade
        << "\",\"panels\":{\"ok\":" << tel.ok << ",\"warning\":" << tel.warning
        << ",\"critical\":" << tel.critical << ",\"stale\":" << tel.stale
        << "},\"defects\":{\"total\":" << def.totalDefects
        << ",\"panelsToReplace\":" << def.panelsToReplace << "},\"panelHealth\":[";
    bool first = true;
    for (const auto& p : tel.panels) {
        out << (first ? "" : ",") << "{\"id\":\"" << jsonEscape(p.panelId)
            << "\",\"state\":\"" << toString(p.state) << "\",\"peakTempC\":"
            << num(p.peakTempC) << ",\"alarms\":[";
        bool fa = true;
        for (const auto& a : p.activeAlarms)
            out << (fa ? "" : ",") << '"' << jsonEscape(a) << '"', fa = false;
        out << "]}";
        first = false;
    }
    out << "]}";
    return out.str();
}
std::string healthReport(const TelemetryReport& tel, const DefectReport& def,
                         const WallHealth& wall) {
    std::ostringstream out;
    out << "LED wall health: " << num(wall.score) << "/100 (grade " << wall.grade
        << ")\nPanels: " << tel.ok << " ok, " << tel.warning << " warning, "
        << tel.critical << " critical, " << tel.stale << " stale\n"
        << "Pixel defects: " << def.totalDefects << " total, " << def.panelsToReplace
        << " panel(s) recommended for replacement\n";
    for (const auto& d : wall.deductions) out << "  " << d << '\n';
    return out.str();
}
std::string explainHealth(const TelemetryReport& tel, const DefectReport& def,
                          const WallHealth& wall) {
    std::ostringstream out;
    out << healthReport(tel, def, wall);
    if (tel.critical)
        out << "Action: critical panel(s) first -- check airflow/brightness; "
               "consider thermal derating before the show.\n";
    if (tel.stale)
        out << "Action: stale telemetry means a monitoring blind spot; check "
               "data/power cabling to those panels.\n";
    if (def.panelsToReplace)
        out << "Action: swap flagged panel(s) from spares and recalibrate; "
               "clustered/stuck-on defects are audience-visible.\n";
    if (!tel.critical && !tel.stale && !def.panelsToReplace)
        out << "No immediate action suggested.\n";
    out << "(Advisory only; applying changes is an explicit operator action.)\n";
    return out.str();
}

}  // namespace lumen::led4
