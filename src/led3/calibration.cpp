// LUMEN led3 panel calibration implementation. Demo/planning only.
#include "lumen/led3/calibration.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <sstream>

namespace lumen::led3 {
namespace {

// Solve M * g = t for a 3x3 M given by columns. False if (near-)singular.
bool solve3(const std::array<Xyz, 3>& col, Xyz t, std::array<double, 3>& g) {
    double a[3][4] = {{col[0].x, col[1].x, col[2].x, t.x},
                      {col[0].y, col[1].y, col[2].y, t.y},
                      {col[0].z, col[1].z, col[2].z, t.z}};
    for (int c = 0; c < 3; ++c) {
        int pivot = c;
        for (int r = c + 1; r < 3; ++r)
            if (std::abs(a[r][c]) > std::abs(a[pivot][c])) pivot = r;
        if (std::abs(a[pivot][c]) < 1e-12) return false;
        if (pivot != c)
            for (int k = c; k < 4; ++k) std::swap(a[pivot][k], a[c][k]);
        for (int r = c + 1; r < 3; ++r) {
            const double f = a[r][c] / a[c][c];
            for (int k = c; k < 4; ++k) a[r][k] -= f * a[c][k];
        }
    }
    for (int r = 2; r >= 0; --r) {
        double s = a[r][3];
        for (int k = r + 1; k < 3; ++k) s -= a[r][k] * g[static_cast<std::size_t>(k)];
        g[static_cast<std::size_t>(r)] = s / a[r][r];
    }
    return true;
}

std::array<Xyz, 3> primaryColumns(const PanelMeasurement& m) {
    return {xyYToXyz(m.primaries.r, m.lumR), xyYToXyz(m.primaries.g, m.lumG),
            xyYToXyz(m.primaries.b, m.lumB)};
}
Xyz applyGains(const std::array<Xyz, 3>& col, const std::array<double, 3>& g) {
    return {col[0].x * g[0] + col[1].x * g[1] + col[2].x * g[2],
            col[0].y * g[0] + col[1].y * g[1] + col[2].y * g[2],
            col[0].z * g[0] + col[1].z * g[1] + col[2].z * g[2]};
}
// x+y == 1 is valid (z = 0, e.g. a deep-red primary at 0.68/0.32).
bool validXy(Xy p) { return finiteIn(p.x, 0.0, 1.0) && finiteIn(p.y, 0.001, 1.0) && p.x + p.y <= 1.0 + 1e-9; }

std::vector<std::string> splitCsvLine(const std::string& line) {
    std::vector<std::string> out;
    std::string cur;
    bool quoted = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (quoted) {
            if (c == '"' && i + 1 < line.size() && line[i + 1] == '"') { cur += '"'; ++i; }
            else if (c == '"') quoted = false;
            else cur += c;
        } else if (c == '"') quoted = true;
        else if (c == ',') { out.push_back(cur); cur.clear(); }
        else if (c != '\r') cur += c;
    }
    out.push_back(cur);
    return out;
}
bool parseDouble(const std::string& s, double& v) {
    if (s.empty()) return false;
    try {
        std::size_t used = 0;
        v = std::stod(s, &used);
        return used == s.size() && std::isfinite(v);
    } catch (...) { return false; }
}
double median(std::vector<double> v) {
    if (v.empty()) return 0;
    std::sort(v.begin(), v.end());
    const std::size_t n = v.size();
    return n % 2 ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]);
}
} // namespace

// ------------------------------------------------------------ colour basics
Xyz xyYToXyz(Xy xy, double luminanceY) noexcept {
    if (!std::isfinite(xy.x) || !std::isfinite(xy.y) || !std::isfinite(luminanceY) ||
        xy.y <= 0.0 || luminanceY < 0.0)
        return {};
    return {xy.x / xy.y * luminanceY, luminanceY,
            (1.0 - xy.x - xy.y) / xy.y * luminanceY};
}
Xy xyzToXy(Xyz v) noexcept {
    const double s = v.x + v.y + v.z;
    if (!std::isfinite(s) || s <= 0.0) return {};
    return {v.x / s, v.y / s};
}
Lab xyzToLab(Xyz v, Xyz ref) noexcept {
    auto f = [](double t) {
        constexpr double d = 6.0 / 29.0;
        return t > d * d * d ? std::cbrt(t) : t / (3.0 * d * d) + 4.0 / 29.0;
    };
    if (ref.x <= 0 || ref.y <= 0 || ref.z <= 0) return {};
    const double fx = f(v.x / ref.x), fy = f(v.y / ref.y), fz = f(v.z / ref.z);
    return {116.0 * fy - 16.0, 500.0 * (fx - fy), 200.0 * (fy - fz)};
}
double deltaE76(Lab a, Lab b) noexcept {
    const double dl = a.l - b.l, da = a.a - b.a, db = a.b - b.b;
    return std::sqrt(dl * dl + da * da + db * db);
}
double deltaXy(Xy a, Xy b) noexcept { return std::hypot(a.x - b.x, a.y - b.y); }

