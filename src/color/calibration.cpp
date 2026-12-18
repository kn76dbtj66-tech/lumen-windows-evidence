// LUMEN color science — fixture calibration implementation.
#include "lumen/color/calibration.hpp"
#include "lumen/color/temperature.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace lumen::color {

CalibrationProfile calibrateFromMeasurements(const std::string& fixtureId,
                                             const EmitterSet& ideal,
                                             const std::vector<Xyz>& measuredFullDrive,
                                             bool preserveHeadroom) {
    CalibrationProfile p;
    p.fixtureId = fixtureId;
    const size_t n = std::min(ideal.emitters.size(), measuredFullDrive.size());
    if (n == 0) return p;
    p.emitterGains.assign(ideal.emitters.size(), 1.0);
    double maxGain = 0.0;
    for (size_t i = 0; i < n; ++i) {
        const double idealY = ideal.emitters[i].xyzPerUnit.y;
        const double measY = measuredFullDrive[i].y;
        double gain = measY > 1e-9 ? idealY / measY : 1.0;
        gain = clampd(gain, 0.05, 4.0);
        p.emitterGains[i] = gain;
        maxGain = std::max(maxGain, gain);
    }
    if (preserveHeadroom && maxGain > 1.0)
        for (double& g : p.emitterGains) g /= maxGain;
    p.valid = true;
    return p;
}

EmitterSet measuredEmitterSet(const EmitterSet& ideal,
                              const std::vector<Xyz>& measuredFullDrive) {
    EmitterSet out = ideal;
    const size_t n = std::min(out.emitters.size(), measuredFullDrive.size());
    for (size_t i = 0; i < n; ++i)
        if (measuredFullDrive[i].isFinite() && !measuredFullDrive[i].isBlack())
            out.emitters[i].xyzPerUnit = measuredFullDrive[i];
    return out;
}

double driftFactor(const CalibrationProfile& profile, double ambientC, double lampHours) {
    const double temp = 1.0 + profile.tempCoeffPerC * (ambientC - profile.referenceAmbientC);
    const double age = 1.0 + profile.agingRatePer1000h *
                                 std::max(0.0, lampHours - profile.measuredAtHours) / 1000.0;
    return clampd(temp * age, 0.1, 2.0);
}

std::vector<double> applyCalibration(const std::vector<double>& drives,
                                     const CalibrationProfile& profile,
                                     double ambientC, double lampHours) {
    std::vector<double> out = drives;
    if (!profile.valid) return out;
    const double drift = driftFactor(profile, ambientC, lampHours);
    const double compensate = drift > 0 ? 1.0 / drift : 1.0;
    for (size_t i = 0; i < out.size(); ++i) {
        const double gain = i < profile.emitterGains.size() ? profile.emitterGains[i] : 1.0;
        out[i] = clamp01(out[i] * gain * compensate);
    }
    return out;
}

std::vector<double> whiteTrimDrives(const EmitterSet& set, double kelvin, double intensity) {
    const Xyz target = kelvinToXyz(kelvin, 1.0);
    MixOptions opts;
    opts.clampToMaxDrive = false;
    const MixResult mix = solveMix(set, target, opts);
    double mx = 0.0;
    for (double d : mix.drives) mx = std::max(mx, d);
    if (mx <= 0) return {};
    std::vector<double> out = mix.drives;
    const double scale = clamp01(intensity) / mx;
    for (double& d : out) d = clamp01(d * scale);
    return out;
}

std::vector<std::pair<std::string, Xyz>> standardTestColors(double intensity) {
    const double k = std::max(0.0, intensity);
    auto fromSrgb = [&](const char* name, Srgb c) {
        return std::make_pair(std::string(name), srgbToXyz(c) * k);
    };
    return {
        {"White D65", kelvinToXyz(6500, k)},
        {"White 3200K", kelvinToXyz(3200, k)},
        {"White 5600K", kelvinToXyz(5600, k)},
        fromSrgb("Red", {1, 0, 0}),   fromSrgb("Green", {0, 1, 0}),
        fromSrgb("Blue", {0, 0, 1}),  fromSrgb("Cyan", {0, 1, 1}),
        fromSrgb("Magenta", {1, 0, 1}), fromSrgb("Yellow", {1, 1, 0}),
        fromSrgb("Pastel Pink", {0.98, 0.75, 0.80}),
        fromSrgb("Pastel Blue", {0.65, 0.80, 0.98}),
        fromSrgb("Warm Amber", {0.98, 0.65, 0.25}),
        fromSrgb("Skin Tone", {0.90, 0.68, 0.55}),
    };
}

