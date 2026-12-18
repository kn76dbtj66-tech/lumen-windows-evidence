// LUMEN audio8 — multiband analysis. See multiband.hpp.
#include "lumen/audio8/multiband.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::audio8 {
namespace {
constexpr double kPi = 3.14159265358979323846;

// RBJ Butterworth biquad (Q = 1/sqrt2); LR4 = two cascaded.
struct Biquad {
    double b0, b1, b2, a1, a2;
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    double process(double x) {
        double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = x; y2 = y1; y1 = y;
        return y;
    }
};
Biquad butterworth(int sr, double hz, bool lowpass) {
    double w = 2.0 * kPi * hz / sr;
    double alpha = std::sin(w) / (2.0 * 0.7071067811865476);
    double cw = std::cos(w);
    double a0 = 1.0 + alpha;
    Biquad bq;
    if (lowpass) {
        bq.b0 = (1.0 - cw) / 2.0 / a0;
        bq.b1 = (1.0 - cw) / a0;
        bq.b2 = (1.0 - cw) / 2.0 / a0;
    } else {
        bq.b0 = (1.0 + cw) / 2.0 / a0;
        bq.b1 = -(1.0 + cw) / a0;
        bq.b2 = (1.0 + cw) / 2.0 / a0;
    }
    bq.a1 = -2.0 * cw / a0;
    bq.a2 = (1.0 - alpha) / a0;
    return bq;
}
std::vector<float> lr4(std::span<const float> x, int sr, double hz, bool lowpass) {
    std::vector<float> out(x.size());
    Biquad s1 = butterworth(sr, hz, lowpass), s2 = butterworth(sr, hz, lowpass);
    for (std::size_t i = 0; i < x.size(); ++i)
        out[i] = float(s2.process(s1.process(double(x[i]))));
    return out;
}
double rmsOf(std::span<const float> x) {
    if (x.empty()) return 0.0;
    double s = 0.0;
    for (float v : x) s += double(v) * v;
    return std::sqrt(s / double(x.size()));
}
double toDb(double v) { return v > 1e-9 ? 20.0 * std::log10(v) : -120.0; }
} // namespace

std::vector<BandDef> defaultBands() {
    return {{"sub", 20, 60}, {"bass", 60, 250}, {"low-mid", 250, 500},
            {"mid", 500, 2000}, {"high-mid", 2000, 6000},
            {"presence", 6000, 10000}, {"air", 10000, 20000}};
}
std::vector<double> defaultCrossovers() { return {60, 250, 500, 2000, 6000, 10000}; }

std::vector<std::vector<float>> splitBands(std::span<const float> mono, int sampleRate,
                                           const std::vector<double>& crossovers) {
    if (mono.empty() || sampleRate <= 0) return {};
    for (double hz : crossovers)
        if (hz <= 10.0 || hz >= sampleRate / 2.0) return {};
    std::vector<std::vector<float>> bands;
    std::vector<float> rest(mono.begin(), mono.end());
    for (double hz : crossovers) {
        bands.push_back(lr4(rest, sampleRate, hz, true));
        rest = lr4(rest, sampleRate, hz, false);
    }
    bands.push_back(std::move(rest));
    return bands;
}