Xy whitePresetXy(WhitePreset p) noexcept {
    switch (p) {
        case WhitePreset::D65: return {0.3127, 0.3290};
        case WhitePreset::D63: return {0.3140, 0.3510};
        case WhitePreset::D50: return {0.3457, 0.3585};
        case WhitePreset::Tungsten3200: return {0.4230, 0.3990};
        case WhitePreset::Cool9300: return {0.2850, 0.2930};
    }
    return {0.3127, 0.3290};
}
const char* toString(WhitePreset p) noexcept {
    switch (p) {
        case WhitePreset::D65: return "D65";
        case WhitePreset::D63: return "D63";
        case WhitePreset::D50: return "D50";
        case WhitePreset::Tungsten3200: return "3200K";
        case WhitePreset::Cool9300: return "9300K";
    }
    return "D65";
}
std::optional<Xy> kelvinToXy(double kelvin) noexcept {
    if (!finiteIn(kelvin, 1667.0, 25000.0)) return std::nullopt;
    const double t = kelvin, t2 = t * t, t3 = t2 * t;
    double x;
    if (t <= 4000.0) x = -0.2661239e9 / t3 - 0.2343589e6 / t2 + 0.8776956e3 / t + 0.179910;
    else x = -3.0258469e9 / t3 + 2.1070379e6 / t2 + 0.2226347e3 / t + 0.240390;
    double y;
    if (t <= 2222.0) y = -1.1063814 * x * x * x - 1.34811020 * x * x + 2.18555832 * x - 0.20219683;
    else if (t <= 4000.0) y = -0.9549476 * x * x * x - 1.37418593 * x * x + 2.09137015 * x - 0.16748867;
    else y = 3.0817580 * x * x * x - 5.87338670 * x * x + 3.75112997 * x - 0.37001483;
    return Xy{x, y};
}
Primaries gamutPrimaries(GamutPreset p) noexcept {
    switch (p) {
        case GamutPreset::SrgbRec709: return {{0.64, 0.33}, {0.30, 0.60}, {0.15, 0.06}};
        case GamutPreset::DciP3: return {{0.680, 0.320}, {0.265, 0.690}, {0.150, 0.060}};
        case GamutPreset::Rec2020: return {{0.708, 0.292}, {0.170, 0.797}, {0.131, 0.046}};
    }
    return {{0.64, 0.33}, {0.30, 0.60}, {0.15, 0.06}};
}
double gamutAreaXy(Primaries p) noexcept {
    return 0.5 * std::abs(p.r.x * (p.g.y - p.b.y) + p.g.x * (p.b.y - p.r.y) +
                          p.b.x * (p.r.y - p.g.y));
}
double gamutAreaRatio(Primaries measured, GamutPreset ref) noexcept {
    const double refArea = gamutAreaXy(gamutPrimaries(ref));
    return refArea > 0 ? gamutAreaXy(measured) / refArea : 0.0;
}
bool xyInsideGamut(Xy pt, Primaries p) noexcept {
    const double den = (p.g.y - p.b.y) * (p.r.x - p.b.x) + (p.b.x - p.g.x) * (p.r.y - p.b.y);
    if (std::abs(den) < 1e-12) return false;
    const double a = ((p.g.y - p.b.y) * (pt.x - p.b.x) + (p.b.x - p.g.x) * (pt.y - p.b.y)) / den;
    const double b = ((p.b.y - p.r.y) * (pt.x - p.b.x) + (p.r.x - p.b.x) * (pt.y - p.b.y)) / den;
    const double c = 1.0 - a - b;
    constexpr double eps = -1e-9;
    return a >= eps && b >= eps && c >= eps;
}