VerificationReport verifyCalibration(
    const EmitterSet& set, const std::vector<std::pair<std::string, Xyz>>& tests,
    const CalibrationProfile* profile, double threshold) {
    VerificationReport rep;
    rep.threshold = threshold;
    double sum = 0.0;
    // With a profile, model the real chain: console solves on the nominal
    // (ideal) set implied by the gains, applies calibration, and the actual
    // fixture (`set`) emits. Without one, solve directly on the actual set.
    EmitterSet nominal = set;
    if (profile && profile->valid) {
        for (size_t i = 0; i < nominal.emitters.size(); ++i) {
            const double g = i < profile->emitterGains.size() ? profile->emitterGains[i] : 1.0;
            nominal.emitters[i].xyzPerUnit = nominal.emitters[i].xyzPerUnit * g;
        }
    }
    for (const auto& [name, target] : tests) {
        const MixResult mix = solveMix(nominal, target);
        std::vector<double> drives = mix.drives;
        if (profile) drives = applyCalibration(drives, *profile);
        const Xyz achieved = set.combined(drives);
        const double d = deltaE2000(xyzToLab(achieved), xyzToLab(target));
        rep.entries.push_back({name, target, achieved, d});
        sum += d;
        rep.maxDeltaE = std::max(rep.maxDeltaE, d);
    }
    rep.meanDeltaE = rep.entries.empty() ? 0.0 : sum / static_cast<double>(rep.entries.size());
    rep.pass = !rep.entries.empty() && rep.maxDeltaE <= threshold;
    return rep;
}

std::string VerificationReport::summary() const {
    char buf[192];
    std::snprintf(buf, sizeof(buf),
                  "%s: %zu colors, mean dE00 %.2f, max dE00 %.2f (threshold %.2f)",
                  pass ? "PASS" : "FAIL", entries.size(), meanDeltaE, maxDeltaE, threshold);
    return buf;
}

std::string profileToText(const CalibrationProfile& p) {
    std::ostringstream os;
    os << "lumen-calibration v1\n";
    os << "fixture=" << p.fixtureId << "\n";
    os << "valid=" << (p.valid ? 1 : 0) << "\n";
    os << "reference_kelvin=" << p.referenceKelvin << "\n";
    os << "reference_ambient_c=" << p.referenceAmbientC << "\n";
    os << "temp_coeff_per_c=" << p.tempCoeffPerC << "\n";
    os << "aging_rate_per_1000h=" << p.agingRatePer1000h << "\n";
    os << "measured_at_hours=" << p.measuredAtHours << "\n";
    os << "gains=";
    for (size_t i = 0; i < p.emitterGains.size(); ++i) {
        if (i) os << ",";
        os << p.emitterGains[i];
    }
    os << "\n";
    return os.str();
}

std::optional<CalibrationProfile> profileFromText(const std::string& text) {
    CalibrationProfile p;
    bool sawHeader = false;
    std::istringstream is(text);
    std::string line;
    auto num = [](const std::string& s, double& out) {
        try { size_t used = 0; out = std::stod(s, &used); return used > 0; }
        catch (...) { return false; }
    };
    while (std::getline(is, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line == "lumen-calibration v1") { sawHeader = true; continue; }
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq), val = line.substr(eq + 1);
        double v = 0;
        if (key == "fixture") p.fixtureId = val;
        else if (key == "valid") p.valid = (val == "1" || val == "true");
        else if (key == "reference_kelvin" && num(val, v)) p.referenceKelvin = v;
        else if (key == "reference_ambient_c" && num(val, v)) p.referenceAmbientC = v;
        else if (key == "temp_coeff_per_c" && num(val, v)) p.tempCoeffPerC = v;
        else if (key == "aging_rate_per_1000h" && num(val, v)) p.agingRatePer1000h = v;
        else if (key == "measured_at_hours" && num(val, v)) p.measuredAtHours = v;
        else if (key == "gains") {
            p.emitterGains.clear();
            std::istringstream gs(val);
            std::string part;
            while (std::getline(gs, part, ',')) {
                double g = 0;
                if (num(part, g)) p.emitterGains.push_back(g);
            }
        }
    }
    if (!sawHeader) return std::nullopt;
    return p;
}

} // namespace lumen::color
