#include "lumen/audio3/energy_curve.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

#include "internal.hpp"

namespace lumen::audio3 {
using namespace detail;

static void finalize(EnergyCurve& c, const EnergyOptions& opt) {
    if (c.points.empty()) return;
    std::vector<double> dbs;
    for (auto& p : c.points) dbs.push_back(p.rmsDb);
    c.floorDb = percentile(dbs, opt.floorPercentile);
    c.ceilDb = percentile(dbs, opt.ceilPercentile);
    if (c.ceilDb - c.floorDb < 6.0) {  // near-constant level: widen honestly
        const double mid = 0.5 * (c.ceilDb + c.floorDb);
        c.floorDb = mid - 3.0;
        c.ceilDb = mid + 3.0;
    }
    for (auto& p : c.points)
        p.norm = clamp01((p.rmsDb - c.floorDb) / (c.ceilDb - c.floorDb));
    // Moving-average smoothing of norm.
    const double hop = c.points.size() > 1 ? c.points[1].timeSec - c.points[0].timeSec : opt.hopSec;
    const int half = std::max(0, int(std::round(opt.smoothSec / std::max(1e-6, hop) / 2.0)));
    if (half > 0) {
        std::vector<double> raw;
        for (auto& p : c.points) raw.push_back(p.norm);
        for (std::size_t i = 0; i < c.points.size(); ++i) {
            const std::size_t a = i > std::size_t(half) ? i - std::size_t(half) : 0;
            const std::size_t b = std::min(c.points.size() - 1, i + std::size_t(half));
            double s = 0;
            for (std::size_t j = a; j <= b; ++j) s += raw[j];
            c.points[i].norm = s / double(b - a + 1);
        }
    }
    // Slope via central difference over ~1 s.
    const int lag = std::max(1, int(std::round(0.5 / std::max(1e-6, hop))));
    for (std::size_t i = 0; i < c.points.size(); ++i) {
        const std::size_t a = i > std::size_t(lag) ? i - std::size_t(lag) : 0;
        const std::size_t b = std::min(c.points.size() - 1, i + std::size_t(lag));
        const double dt = c.points[b].timeSec - c.points[a].timeSec;
        c.points[i].slopePerSec = dt > 0 ? (c.points[b].norm - c.points[a].norm) / dt : 0.0;
    }
    c.durationSec = c.points.back().timeSec;
}

EnergyCurve extractEnergyCurve(std::span<const float> mono, int sampleRate, EnergyOptions opt) {
    EnergyCurve c;
    if (sampleRate <= 0 || mono.empty()) return c;
    // Reuse the onset envelope at a hop matching the requested rate so band
    // ratios / flux come from the same FFT pass as beat analysis.
    const int hop = std::max(128, int(std::round(opt.hopSec * sampleRate)));
    OnsetOptions oo;
    oo.fftSize = 2048;
    oo.hopSize = hop;
    auto frames = extractOnsetEnvelope(mono, sampleRate, oo);
    c = energyCurveFromFrames(frames, opt);
    c.durationSec = double(mono.size()) / sampleRate;
    return c;
}

EnergyCurve energyCurveFromFrames(const std::vector<OnsetFrame>& frames, EnergyOptions opt) {
    EnergyCurve c;
    if (frames.empty()) return c;
    // Onset density: flux peaks in a +-0.5 s window.
    std::vector<double> flux;
    for (auto& f : frames) flux.push_back(f.flux + 0.7 * f.lowFlux);
    const double med = median(flux);
    const double p90 = percentile(flux, 90.0);
    const double thresh = med + 0.4 * (p90 - med);
    std::vector<double> peakTimes;
    for (std::size_t i = 1; i + 1 < frames.size(); ++i)
        if (flux[i] > thresh && flux[i] >= flux[i - 1] && flux[i] >= flux[i + 1])
            peakTimes.push_back(frames[i].timeSec);
    for (auto& f : frames) {
        EnergyPoint p;
        p.timeSec = f.timeSec;
        p.rmsDb = f.rmsDb;
        p.lowRatio = f.bassRatio;
        // Mid/high split is approximated from centroid when only frames are
        // available (exact band split needs the spectrum; bass is exact).
        const double hi = clamp01((f.centroidHz - 1500.0) / 6000.0) * (1.0 - f.bassRatio);
        p.highRatio = hi;
        p.midRatio = std::max(0.0, 1.0 - p.lowRatio - p.highRatio);
        int cnt = 0;
        for (double t : peakTimes) if (std::abs(t - f.timeSec) <= 0.5) ++cnt;
        p.onsetDensity = double(cnt);  // peaks per 1 s window
        c.points.push_back(p);
    }
    finalize(c, opt);
    return c;
}

static double interp(const EnergyCurve& c, double t, double EnergyPoint::*field) {
    if (c.points.empty()) return 0.0;
    if (t <= c.points.front().timeSec) return c.points.front().*field;
    if (t >= c.points.back().timeSec) return c.points.back().*field;
    const auto it = std::upper_bound(c.points.begin(), c.points.end(), t,
                        [](double v, const EnergyPoint& p) { return v < p.timeSec; });
    const std::size_t i = std::size_t(it - c.points.begin()) - 1;
    const double a = c.points[i].timeSec, b = c.points[i + 1].timeSec;
    const double u = b > a ? (t - a) / (b - a) : 0.0;
    return c.points[i].*field + u * (c.points[i + 1].*field - c.points[i].*field);
}
double EnergyCurve::normAt(double t) const { return interp(*this, t, &EnergyPoint::norm); }
double EnergyCurve::rmsDbAt(double t) const { return interp(*this, t, &EnergyPoint::rmsDb); }
double EnergyCurve::slopeAt(double t) const { return interp(*this, t, &EnergyPoint::slopePerSec); }
double EnergyCurve::meanNorm(double a, double b) const {
    if (points.empty() || b <= a) return normAt(a);
    double s = 0;
    int n = 0;
    for (auto& p : points) if (p.timeSec >= a && p.timeSec <= b) { s += p.norm; ++n; }
    return n ? s / n : normAt(0.5 * (a + b));
}
double EnergyCurve::maxNorm(double a, double b) const {
    double m = 0;
    for (auto& p : points) if (p.timeSec >= a && p.timeSec <= b) m = std::max(m, p.norm);
    return m;
}
std::vector<double> EnergyCurve::resampleNorm(double rateHz) const {
    std::vector<double> out;
    if (points.empty() || rateHz <= 0) return out;
    const double dur = points.back().timeSec;
    const int n = std::max(1, int(std::floor(dur * rateHz)) + 1);
    out.reserve(std::size_t(n));
    for (int i = 0; i < n; ++i) out.push_back(normAt(i / rateHz));
    return out;
}
std::vector<double> EnergyCurve::aggregate(
    const std::vector<std::pair<double, double>>& spans) const {
    std::vector<double> out;
    for (auto& sp : spans) out.push_back(meanNorm(sp.first, sp.second));
    return out;
}
std::vector<double> EnergyCurve::perBeat(const BeatGrid& grid) const {
    std::vector<std::pair<double, double>> spans;
    for (std::size_t i = 0; i < grid.beats.size(); ++i) {
        const double a = grid.beats[i].timeSec;
        const double b = i + 1 < grid.beats.size() ? grid.beats[i + 1].timeSec
                                                   : a + grid.periodSec();
        spans.push_back({a, b});
    }
    return aggregate(spans);
}

const char* toString(EnergyEventKind k) {
    switch (k) {
        case EnergyEventKind::Build: return "build";
        case EnergyEventKind::Drop: return "drop";
        case EnergyEventKind::Breakdown: return "breakdown";
        case EnergyEventKind::Peak: return "peak";
        case EnergyEventKind::Valley: return "valley";
        case EnergyEventKind::Plateau: return "plateau";
    }
    return "unknown";
}

std::vector<EnergyEvent> detectEnergyEvents(const EnergyCurve& c) {
    std::vector<EnergyEvent> events;
    if (c.points.size() < 20) return events;
    const double hop = c.points[1].timeSec - c.points[0].timeSec;
    const int win1s = std::max(1, int(std::round(1.0 / hop)));
    // Sharp transitions (drop / breakdown) over ~1 s.
    for (std::size_t i = std::size_t(win1s); i < c.points.size(); ++i) {
        const double delta = c.points[i].norm - c.points[i - std::size_t(win1s)].norm;
        const double t = c.points[i].timeSec;
        bool nearExisting = false;
        for (auto& e : events)
            if (std::abs(e.endSec - t) < 2.0 &&
                (e.kind == EnergyEventKind::Drop || e.kind == EnergyEventKind::Breakdown))
                nearExisting = true;
        if (nearExisting) continue;
        if (delta > 0.35 && c.points[i].norm > 0.65) {
            events.push_back({EnergyEventKind::Drop, c.points[i - std::size_t(win1s)].timeSec, t,
                              c.points[i - std::size_t(win1s)].norm, c.points[i].norm,
                              clamp01(delta), "norm rose " + fmt(delta, 2) + " within 1s to " +
                                                  fmt(c.points[i].norm, 2)});
        } else if (delta < -0.35 && c.points[i - std::size_t(win1s)].norm > 0.6) {
            events.push_back({EnergyEventKind::Breakdown,
                              c.points[i - std::size_t(win1s)].timeSec, t,
                              c.points[i - std::size_t(win1s)].norm, c.points[i].norm,
                              clamp01(-delta), "norm fell " + fmt(-delta, 2) + " within 1s"});
        }
    }
    // Builds: sustained positive slope >= 3 s ending higher than it started.
    const int win3s = std::max(1, int(std::round(3.0 / hop)));
    std::size_t i = 0;
    while (i + std::size_t(win3s) < c.points.size()) {
        const double rise = c.points[i + std::size_t(win3s)].norm - c.points[i].norm;
        if (rise > 0.30 && c.points[i].slopePerSec > 0.03) {
            std::size_t j = i + std::size_t(win3s);
            while (j + 1 < c.points.size() && c.points[j].slopePerSec > 0.0) ++j;
            events.push_back({EnergyEventKind::Build, c.points[i].timeSec, c.points[j].timeSec,
                              c.points[i].norm, c.points[j].norm, clamp01(rise + 0.3),
                              "sustained rise " + fmt(rise, 2) + " over >=3s"});
            i = j + 1;
        } else ++i;
    }
    // Peak / valley extrema on a 4 s scale.
    const int win4s = std::max(1, int(std::round(4.0 / hop)));
    for (std::size_t k = std::size_t(win4s); k + std::size_t(win4s) < c.points.size(); ++k) {
        bool isMax = true, isMin = true;
        for (int d = -win4s; d <= win4s; ++d) {
            const double v = c.points[std::size_t(int(k) + d)].norm;
            if (v > c.points[k].norm) isMax = false;
            if (v < c.points[k].norm) isMin = false;
        }
        if (isMax && c.points[k].norm > 0.75)
            events.push_back({EnergyEventKind::Peak, c.points[k].timeSec, c.points[k].timeSec,
                              c.points[k].norm, c.points[k].norm, 0.8, "4s-scale maximum"});
        if (isMin && c.points[k].norm < 0.25)
            events.push_back({EnergyEventKind::Valley, c.points[k].timeSec, c.points[k].timeSec,
                              c.points[k].norm, c.points[k].norm, 0.8, "4s-scale minimum"});
    }
    std::sort(events.begin(), events.end(),
              [](const EnergyEvent& a, const EnergyEvent& b) { return a.startSec < b.startSec; });
    // De-duplicate extrema closer than 4 s (keep first).
    std::vector<EnergyEvent> dedup;
    for (auto& e : events) {
        bool dup = false;
        for (auto& d : dedup)
            if (d.kind == e.kind && std::abs(d.startSec - e.startSec) < 4.0) dup = true;
        if (!dup) dedup.push_back(e);
    }
    return dedup;
}

EnergyLevel levelAt(const EnergyCurve& c, double t) {
    if (c.points.empty() || c.rmsDbAt(t) < -55.0) return EnergyLevel::Silent;
    const double n = c.normAt(t);
    if (n < 0.25) return EnergyLevel::Low;
    if (n < 0.55) return EnergyLevel::Medium;
    if (n < 0.85) return EnergyLevel::High;
    return EnergyLevel::Peak;
}

CurveComparison compareEnergyCurves(const EnergyCurve& a, const EnergyCurve& b, double rateHz) {
    CurveComparison cmp;
    auto va = a.resampleNorm(rateHz);
    auto vb = b.resampleNorm(rateHz);
    const std::size_t n = std::min(va.size(), vb.size());
    if (n < 2) return cmp;
    va.resize(n); vb.resize(n);
    const double ma = mean(va), mb = mean(vb);
    double num = 0, da = 0, db = 0, absSum = 0;
    for (std::size_t i = 0; i < n; ++i) {
        num += (va[i] - ma) * (vb[i] - mb);
        da += (va[i] - ma) * (va[i] - ma);
        db += (vb[i] - mb) * (vb[i] - mb);
        absSum += std::abs(va[i] - vb[i]);
    }
    cmp.correlation = (da > 0 && db > 0) ? num / std::sqrt(da * db) : 0.0;
    cmp.meanAbsDiff = absSum / double(n);
    cmp.energyRatio = mb > 1e-9 ? ma / mb : 0.0;
    return cmp;
}

std::string energyCurveToCsv(const EnergyCurve& c) {
    std::string o = "timeSec,rmsDb,norm,lowRatio,midRatio,highRatio,onsetDensity,slopePerSec\n";
    for (auto& p : c.points)
        o += fmt(p.timeSec, 3) + "," + fmt(p.rmsDb, 2) + "," + fmt(p.norm, 4) + "," +
             fmt(p.lowRatio, 4) + "," + fmt(p.midRatio, 4) + "," + fmt(p.highRatio, 4) + "," +
             fmt(p.onsetDensity, 2) + "," + fmt(p.slopePerSec, 4) + "\n";
    return o;
}
bool energyCurveFromCsv(const std::string& csv, EnergyCurve& out, std::string* error) {
    out = EnergyCurve{};
    std::istringstream in(csv);
    std::string line;
    bool first = true;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        if (first && line.rfind("timeSec", 0) == 0) { first = false; continue; }
        first = false;
        std::vector<std::string> tok;
        std::stringstream ss(line);
        std::string cell;
        while (std::getline(ss, cell, ',')) tok.push_back(cell);
        if (tok.size() < 3) { if (error) *error = "short CSV line: " + line; return false; }
        try {
            EnergyPoint p;
            p.timeSec = std::stod(tok[0]);
            p.rmsDb = std::stod(tok[1]);
            p.norm = std::stod(tok[2]);
            if (tok.size() > 3) p.lowRatio = std::stod(tok[3]);
            if (tok.size() > 4) p.midRatio = std::stod(tok[4]);
            if (tok.size() > 5) p.highRatio = std::stod(tok[5]);
            if (tok.size() > 6) p.onsetDensity = std::stod(tok[6]);
            if (tok.size() > 7) p.slopePerSec = std::stod(tok[7]);
            out.points.push_back(p);
        } catch (...) {
            if (error) *error = "bad CSV line: " + line;
            return false;
        }
    }
    if (!out.points.empty()) out.durationSec = out.points.back().timeSec;
    return true;
}
std::string energyCurveToJson(const EnergyCurve& c, double rateHz) {
    auto v = c.resampleNorm(rateHz);
    std::string o = "{\"rateHz\":" + fmt(rateHz, 2) + ",\"floorDb\":" + fmt(c.floorDb, 2) +
                    ",\"ceilDb\":" + fmt(c.ceilDb, 2) + ",\"norm\":[";
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (i) o += ",";
        o += fmt(v[i], 3);
    }
    return o + "]}";
}
std::string explainEnergyCurve(const EnergyCurve& c) {
    if (c.points.empty()) return "Empty energy curve.";
    double mn = 1, mx = 0;
    for (auto& p : c.points) { mn = std::min(mn, p.norm); mx = std::max(mx, p.norm); }
    auto events = detectEnergyEvents(c);
    std::string o = "Energy curve " + fmt(c.durationSec, 1) + "s, norm range " + fmt(mn, 2) +
                    "-" + fmt(mx, 2) + " (floor " + fmt(c.floorDb, 1) + " dB, ceil " +
                    fmt(c.ceilDb, 1) + " dB), " + std::to_string(events.size()) + " events";
    for (auto& e : events)
        o += "; " + std::string(toString(e.kind)) + " at " + fmt(e.startSec, 1) + "s";
    return o + ".";
}

}  // namespace lumen::audio3