// ------------------------------------------------------------- measurements
IssueList validateMeasurement(const PanelMeasurement& m) {
    IssueList issues;
    auto err = [&](const char* code, const std::string& msg) {
        addIssue(issues, Severity::Error, code, msg, m.id);
    };
    if (m.id.empty()) err("panel.id_empty", "panel id is empty");
    if (!validXy(m.primaries.r) || !validXy(m.primaries.g) || !validXy(m.primaries.b))
        err("panel.primaries_invalid", "primary chromaticity outside xy triangle");
    if (!positiveFinite(m.lumR) || !positiveFinite(m.lumG) || !positiveFinite(m.lumB))
        err("panel.luminance_invalid", "channel luminance must be positive (nits)");
    if (!validXy(m.measuredWhite) || !positiveFinite(m.measuredWhiteNits))
        err("panel.white_invalid", "measured white xy/nits invalid");
    if (!finiteIn(m.measuredGamma, 0.5, 4.0))
        err("panel.gamma_invalid", "measured gamma outside 0.5..4.0");
    if (!finiteIn(m.temperatureC, -20.0, 90.0))
        addIssue(issues, Severity::Warning, "panel.temperature_unusual",
                 "measurement temperature outside -20..90 C", m.id);
    if (m.ageHours < 0 || !std::isfinite(m.ageHours))
        err("panel.age_invalid", "age hours must be >= 0");
    if (m.deadPixels < 0 || m.totalPixels < 0 || m.deadPixels > m.totalPixels)
        err("panel.dead_pixels_invalid", "dead/total pixel counts inconsistent");
    if (!m.uniformity.empty()) {
        if (m.uniCols <= 0 || m.uniRows <= 0 ||
            static_cast<std::size_t>(m.uniCols) * static_cast<std::size_t>(m.uniRows) !=
                m.uniformity.size())
            err("panel.uniformity_shape", "uniformity grid size != cols*rows");
        for (double v : m.uniformity)
            if (!positiveFinite(v)) {
                err("panel.uniformity_value", "uniformity sample must be positive");
                break;
            }
    }
    // Cross-check: channel luminances should roughly sum to white luminance.
    if (positiveFinite(m.measuredWhiteNits) && positiveFinite(m.lumR + m.lumG + m.lumB)) {
        const double sum = m.lumR + m.lumG + m.lumB;
        if (std::abs(sum - m.measuredWhiteNits) / m.measuredWhiteNits > 0.15)
            addIssue(issues, Severity::Warning, "panel.luminance_mismatch",
                     "R+G+B luminance differs from measured white by >15%", m.id);
    }
    return issues;
}

double maxLuminanceAtWhite(const PanelMeasurement& m, Xy white) {
    if (!validXy(white) || hasErrors(validateMeasurement(m))) return 0.0;
    std::array<double, 3> g{};
    if (!solve3(primaryColumns(m), xyYToXyz(white, 1.0), g)) return 0.0;
    const double mx = std::max({g[0], g[1], g[2]});
    if (mx <= 0 || g[0] < 0 || g[1] < 0 || g[2] < 0) return 0.0; // out of gamut
    return 1.0 / mx;
}

