#include "lumen/audio6/room.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>
#include <sstream>

namespace lumen::audio6 {
namespace {
constexpr double kPi = 3.14159265358979323846;

struct DecayInfo {
    std::size_t directIdx = 0;
    std::vector<double> curveDb; // per sample, from direct onwards
    bool valid = false;
};
DecayInfo decayOf(std::span<const float> ir) {
    DecayInfo d;
    if (ir.size() < 64) return d;
    double peak = 0;
    for (std::size_t i = 0; i < ir.size(); ++i)
        if (std::abs(double(ir[i])) > peak) { peak = std::abs(double(ir[i])); d.directIdx = i; }
    if (peak <= 1e-9) return d;
    const std::size_t n = ir.size() - d.directIdx;
    std::vector<double> suffix(n + 1, 0.0);
    for (std::size_t i = n; i-- > 0;) {
        const double v = ir[d.directIdx + i];
        suffix[i] = suffix[i + 1] + v * v;
    }
    if (suffix[0] <= 0) return d;
    d.curveDb.resize(n);
    for (std::size_t i = 0; i < n; ++i)
        d.curveDb[i] = 10.0 * std::log10(std::max(suffix[i], 1e-15) / suffix[0]);
    d.valid = true;
    return d;
}
// Least-squares slope (dB/sec) of the decay curve between two levels.
bool slopeBetween(const std::vector<double>& curve, int sr, double hiDb, double loDb,
                  double& slopeDbPerSec) {
    std::vector<std::pair<double, double>> pts;
    for (std::size_t i = 0; i < curve.size(); ++i)
        if (curve[i] <= hiDb && curve[i] >= loDb)
            pts.emplace_back(double(i) / sr, curve[i]);
    if (pts.size() < 16) return false;
    double mx = 0, my = 0;
    for (auto& p : pts) { mx += p.first; my += p.second; }
    mx /= double(pts.size()); my /= double(pts.size());
    double num = 0, den = 0;
    for (auto& p : pts) { num += (p.first - mx) * (p.second - my); den += (p.first - mx) * (p.first - mx); }
    if (den <= 0) return false;
    slopeDbPerSec = num / den;
    return slopeDbPerSec < -1.0;
}
double goertzelAmp(std::span<const double> x, double freq, int sr) { // pre-windowed
    const double w = 2 * kPi * freq / sr, coeff = 2 * std::cos(w);
    double s1 = 0, s2 = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double s = x[i] + coeff * s1 - s2;
        s2 = s1; s1 = s;
    }
    return std::sqrt(std::max(0.0, s1 * s1 + s2 * s2 - coeff * s1 * s2));
}
} // namespace

std::vector<double> schroederCurveDb(std::span<const float> ir, int sr, int maxPoints) {
    if (sr <= 0 || maxPoints <= 0) return {};
    const auto d = decayOf(ir);
    if (!d.valid) return {};
    if (int(d.curveDb.size()) <= maxPoints) return d.curveDb;
    std::vector<double> out;
    out.reserve(std::size_t(maxPoints));
    for (int i = 0; i < maxPoints; ++i) {
        const std::size_t idx = std::size_t(double(i) / (maxPoints - 1) * double(d.curveDb.size() - 1));
        out.push_back(d.curveDb[idx]);
    }
    return out;
}

