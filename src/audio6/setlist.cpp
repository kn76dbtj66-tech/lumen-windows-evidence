#include "lumen/audio6/setlist.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>
#include <sstream>

namespace lumen::audio6 {
namespace {
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
// Camelot numbers by pitch class (0=C).
constexpr int kMajorNum[12] = {8, 3, 10, 5, 12, 7, 2, 9, 4, 11, 6, 1};
constexpr int kMinorNum[12] = {5, 12, 7, 2, 9, 4, 11, 6, 1, 8, 3, 10};
int camelotNum(int root, bool minor) {
    if (root < 0 || root > 11) return -1;
    return minor ? kMinorNum[root] : kMajorNum[root];
}
double goertzelAmp(std::span<const double> x, double freq, int sr) { // pre-windowed
    const double w = 2 * 3.141592653589793 * freq / sr, coeff = 2 * std::cos(w);
    double s1 = 0, s2 = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double s = x[i] + coeff * s1 - s2;
        s2 = s1; s1 = s;
    }
    return std::sqrt(std::max(0.0, s1 * s1 + s2 * s2 - coeff * s1 * s2));
}
} // namespace

std::string camelotCode(int keyRoot, bool minor) {
    const int n = camelotNum(keyRoot, minor);
    if (n < 0) return "";
    return std::to_string(n) + (minor ? "A" : "B");
}

int camelotDistance(int rootA, bool minorA, int rootB, bool minorB) {
    const int a = camelotNum(rootA, minorA), b = camelotNum(rootB, minorB);
    if (a < 0 || b < 0) return 7;
    if (a == b) return 0; // same key or relative major/minor
    const int d = std::abs(a - b);
    return std::min(d, 12 - d) + (minorA != minorB ? 1 : 0);
}

MoodScores classifyMood(const TrackFeatures6& t) {
    MoodScores m;
    const double tempo = clamp01((t.bpm - 70.0) / 80.0);       // 70..150 BPM
    const double e = clamp01(t.energy01), br = clamp01(t.brightness01);
    const double ro = clamp01(t.roughness01), vo = clamp01(t.vocal01), ba = clamp01(t.bass01);
    m.driving = clamp01(0.45 * tempo + 0.35 * e + 0.20 * ba - 0.15 * vo);
    m.euphoric = clamp01(0.35 * e + 0.30 * br + 0.20 * vo + (t.keyMinor ? 0.0 : 0.15) - 0.2 * ro);
    m.dark = clamp01(0.35 * (t.keyMinor ? 1.0 : 0.2) + 0.30 * (1 - br) + 0.20 * ro + 0.15 * ba);
    m.chill = clamp01(0.40 * (1 - tempo) + 0.35 * (1 - e) + 0.25 * (1 - ro));
    m.funky = clamp01(0.35 * ba + 0.25 * vo + 0.20 * br + 0.20 * (1 - std::abs(tempo - 0.45) * 2));
    m.tense = clamp01(0.40 * ro + 0.30 * e + 0.30 * (t.keyMinor ? 1.0 : 0.3) - 0.15 * br);
    const std::pair<const char*, double> all[] = {
        {"driving", m.driving}, {"euphoric", m.euphoric}, {"dark", m.dark},
        {"chill", m.chill}, {"funky", m.funky}, {"tense", m.tense}};
    auto best = std::max_element(std::begin(all), std::end(all),
                                 [](const auto& a, const auto& b) { return a.second < b.second; });
    m.dominant = best->first;
    double second = 0;
    for (const auto& p : all) if (p.first != m.dominant) second = std::max(second, p.second);
    m.confidence01 = clamp01(0.5 + (best->second - second));
    return m;
}

std::string explainMood(const TrackFeatures6& t, const MoodScores& m) {
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "%s (%s, %.0f BPM): dominant mood %s (%.2f), driving %.2f, euphoric %.2f, "
                  "dark %.2f, chill %.2f — heuristic from energy/brightness/bass/vocal proxies.",
                  t.title.empty() ? t.id.c_str() : t.title.c_str(),
                  camelotCode(t.keyRoot, t.keyMinor).c_str(), t.bpm, m.dominant.c_str(),
                  m.confidence01, m.driving, m.euphoric, m.dark, m.chill);
    return buf;
}

std::vector<double> timbreEmbedding(const TrackFeatures6& t) {
    std::vector<double> v = {clamp01(t.energy01), clamp01(t.brightness01),
                             clamp01(t.roughness01), clamp01(t.vocal01),
                             clamp01(t.bass01), clamp01((t.bpm - 60.0) / 120.0),
                             t.keyMinor ? 1.0 : 0.0};
    double norm = 0; for (double x : v) norm += x * x;
    norm = std::sqrt(norm);
    if (norm > 0) for (double& x : v) x /= norm;
    return v;
}

double cosineSimilarity(std::span<const double> a, std::span<const double> b) {
    const std::size_t n = std::min(a.size(), b.size());
    double dot = 0, na = 0, nb = 0;
    for (std::size_t i = 0; i < n; ++i) { dot += a[i] * b[i]; na += a[i] * a[i]; nb += b[i] * b[i]; }
    if (na <= 0 || nb <= 0) return 0;
    return std::clamp(dot / std::sqrt(na * nb), -1.0, 1.0);
}