PanelCorrection computeCorrection(const PanelMeasurement& m, const CalTarget& target) {
    PanelCorrection out;
    out.panelId = m.id;
    out.issues = validateMeasurement(m);
    if (!validXy(target.white) || !positiveFinite(target.luminanceNits))
        addIssue(out.issues, Severity::Error, "target.invalid",
                 "target white/luminance invalid", m.id);
    if (hasErrors(out.issues)) return out;

    const auto col = primaryColumns(m);
    std::array<double, 3> g{};
    if (!solve3(col, xyYToXyz(target.white, target.luminanceNits), g)) {
        addIssue(out.issues, Severity::Error, "panel.singular_primaries",
                 "primaries are degenerate (singular matrix)", m.id);
        return out;
    }
    out.inGamut = xyInsideGamut(target.white, m.primaries) && g[0] >= 0 && g[1] >= 0 && g[2] >= 0;
    if (!out.inGamut)
        addIssue(out.issues, Severity::Warning, "panel.white_out_of_gamut",
                 "target white is outside the measured gamut; gains clamped", m.id);
    for (double& v : g) v = std::max(0.0, v);
    const double mx = std::max({g[0], g[1], g[2]});
    out.achievableNits = mx > 0 ? target.luminanceNits / mx : 0.0;
    out.reachable = mx <= 1.0 + 1e-9;
    if (!out.reachable) {
        for (double& v : g) v /= mx; // preserve white point, give up luminance
        addIssue(out.issues, Severity::Warning, "panel.luminance_unreachable",
                 "panel reaches " + num(out.achievableNits) + " of " +
                     num(target.luminanceNits) + " nits at target white", m.id);
    }
    out.gainR = clamp01(g[0]); out.gainG = clamp01(g[1]); out.gainB = clamp01(g[2]);
    const Xyz predicted = applyGains(col, {out.gainR, out.gainG, out.gainB});
    out.predictedNits = predicted.y;
    out.predictedWhite = xyzToXy(predicted);
    const Xyz ref = xyYToXyz(target.white, std::max(predicted.y, 1e-9));
    out.deltaEWhite = deltaE76(xyzToLab(predicted, ref), xyzToLab(ref, ref));
    if (out.deltaEWhite > target.maxDeltaE)
        addIssue(out.issues, Severity::Warning, "panel.delta_e_high",
                 "predicted white deltaE " + num(out.deltaEWhite) + " exceeds tolerance", m.id);
    if (m.totalPixels > 0) {
        const double ppm = 1e6 * static_cast<double>(m.deadPixels) /
                           static_cast<double>(m.totalPixels);
        if (ppm > target.maxDeadPixelPpm)
            addIssue(out.issues, Severity::Warning, "panel.dead_pixels_high",
                     "dead pixel rate " + num(ppm) + " ppm exceeds tolerance", m.id);
    }
    return out;
}

// --------------------------------------------------------------- uniformity
UniformityStats analyzeUniformity(const PanelMeasurement& m) {
    UniformityStats s;
    if (m.uniformity.empty()) return s;
    for (double v : m.uniformity)
        if (!positiveFinite(v)) return s;
    s.valid = true;
    s.min = *std::min_element(m.uniformity.begin(), m.uniformity.end());
    s.max = *std::max_element(m.uniformity.begin(), m.uniformity.end());
    double sum = 0;
    for (double v : m.uniformity) sum += v;
    s.mean = sum / static_cast<double>(m.uniformity.size());
    double var = 0;
    for (std::size_t i = 0; i < m.uniformity.size(); ++i) {
        const double d = m.uniformity[i] - s.mean;
        var += d * d;
        const double devPct = std::abs(d) / s.mean * 100.0;
        if (devPct > s.maxDevPct) { s.maxDevPct = devPct; s.worstIndex = i; }
    }
    s.stdDev = std::sqrt(var / static_cast<double>(m.uniformity.size()));
    s.minMaxRatio = s.max > 0 ? s.min / s.max : 0.0;
    return s;
}
std::vector<double> uniformityGainMap(const PanelMeasurement& m, FlattenMode mode,
                                      double minGain) {
    const UniformityStats s = analyzeUniformity(m);
    if (!s.valid) return {};
    const double floorGain = clampd(minGain, 0.0, 1.0);
    std::vector<double> gains;
    gains.reserve(m.uniformity.size());
    for (double v : m.uniformity) {
        const double want = (mode == FlattenMode::ToMin ? s.min : s.mean) / v;
        gains.push_back(clampd(want, floorGain, 1.0));
    }
    return gains;
}