RoomAnalysis analyzeImpulseResponse(std::span<const float> ir, int sr, double speedOfSound) {
    RoomAnalysis r;
    if (sr <= 0) return r;
    const auto d = decayOf(ir);
    if (!d.valid) return r;
    r.valid = true;
    r.directTimeSec = double(d.directIdx) / sr;
    r.peakLevel = std::abs(double(ir[d.directIdx]));
    r.decayRangeDb = -d.curveDb.back();

    double slope = 0;
    if (slopeBetween(d.curveDb, sr, -5, -35, slope)) r.rt60Sec = -60.0 / slope;
    else if (slopeBetween(d.curveDb, sr, -5, -25, slope)) r.rt60Sec = -60.0 / slope;
    else if (slopeBetween(d.curveDb, sr, 0, -10, slope)) r.rt60Sec = -60.0 / slope;
    if (slopeBetween(d.curveDb, sr, 0, -10, slope)) r.edtSec = -60.0 / slope;

    // Clarity / definition / centre time from the direct sound onwards.
    double eEarly50 = 0, eLate50 = 0, eEarly80 = 0, eLate80 = 0, weighted = 0, total = 0;
    for (std::size_t i = d.directIdx; i < ir.size(); ++i) {
        const double t = double(i - d.directIdx) / sr;
        const double e = double(ir[i]) * ir[i];
        total += e; weighted += t * e;
        (t <= 0.050 ? eEarly50 : eLate50) += e;
        (t <= 0.080 ? eEarly80 : eLate80) += e;
    }
    if (total > 0) {
        r.c50Db = 10 * std::log10((eEarly50 + 1e-15) / (eLate50 + 1e-15));
        r.c80Db = 10 * std::log10((eEarly80 + 1e-15) / (eLate80 + 1e-15));
        r.d50 = eEarly50 / total;
        r.centreTimeMs = 1000.0 * weighted / total;
    }

    // Early reflections: local peaks in a 1 ms envelope after 3 ms, > -40 dB.
    const std::size_t win = std::max<std::size_t>(1, std::size_t(sr / 1000));
    std::vector<double> env;
    for (std::size_t i = d.directIdx; i < ir.size(); i += win) {
        double m = 0;
        for (std::size_t j = i; j < std::min(ir.size(), i + win); ++j)
            m = std::max(m, std::abs(double(ir[j])));
        env.push_back(m);
    }
    for (std::size_t i = 3; i + 1 < env.size() && i < std::size_t(sr * 0.25 / win); ++i) {
        if (env[i] > env[i - 1] && env[i] >= env[i + 1] && env[i] > r.peakLevel * 0.01) {
            EarlyReflection er;
            er.timeSec = double(i * win) / sr;
            er.levelDb = 20 * std::log10(env[i] / r.peakLevel);
            er.distanceM = er.timeSec * speedOfSound;
            r.reflections.push_back(er);
        }
    }
    std::sort(r.reflections.begin(), r.reflections.end(),
              [](const EarlyReflection& a, const EarlyReflection& b) { return a.levelDb > b.levelDb; });
    if (r.reflections.size() > 12) r.reflections.resize(12);

    // Modal peaks: log-spaced Goertzel scan 20..300 Hz over the whole IR.
    std::vector<double> windowedIr(ir.size());
    for (std::size_t i = 0; i < ir.size(); ++i)
        windowedIr[i] = double(ir[i]) *
            (0.5 - 0.5 * std::cos(2 * kPi * double(i) / double(ir.size())));
    constexpr int kBins = 96;
    std::vector<double> freqs(kBins), amps(kBins);
    double maxAmp = 0;
    for (int i = 0; i < kBins; ++i) {
        freqs[std::size_t(i)] = 20.0 * std::pow(15.0, double(i) / (kBins - 1));
        amps[std::size_t(i)] = goertzelAmp(windowedIr, freqs[std::size_t(i)], sr);
        maxAmp = std::max(maxAmp, amps[std::size_t(i)]);
    }
    if (maxAmp > 0) {
        for (int i = 1; i + 1 < kBins; ++i) {
            const std::size_t u = std::size_t(i);
            if (amps[u] <= amps[u - 1] || amps[u] < amps[u + 1]) continue;
            const double neighbour = std::sqrt(amps[u - 2 < amps.size() && i >= 2 ? u - 2 : u - 1] *
                                               amps[std::min<std::size_t>(u + 2, amps.size() - 1)]);
            ModalPeak mp;
            mp.freqHz = freqs[u];
            mp.levelDb = 20 * std::log10(amps[u] / maxAmp);
            mp.prominenceDb = 20 * std::log10(amps[u] / std::max(neighbour, 1e-12));
            if (mp.prominenceDb >= 3.0 && mp.levelDb >= -30.0) r.modes.push_back(mp);
        }
        std::sort(r.modes.begin(), r.modes.end(),
                  [](const ModalPeak& a, const ModalPeak& b) { return a.prominenceDb > b.prominenceDb; });
        if (r.modes.size() > 8) r.modes.resize(8);
    }

    if (r.rt60Sec <= 0) r.verdict = "unknown (decay too short to measure)";
    else if (r.rt60Sec < 0.4) r.verdict = "dead";
    else if (r.rt60Sec < 0.9) r.verdict = "controlled";
    else if (r.rt60Sec < 1.8) r.verdict = "live";
    else r.verdict = "very live";
    return r;
}

std::vector<EqSuggestion> suggestRoomEq(const RoomAnalysis& room, double maxCutDb) {
    std::vector<EqSuggestion> out;
    if (!room.valid) return out;
    for (const auto& m : room.modes) {
        EqSuggestion s;
        s.freqHz = m.freqHz;
        s.gainDb = -std::min(std::max(0.0, maxCutDb), 0.6 * m.prominenceDb);
        s.q = std::clamp(4.0 + m.prominenceDb, 4.0, 16.0);
        char buf[128];
        std::snprintf(buf, sizeof buf, "modal peak %.0f Hz, prominence %.1f dB (preview cut only)",
                      m.freqHz, m.prominenceDb);
        s.reason = buf;
        if (s.gainDb <= -1.0) out.push_back(s);
    }
    return out;
}

double feedbackRisk01(const RoomAnalysis& room) {
    if (!room.valid) return 0;
    double risk = 0;
    if (!room.modes.empty())
        risk += std::clamp((room.modes[0].prominenceDb - 3.0) / 15.0, 0.0, 0.6);
    risk += std::clamp((room.rt60Sec - 0.8) / 3.0, 0.0, 0.4);
    return std::clamp(risk, 0.0, 1.0);
}

std::string explainRoom(const RoomAnalysis& room) {
    if (!room.valid) return "No usable impulse response (silent or too short).";
    char buf[384];
    std::snprintf(buf, sizeof buf,
                  "Room is %s: RT60 %.2f s, EDT %.2f s, C50 %.1f dB, C80 %.1f dB, "
                  "D50 %.2f, Ts %.0f ms, %zu early reflections, %zu modal peaks, "
                  "feedback risk %.2f.",
                  room.verdict.c_str(), room.rt60Sec, room.edtSec, room.c50Db, room.c80Db,
                  room.d50, room.centreTimeMs, room.reflections.size(), room.modes.size(),
                  feedbackRisk01(room));
    return buf;
}

std::string roomToJson(const RoomAnalysis& room) {
    std::ostringstream os;
    char buf[512];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":%s,\"rt60\":%.3f,\"edt\":%.3f,\"c50\":%.2f,\"c80\":%.2f,"
                  "\"d50\":%.3f,\"ts_ms\":%.1f,\"verdict\":\"%s\",\"modes\":[",
                  room.valid ? "true" : "false", room.rt60Sec, room.edtSec, room.c50Db,
                  room.c80Db, room.d50, room.centreTimeMs, room.verdict.c_str());
    os << buf;
    for (std::size_t i = 0; i < room.modes.size(); ++i) {
        std::snprintf(buf, sizeof buf, "%s{\"freq\":%.1f,\"prominence_db\":%.1f}",
                      i ? "," : "", room.modes[i].freqHz, room.modes[i].prominenceDb);
        os << buf;
    }
    os << "]}";
    return os.str();
}

} // namespace lumen::audio6