std::vector<Neighbour> nearestTracks(const std::vector<TrackFeatures6>& tracks,
                                     std::size_t queryIndex, std::size_t k) {
    std::vector<Neighbour> out;
    if (queryIndex >= tracks.size()) return out;
    const auto q = timbreEmbedding(tracks[queryIndex]);
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        if (i == queryIndex) continue;
        out.push_back({i, cosineSimilarity(q, timbreEmbedding(tracks[i]))});
    }
    std::sort(out.begin(), out.end(),
              [](const Neighbour& a, const Neighbour& b) { return a.similarity > b.similarity; });
    if (out.size() > k) out.resize(k);
    return out;
}

TransitionScore transitionScore(const TrackFeatures6& from, const TrackFeatures6& to) {
    TransitionScore ts;
    double bpmPen = 1.0;
    if (from.bpm > 0 && to.bpm > 0) {
        double ratio = std::log2(to.bpm / from.bpm);
        const double folded = ratio - std::round(ratio); // half/double-time aware
        ts.halfDoubleTime = std::abs(std::round(ratio)) >= 1 && std::abs(folded) < 0.06;
        bpmPen = clamp01(std::abs(folded) / 0.17);       // ~12% jump => full penalty
    }
    const int kd = camelotDistance(from.keyRoot, from.keyMinor, to.keyRoot, to.keyMinor);
    const double keyPen = clamp01(kd / 6.0);
    const double energyPen = clamp01(std::abs(to.energy01 - from.energy01) / 0.6);
    ts.bpmPenalty = bpmPen; ts.keyPenalty = keyPen; ts.energyPenalty = energyPen;
    ts.score01 = clamp01(1.0 - (0.45 * bpmPen + 0.35 * keyPen + 0.20 * energyPen));
    char buf[256];
    std::snprintf(buf, sizeof buf, "%s->%s %.0f->%.0f BPM%s, key distance %d, energy %+.2f: score %.2f",
                  camelotCode(from.keyRoot, from.keyMinor).c_str(),
                  camelotCode(to.keyRoot, to.keyMinor).c_str(), from.bpm, to.bpm,
                  ts.halfDoubleTime ? " (half/double-time)" : "", kd,
                  to.energy01 - from.energy01, ts.score01);
    ts.explain = buf;
    return ts;
}

const char* toString(EnergyArc a) {
    switch (a) {
        case EnergyArc::Flat: return "flat";
        case EnergyArc::Build: return "build";
        case EnergyArc::PeakMiddle: return "peak-middle";
        case EnergyArc::BuildThenCooldown: return "build-then-cooldown";
    }
    return "?";
}

double arcTargetEnergy(EnergyArc arc, double position01) {
    const double p = clamp01(position01);
    switch (arc) {
        case EnergyArc::Flat: return 0.6;
        case EnergyArc::Build: return 0.3 + 0.65 * p;
        case EnergyArc::PeakMiddle: return 0.35 + 0.6 * std::sin(3.141592653589793 * p);
        case EnergyArc::BuildThenCooldown:
            return p < 0.7 ? 0.3 + 0.65 * (p / 0.7) : 0.95 - 0.45 * ((p - 0.7) / 0.3);
    }
    return 0.6;
}

namespace {
double planObjective(const std::vector<TrackFeatures6>& tracks,
                     const std::vector<std::size_t>& order, EnergyArc arc) {
    if (order.empty()) return 0;
    double total = 0;
    for (std::size_t i = 0; i < order.size(); ++i) {
        const double pos = order.size() > 1 ? double(i) / double(order.size() - 1) : 0.5;
        total += 0.5 * (1.0 - std::abs(tracks[order[i]].energy01 - arcTargetEnergy(arc, pos)));
        if (i) total += transitionScore(tracks[order[i - 1]], tracks[order[i]]).score01;
    }
    return total;
}
} // namespace