// ------------------------------------------------------------ wall / seams
const char* toString(SeamRisk r) noexcept {
    switch (r) {
        case SeamRisk::Low: return "low";
        case SeamRisk::Medium: return "medium";
        case SeamRisk::High: return "high";
    }
    return "low";
}
std::vector<SeamFinding> seamReport(const std::vector<PanelMeasurement>& panels,
                                    const std::vector<PanelPosition>& positions,
                                    IssueList* issues) {
    std::map<std::string, const PanelMeasurement*> byId;
    for (const auto& p : panels) byId[p.id] = &p;
    std::map<std::pair<int, int>, std::string> grid;
    for (const auto& pos : positions) {
        if (!byId.count(pos.panelId)) {
            if (issues) addIssue(*issues, Severity::Error, "seam.unknown_panel",
                                 "position references unknown panel", pos.panelId);
            continue;
        }
        if (!grid.emplace(std::pair{pos.row, pos.col}, pos.panelId).second && issues)
            addIssue(*issues, Severity::Error, "seam.duplicate_cell",
                     "two panels claim the same grid cell", pos.panelId);
    }
    const Xyz d65 = xyYToXyz(whitePresetXy(WhitePreset::D65), 100.0);
    std::vector<SeamFinding> out;
    for (const auto& [cell, id] : grid) {
        for (const auto& d : {std::pair{0, 1}, std::pair{1, 0}}) {
            const auto it = grid.find({cell.first + d.first, cell.second + d.second});
            if (it == grid.end()) continue;
            const PanelMeasurement& a = *byId[id];
            const PanelMeasurement& b = *byId[it->second];
            SeamFinding f;
            f.panelA = id; f.panelB = it->second;
            const double mean = 0.5 * (a.measuredWhiteNits + b.measuredWhiteNits);
            f.luminanceDiffPct = mean > 0
                ? std::abs(a.measuredWhiteNits - b.measuredWhiteNits) / mean * 100.0 : 0.0;
            auto lab = [&](const PanelMeasurement& p) {
                // Normalise luminance so deltaE reflects chromaticity, not brightness.
                return xyzToLab(xyYToXyz(p.measuredWhite, 100.0), d65);
            };
            f.deltaEWhite = deltaE76(lab(a), lab(b));
            f.batchMismatch = !a.batch.empty() && !b.batch.empty() && a.batch != b.batch;
            if (f.luminanceDiffPct > 8.0 || f.deltaEWhite > 5.0) f.risk = SeamRisk::High;
            else if (f.luminanceDiffPct > 3.0 || f.deltaEWhite > 2.5 || f.batchMismatch)
                f.risk = SeamRisk::Medium;
            out.push_back(std::move(f));
        }
    }
    return out;
}

const PanelCorrection* WallCalibration::find(const std::string& panelId) const {
    for (const auto& c : corrections)
        if (c.panelId == panelId) return &c;
    return nullptr;
}

WallCalibration calibrateWall(const std::vector<PanelMeasurement>& panels,
                              const CalTarget& target, const WallCalOptions& opt) {
    WallCalibration w;
    w.targetUsed = target;
    if (panels.empty()) {
        addIssue(w.issues, Severity::Error, "wall.empty", "no panels to calibrate");
        return w;
    }
    std::vector<double> achievable;
    achievable.reserve(panels.size());
    for (const auto& p : panels) achievable.push_back(maxLuminanceAtWhite(p, target.white));

    std::vector<bool> outlier(panels.size(), false);
    if (opt.rejectOutliers && panels.size() >= 4) {
        std::vector<double> vals;
        for (double v : achievable) if (v > 0) vals.push_back(v);
        const double med = median(vals);
        std::vector<double> devs;
        for (double v : vals) devs.push_back(std::abs(v - med));
        // MAD is 0 when most panels are identical (the common case: one
        // tired panel among equals). Fall back to a 2%-of-median scale so
        // the modified z-score still flags a panel ~10%+ below the median.
        const double mad = std::max(median(devs), 0.02 * std::abs(med));
        if (mad > 1e-9) {
            for (std::size_t i = 0; i < panels.size(); ++i) {
                if (achievable[i] <= 0) continue;
                const double mz = 0.6745 * (achievable[i] - med) / mad;
                if (mz < -opt.outlierMadFactor) { // only dim outliers hold the wall back
                    outlier[i] = true;
                    w.outlierIds.push_back(panels[i].id);
                    addIssue(w.issues, Severity::Warning, "wall.luminance_outlier",
                             "panel is a dim outlier and excluded from the common target",
                             panels[i].id);
                }
            }
        }
    }
    double common = target.luminanceNits;
    bool anyUsable = false;
    for (std::size_t i = 0; i < panels.size(); ++i) {
        if (outlier[i] || achievable[i] <= 0) continue;
        common = std::min(common, achievable[i]);
        anyUsable = true;
    }
    if (!anyUsable) {
        addIssue(w.issues, Severity::Error, "wall.no_usable_panel",
                 "no panel can reach the target white point");
        common = 0;
    }
    w.commonAchievableNits = common;
    const double headroom = clampd(opt.headroomPct, 0.0, 90.0);
    w.targetUsed.luminanceNits = common * (1.0 - headroom / 100.0);

    double sumDe = 0;
    for (const auto& p : panels) {
        PanelCorrection c = computeCorrection(p, w.targetUsed);
        sumDe += c.deltaEWhite;
        w.maxDeltaE = std::max(w.maxDeltaE, c.deltaEWhite);
        for (const auto& i : c.issues)
            if (i.severity == Severity::Error) w.issues.push_back(i);
        w.corrections.push_back(std::move(c));
    }
    w.meanDeltaE = sumDe / static_cast<double>(panels.size());
    return w;
}