MultibandReport analyzeMultiband(std::span<const float> mono, int sampleRate) {
    MultibandReport rep;
    auto defs = defaultBands();
    auto bands = splitBands(mono, sampleRate, defaultCrossovers());
    if (bands.size() != defs.size()) return rep;
    rep.valid = true;
    // Skip the first 50 ms: crossover filter settling.
    std::size_t skip = std::min(mono.size() / 4, std::size_t(sampleRate / 20));
    double totalEnergy = 0.0;
    std::vector<double> energies(defs.size(), 0.0);
    for (std::size_t i = 0; i < defs.size(); ++i) {
        auto seg = std::span<const float>(bands[i]).subspan(skip);
        double rms = rmsOf(seg);
        double peak = 0.0;
        for (float v : seg) peak = std::max(peak, std::abs(double(v)));
        BandStats st;
        st.def = defs[i];
        st.rmsDb = toDb(rms);
        st.peakDb = toDb(peak);
        st.crestDb = std::max(0.0, st.peakDb - st.rmsDb);
        energies[i] = rms * rms;
        totalEnergy += energies[i];
        rep.bands.push_back(st);
    }
    // Pink target: equal energy per octave -> fraction ~ log2(high/low).
    double totalOct = 0.0;
    for (auto& d : defs) totalOct += std::log2(d.highHz / d.lowHz);
    double devSum = 0.0;
    double bestFrac = -1.0;
    for (std::size_t i = 0; i < defs.size(); ++i) {
        double frac = totalEnergy > 1e-18 ? energies[i] / totalEnergy : 0.0;
        double target = std::log2(defs[i].highHz / defs[i].lowHz) / totalOct;
        auto& st = rep.bands[i];
        st.energyFraction01 = frac;
        st.deviationDb = (frac > 1e-9 && target > 0.0)
                             ? 10.0 * std::log10(frac / target)
                             : -60.0;
        devSum += std::min(24.0, std::abs(st.deviationDb));
        if (frac > bestFrac) { bestFrac = frac; rep.dominantBand = defs[i].name; }
        if (totalEnergy > 1e-12 && std::abs(st.deviationDb) > 3.0) {
            BandEqSuggestion eq;
            eq.band = defs[i].name;
            eq.centreHz = std::sqrt(defs[i].lowHz * defs[i].highHz);
            // Correct only part-way, bounded: full correction of a mix to
            // pink is a creative decision, not a repair.
            eq.gainDb = std::clamp(-0.5 * st.deviationDb, -6.0, 6.0);
            char buf[192];
            std::snprintf(buf, sizeof buf,
                          "%s band %.1f dB vs pink target; preview %+.1f dB at "
                          "%.0f Hz (half-correction, bounded)",
                          defs[i].name.c_str(), st.deviationDb, eq.gainDb,
                          eq.centreHz);
            eq.reason = buf;
            rep.eq.push_back(eq);
        }
    }
    double meanDev = defs.empty() ? 0.0 : devSum / double(defs.size());
    rep.balanceScore01 = std::clamp(1.0 - meanDev / 18.0, 0.0, 1.0);
    if (totalEnergy <= 1e-12) { rep.balanceScore01 = 0.0; rep.dominantBand = "none"; }
    return rep;
}

std::vector<BandCoherence> bandCoherence(std::span<const float> left,
                                         std::span<const float> right,
                                         int sampleRate) {
    std::vector<BandCoherence> out;
    std::size_t n = std::min(left.size(), right.size());
    if (n == 0 || sampleRate <= 0) return out;
    auto defs = defaultBands();
    auto lb = splitBands(left.subspan(0, n), sampleRate, defaultCrossovers());
    auto rb = splitBands(right.subspan(0, n), sampleRate, defaultCrossovers());
    if (lb.size() != defs.size() || rb.size() != defs.size()) return out;
    std::size_t skip = std::min(n / 4, std::size_t(sampleRate / 20));
    for (std::size_t i = 0; i < defs.size(); ++i) {
        double sll = 0, srr = 0, slr = 0, smm = 0;
        for (std::size_t j = skip; j < n; ++j) {
            double l = lb[i][j], r = rb[i][j];
            sll += l * l; srr += r * r; slr += l * r;
            double m = 0.5 * (l + r);
            smm += m * m;
        }
        BandCoherence bc;
        bc.def = defs[i];
        double denom = std::sqrt(sll * srr);
        bc.correlation = denom > 1e-18 ? std::clamp(slr / denom, -1.0, 1.0) : 1.0;
        double stereoEnergy = 0.5 * (sll + srr);
        bc.monoLossDb = stereoEnergy > 1e-18
                            ? std::max(-60.0, std::min(0.0, 10.0 * std::log10(
                                              (smm + 1e-18) / stereoEnergy)))
                            : 0.0;
        bc.phaseRisk = bc.correlation < 0.2 && stereoEnergy > 1e-12;
        out.push_back(bc);
    }
    return out;
}

std::string explainMultiband(const MultibandReport& r) {
    if (!r.valid) return "multiband: no usable signal";
    char buf[512];
    std::snprintf(buf, sizeof buf,
                  "multiband: dominant band %s, pink-balance score %.2f, %zu EQ "
                  "suggestion(s) (preview, bounded +-6 dB)",
                  r.dominantBand.c_str(), r.balanceScore01, r.eq.size());
    return buf;
}

std::string multibandJson(const MultibandReport& r) {
    char buf[512];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":%s,\"dominantBand\":\"%s\",\"balanceScore01\":%.3f,"
                  "\"bands\":[",
                  r.valid ? "true" : "false", r.dominantBand.c_str(),
                  r.balanceScore01);
    std::string out = buf;
    for (std::size_t i = 0; i < r.bands.size(); ++i) {
        const auto& b = r.bands[i];
        std::snprintf(buf, sizeof buf,
                      "%s{\"name\":\"%s\",\"rmsDb\":%.1f,\"crestDb\":%.1f,"
                      "\"energyFraction01\":%.4f,\"deviationDb\":%.1f}",
                      i ? "," : "", b.def.name.c_str(), b.rmsDb, b.crestDb,
                      b.energyFraction01, b.deviationDb);
        out += buf;
    }
    out += "]}";
    return out;
}

} // namespace lumen::audio8