SetlistPlan sequenceSetlist(const std::vector<TrackFeatures6>& tracks, SetlistOptions opt) {
    SetlistPlan plan;
    const std::size_t n = tracks.size();
    if (n == 0) { plan.explain = "No tracks."; return plan; }
    std::vector<char> used(n, 0);
    std::size_t start = 0;
    if (opt.startIndex >= 0 && std::size_t(opt.startIndex) < n) start = std::size_t(opt.startIndex);
    else {
        double bestErr = 1e9;
        for (std::size_t i = 0; i < n; ++i) {
            const double err = std::abs(tracks[i].energy01 - arcTargetEnergy(opt.arc, 0.0));
            if (err < bestErr) { bestErr = err; start = i; }
        }
    }
    plan.order.push_back(start); used[start] = 1;
    while (plan.order.size() < n) {
        const std::size_t cur = plan.order.back();
        const double pos = double(plan.order.size()) / double(std::max<std::size_t>(1, n - 1));
        std::size_t best = n; double bestScore = -1e9;
        for (std::size_t i = 0; i < n; ++i) {
            if (used[i]) continue;
            double s = transitionScore(tracks[cur], tracks[i]).score01;
            s += 0.5 * (1.0 - std::abs(tracks[i].energy01 - arcTargetEnergy(opt.arc, pos)));
            if (tracks[cur].bpm > 0 &&
                std::abs(tracks[i].bpm / tracks[cur].bpm - 1.0) > opt.maxBpmJumpRatio &&
                std::abs(tracks[i].bpm / (2 * tracks[cur].bpm) - 1.0) > opt.maxBpmJumpRatio &&
                std::abs(2 * tracks[i].bpm / tracks[cur].bpm - 1.0) > opt.maxBpmJumpRatio)
                s -= 0.25;
            if (s > bestScore) { bestScore = s; best = i; }
        }
        plan.order.push_back(best); used[best] = 1;
    }
    if (opt.twoOpt && n >= 4) {
        double bestObj = planObjective(tracks, plan.order, opt.arc);
        bool improved = true; int guard = 0;
        while (improved && guard++ < 20) {
            improved = false;
            for (std::size_t i = 1; i + 1 < n && !improved; ++i)
                for (std::size_t j = i + 1; j < n; ++j) {
                    auto cand = plan.order;
                    std::reverse(cand.begin() + std::ptrdiff_t(i), cand.begin() + std::ptrdiff_t(j + 1));
                    const double obj = planObjective(tracks, cand, opt.arc);
                    if (obj > bestObj + 1e-9) {
                        plan.order = std::move(cand); bestObj = obj; improved = true; break;
                    }
                }
        }
    }
    double transSum = 0;
    for (std::size_t i = 1; i < n; ++i) {
        auto ts = transitionScore(tracks[plan.order[i - 1]], tracks[plan.order[i]]);
        transSum += ts.score01;
        plan.transitions.push_back(std::move(ts));
    }
    for (std::size_t i : plan.order) plan.totalDurationSec += tracks[i].durationSec;
    plan.totalScore01 = n > 1 ? clamp01(planObjective(tracks, plan.order, opt.arc) /
                                        (double(n - 1) + 0.5 * double(n)))
                              : 1.0;
    char buf[256];
    std::snprintf(buf, sizeof buf, "%zu tracks, arc %s, mean transition %.2f, total %.1f min.",
                  n, toString(opt.arc), n > 1 ? transSum / double(n - 1) : 1.0,
                  plan.totalDurationSec / 60.0);
    plan.explain = buf;
    return plan;
}

std::string setlistToJson(const std::vector<TrackFeatures6>& tracks, const SetlistPlan& plan) {
    std::ostringstream os;
    os << "{\"order\":[";
    for (std::size_t i = 0; i < plan.order.size(); ++i) {
        if (i) os << ",";
        os << "\"" << tracks[plan.order[i]].id << "\"";
    }
    char buf[128];
    std::snprintf(buf, sizeof buf, "],\"score\":%.3f,\"duration_sec\":%.1f}",
                  plan.totalScore01, plan.totalDurationSec);
    os << buf;
    return os.str();
}

TrackFeatures6 timbreFromPcm(std::span<const float> mono, int sr, const std::string& id) {
    TrackFeatures6 t;
    t.id = id;
    if (mono.empty() || sr <= 0) return t;
    double rms = 0;
    for (float v : mono) rms += double(v) * v;
    rms = std::sqrt(rms / double(mono.size()));
    t.energy01 = clamp01(rms * 2.5);
    // Log-band energies over up to 4 s from the middle of the buffer.
    const std::size_t len = std::min(mono.size(), std::size_t(4 * sr));
    const std::size_t off = (mono.size() - len) / 2;
    const auto segRaw = mono.subspan(off, len);
    std::vector<double> seg(len);
    for (std::size_t i = 0; i < len; ++i)
        seg[i] = double(segRaw[i]) *
            (0.5 - 0.5 * std::cos(2 * 3.141592653589793 * double(i) / double(len)));
    constexpr int kBands = 24;
    double weightedFreq = 0, totalAmp = 0, bassAmp = 0, logSum = 0;
    for (int i = 0; i < kBands; ++i) {
        const double f = 30.0 * std::pow(16000.0 / 30.0, double(i) / (kBands - 1));
        if (f >= sr * 0.48) break;
        const double amp = goertzelAmp(seg, f, sr) + 1e-9;
        weightedFreq += f * amp; totalAmp += amp; logSum += std::log(amp);
        if (f < 150) bassAmp += amp;
    }
    if (totalAmp > 0) {
        const double centroid = weightedFreq / totalAmp;
        t.brightness01 = clamp01(std::log2(std::max(centroid, 40.0) / 40.0) / std::log2(200.0));
        t.bass01 = clamp01(bassAmp / totalAmp * 2.0);
        const double geo = std::exp(logSum / kBands), arith = totalAmp / kBands;
        t.roughness01 = clamp01(geo / std::max(arith, 1e-12));
    }
    t.vocal01 = 0.3; // needs stereo centre analysis; session fills this in
    return t;
}

} // namespace lumen::audio6