// ------------------------------------------------------- aging / temperature
double predictLuminance(double nitsNow, double extraHours, double halfLifeHours) noexcept {
    if (!positiveFinite(nitsNow) || !positiveFinite(halfLifeHours) ||
        !std::isfinite(extraHours) || extraHours < 0)
        return 0.0;
    return nitsNow * std::pow(0.5, extraHours / halfLifeHours);
}
double hoursToFraction(double fraction, double halfLifeHours) noexcept {
    if (!finiteIn(fraction, 0.001, 0.999) || !positiveFinite(halfLifeHours)) return -1.0;
    return halfLifeHours * std::log(fraction) / std::log(0.5);
}
double temperatureDerateFactor(double temperatureC, double referenceC,
                               double pctPerDegC) noexcept {
    if (!std::isfinite(temperatureC) || !std::isfinite(referenceC) ||
        !std::isfinite(pctPerDegC))
        return 1.0;
    const double over = std::max(0.0, temperatureC - referenceC);
    return clampd(1.0 - over * pctPerDegC / 100.0, 0.1, 1.0);
}
double effectiveLuminance(const PanelMeasurement& m, double atTemperatureC, double extraHours,
                          double halfLifeHours) noexcept {
    const double aged = predictLuminance(m.measuredWhiteNits, extraHours, halfLifeHours);
    return aged * temperatureDerateFactor(atTemperatureC) /
           temperatureDerateFactor(m.temperatureC);
}

// ---------------------------------------------------------------- gamma LUT
std::vector<double> makeGammaLut(std::size_t size, double measuredGamma, double targetGamma,
                                 double blackLevel) {
    if (size < 2 || !finiteIn(measuredGamma, 0.1, 5.0) || !finiteIn(targetGamma, 0.1, 5.0) ||
        !finiteIn(blackLevel, 0.0, 0.5))
        return {};
    std::vector<double> lut(size);
    const double exponent = targetGamma / measuredGamma;
    for (std::size_t i = 0; i < size; ++i) {
        const double in = static_cast<double>(i) / static_cast<double>(size - 1);
        lut[i] = clamp01(blackLevel + (1.0 - blackLevel) * std::pow(in, exponent));
    }
    lut[0] = clamp01(blackLevel);
    lut[size - 1] = 1.0;
    return lut;
}
bool lutIsMonotonic(const std::vector<double>& lut) noexcept {
    for (std::size_t i = 1; i < lut.size(); ++i)
        if (!(lut[i] >= lut[i - 1])) return false;
    return true;
}
std::uint8_t applyLut8(const std::vector<double>& lut, double gain, std::uint8_t value) noexcept {
    if (lut.empty() || !std::isfinite(gain)) return value;
    const std::size_t idx = static_cast<std::size_t>(
        std::llround(static_cast<double>(value) / 255.0 *
                     static_cast<double>(lut.size() - 1)));
    const double out = clamp01(lut[std::min(idx, lut.size() - 1)] * clamp01(gain));
    return static_cast<std::uint8_t>(std::llround(out * 255.0));
}

// ----------------------------------------------------------------- sessions
bool recalibrationDue(const CalSession& s, std::int64_t nowUnix, double maxAgeDays,
                      const std::vector<double>& currentAgeHours, double maxPanelHours) {
    if (maxAgeDays > 0 && nowUnix > s.createdUnix &&
        static_cast<double>(nowUnix - s.createdUnix) > maxAgeDays * 86400.0)
        return true;
    const std::size_t n = std::min(s.panels.size(), currentAgeHours.size());
    for (std::size_t i = 0; i < n; ++i)
        if (currentAgeHours[i] - s.panels[i].ageHours > maxPanelHours) return true;
    return false;
}

std::vector<PanelMeasurement> parseMeasurementsCsv(const std::string& text, IssueList& issues) {
    std::vector<PanelMeasurement> out;
    std::istringstream in(text);
    std::string line;
    if (!std::getline(in, line) || line.rfind("id,", 0) != 0) {
        addIssue(issues, Severity::Error, "csv.header_missing",
                 "first line must be the documented header starting with id,");
        return out;
    }
    int lineNo = 1;
    while (std::getline(in, line)) {
        ++lineNo;
        if (line.empty() || line == "\r") continue;
        const auto f = splitCsvLine(line);
        if (f.size() != 20) {
            addIssue(issues, Severity::Error, "csv.column_count",
                     "line " + std::to_string(lineNo) + ": expected 20 columns");
            continue;
        }
        PanelMeasurement m;
        m.id = f[0]; m.serial = f[1]; m.batch = f[2];
        double* nums[] = {&m.primaries.r.x, &m.primaries.r.y, &m.primaries.g.x,
                          &m.primaries.g.y, &m.primaries.b.x, &m.primaries.b.y,
                          &m.lumR, &m.lumG, &m.lumB, &m.measuredWhite.x, &m.measuredWhite.y,
                          &m.measuredWhiteNits, &m.measuredGamma, &m.temperatureC, &m.ageHours};
        bool bad = false;
        for (std::size_t i = 0; i < 15; ++i)
            if (!parseDouble(f[3 + i], *nums[i])) bad = true;
        double dead = 0, total = 0;
        if (!parseDouble(f[18], dead) || !parseDouble(f[19], total)) bad = true;
        if (bad) {
            addIssue(issues, Severity::Error, "csv.number_parse",
                     "line " + std::to_string(lineNo) + ": non-numeric field", m.id);
            continue;
        }
        m.deadPixels = static_cast<std::int64_t>(dead);
        m.totalPixels = static_cast<std::int64_t>(total);
        IssueList v = validateMeasurement(m);
        if (hasErrors(v)) {
            for (auto& i : v) issues.push_back(std::move(i));
            continue;
        }
        out.push_back(std::move(m));
    }
    return out;
}

std::string measurementsToCsv(const std::vector<PanelMeasurement>& panels) {
    std::string out =
        "id,serial,batch,r_x,r_y,g_x,g_y,b_x,b_y,lum_r,lum_g,lum_b,white_x,white_y,"
        "white_nits,gamma,temp_c,age_hours,dead_pixels,total_pixels\n";
    for (const auto& m : panels) {
        out += csvField(m.id) + "," + csvField(m.serial) + "," + csvField(m.batch) + "," +
               num(m.primaries.r.x) + "," + num(m.primaries.r.y) + "," + num(m.primaries.g.x) +
               "," + num(m.primaries.g.y) + "," + num(m.primaries.b.x) + "," +
               num(m.primaries.b.y) + "," + num(m.lumR) + "," + num(m.lumG) + "," + num(m.lumB) +
               "," + num(m.measuredWhite.x) + "," + num(m.measuredWhite.y) + "," +
               num(m.measuredWhiteNits) + "," + num(m.measuredGamma) + "," +
               num(m.temperatureC) + "," + num(m.ageHours) + "," +
               std::to_string(m.deadPixels) + "," + std::to_string(m.totalPixels) + "\n";
    }
    return out;
}
std::string wallCalibrationToCsv(const WallCalibration& w) {
    std::string out =
        "panel,gain_r,gain_g,gain_b,achievable_nits,predicted_nits,predicted_white_x,"
        "predicted_white_y,delta_e,reachable,in_gamut\n";
    for (const auto& c : w.corrections)
        out += csvField(c.panelId) + "," + num(c.gainR) + "," + num(c.gainG) + "," +
               num(c.gainB) + "," + num(c.achievableNits) + "," + num(c.predictedNits) + "," +
               num(c.predictedWhite.x) + "," + num(c.predictedWhite.y) + "," +
               num(c.deltaEWhite) + "," + (c.reachable ? "1" : "0") + "," +
               (c.inGamut ? "1" : "0") + "\n";
    return out;
}
std::string wallCalibrationToJson(const WallCalibration& w) {
    std::string out = "{\"target\":{\"whiteX\":" + num(w.targetUsed.white.x) +
                      ",\"whiteY\":" + num(w.targetUsed.white.y) +
                      ",\"luminanceNits\":" + num(w.targetUsed.luminanceNits) +
                      ",\"gamma\":" + num(w.targetUsed.gamma) +
                      "},\"commonAchievableNits\":" + num(w.commonAchievableNits) +
                      ",\"meanDeltaE\":" + num(w.meanDeltaE) +
                      ",\"maxDeltaE\":" + num(w.maxDeltaE) + ",\"outliers\":[";
    for (std::size_t i = 0; i < w.outlierIds.size(); ++i)
        out += (i ? "," : "") + std::string("\"") + jsonEscape(w.outlierIds[i]) + "\"";
    out += "],\"panels\":[";
    for (std::size_t i = 0; i < w.corrections.size(); ++i) {
        const auto& c = w.corrections[i];
        out += (i ? "," : "") + std::string("{\"id\":\"") + jsonEscape(c.panelId) +
               "\",\"gainR\":" + num(c.gainR) + ",\"gainG\":" + num(c.gainG) +
               ",\"gainB\":" + num(c.gainB) + ",\"predictedNits\":" + num(c.predictedNits) +
               ",\"deltaE\":" + num(c.deltaEWhite) +
               ",\"reachable\":" + (c.reachable ? "true" : "false") + "}";
    }
    out += "]}\n";
    return out;
}
std::string wallCalibrationReport(const WallCalibration& w) {
    std::ostringstream ss;
    ss << "LUMEN LED panel calibration (planning preview, demo mode)\n"
       << "Target white xy=(" << num(w.targetUsed.white.x) << "," << num(w.targetUsed.white.y)
       << ") at " << num(w.targetUsed.luminanceNits) << " nits, gamma "
       << num(w.targetUsed.gamma) << "\n"
       << "Common achievable: " << num(w.commonAchievableNits) << " nits, panels: "
       << w.corrections.size() << ", outliers: " << w.outlierIds.size()
       << ", mean/max deltaE: " << num(w.meanDeltaE) << "/" << num(w.maxDeltaE) << "\n";
    for (const auto& c : w.corrections)
        ss << "  " << c.panelId << " gains " << num(c.gainR) << "/" << num(c.gainG) << "/"
           << num(c.gainB) << " -> " << num(c.predictedNits) << " nits"
           << (c.reachable ? "" : " (below target)") << "\n";
    for (const auto& i : w.issues)
        ss << "  [" << toString(i.severity) << "] " << i.code << ": " << i.message
           << (i.subjectId.empty() ? "" : " (" + i.subjectId + ")") << "\n";
    return ss.str();
}

// ----------------------------------------------------------------- AI hooks
TargetSuggestion suggestTarget(const std::vector<PanelMeasurement>& panels, WhitePreset white) {
    TargetSuggestion s;
    s.target.white = whitePresetXy(white);
    if (panels.empty()) {
        s.confidence = 0;
        s.rationale = "no measurements supplied";
        return s;
    }
    double common = 1e18;
    std::size_t usable = 0;
    for (const auto& p : panels) {
        const double a = maxLuminanceAtWhite(p, s.target.white);
        if (a > 0) { common = std::min(common, a); ++usable; }
    }
    if (usable == 0) {
        s.confidence = 0.1;
        s.rationale = "no panel can reach the requested white point";
        return s;
    }
    // 90% of common max, rounded down to a tidy 25-nit step, leaves aging headroom.
    s.target.luminanceNits = std::max(25.0, std::floor(common * 0.9 / 25.0) * 25.0);
    s.confidence = clamp01(0.4 + 0.6 * static_cast<double>(usable) /
                                     static_cast<double>(panels.size()));
    s.rationale = "90% of the dimmest panel's achievable luminance at " +
                  std::string(toString(white)) + " (" + num(common) +
                  " nits), rounded down to 25 nits for aging headroom";
    return s;
}
std::vector<std::string> explainWallCalibration(const WallCalibration& w) {
    std::vector<std::string> out;
    out.push_back("Wall runs at " + num(w.targetUsed.luminanceNits) +
                  " nits so every non-outlier panel can match the target white.");
    for (const auto& id : w.outlierIds)
        out.push_back("Panel " + id +
                      " is a dim outlier: replace, relegate to a less visible position, "
                      "or accept it running below the wall luminance.");
    for (const auto& c : w.corrections)
        if (!c.reachable)
            out.push_back("Panel " + c.panelId + " reaches only " + num(c.predictedNits) +
                          " nits at the target white; check age, temperature and batch.");
    if (w.maxDeltaE > w.targetUsed.maxDeltaE)
        out.push_back("Worst white deltaE " + num(w.maxDeltaE) +
                      " exceeds tolerance; a panel white point is outside gamut or the "
                      "meter reading should be repeated.");
    if (out.size() == 1)
        out.push_back("All panels reach the target within tolerance; no action suggested.");
    return out;
}

} // namespace lumen::led3
