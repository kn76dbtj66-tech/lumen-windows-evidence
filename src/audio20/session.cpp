// LUMEN audio20 — session facade implementation.
#include "lumen/audio20/session.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>

namespace lumen::audio20 {
namespace {
std::string fmt(const char* f, double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, f, v);
    return buf;
}
}  // namespace

Session20Report Session20::analyze(std::span<const float> mono) const {
    Session20Report r;
    r.sampleRate = sampleRate_;
    if (sampleRate_ <= 0 || mono.empty()) {
        r.intents.push_back({"hold-safe", 1.0,
                             "no usable input; hold current look", true});
        r.diagnosticsJson = "{\"valid\":false}";
        return r;
    }
    const std::size_t cap = std::size_t(sampleRate_) * 4;
    const std::size_t n = std::min(mono.size(), cap);
    r.samples = n;
    double sumSq = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        double v = mono[i];
        if (!std::isfinite(v)) v = 0.0;
        sumSq += v * v;
        r.peak = std::max(r.peak, std::abs(v));
    }
    r.rms = std::sqrt(sumSq / n);

    const std::size_t frame = 512;
    const std::size_t frames = n / frame;
    for (std::size_t f = 0; f < frames; ++f) {
        double ss = 0.0, pk = 0.0;
        int crossings = 0;
        for (std::size_t i = 0; i < frame; ++i) {
            double v = mono[f * frame + i];
            if (!std::isfinite(v)) v = 0.0;
            ss += v * v;
            pk = std::max(pk, std::abs(v));
            if (i > 0) {
                double prev = mono[f * frame + i - 1];
                if ((prev < 0 && v >= 0) || (prev >= 0 && v < 0)) ++crossings;
            }
        }
        double frms = std::sqrt(ss / frame);
        r.frameDb.push_back(20.0 * std::log10(std::max(frms, 1e-9)));
        r.frameZcr.push_back(double(crossings) / frame);
        r.frameCrest.push_back(frms > 0 ? pk / frms : 0.0);
    }
    r.valid = frames >= 8;
    if (!r.valid) {
        r.intents.push_back({"hold-safe", 1.0,
                             "input too short for sequence analysis", true});
        r.diagnosticsJson = "{\"valid\":false,\"frames\":" +
                            std::to_string(frames) + "}";
        return r;
    }
    const int F = int(frames);

    // Standardised frame features [dB, zcr, crest].
    Matrix20 feats(F, std::vector<double>(3));
    std::vector<const std::vector<double>*> cols{&r.frameDb, &r.frameZcr,
                                                 &r.frameCrest};
    for (int c = 0; c < 3; ++c) {
        double m = std::accumulate(cols[c]->begin(), cols[c]->end(), 0.0) / F;
        double var = 0.0;
        for (double v : *cols[c]) var += (v - m) * (v - m);
        double sd = std::sqrt(var / F);
        for (int i = 0; i < F; ++i)
            feats[i][c] = sd > 1e-12 ? ((*cols[c])[i] - m) / sd : 0.0;
    }

    // Attention pooling: query = mean feature direction (what is typical),
    // so focus marks the most representative/loud frames.
    std::vector<double> query(3, 0.0);
    for (auto& row : feats)
        for (int c = 0; c < 3; ++c) query[c] += row[c] / F;
    // Degenerate (constant) input -> query ~0, attention uniform; use the
    // level axis so loud frames still attract weight.
    double qn = std::sqrt(query[0] * query[0] + query[1] * query[1] +
                          query[2] * query[2]);
    if (qn < 1e-9) query = {1.0, 0.0, 0.0};
    r.attention = attentionPool20(feats, query);

    // GRU sequence summary + dilated conv over the dB series.
    auto gru = initGru20(3, 8, 42);
    auto H = gru.sequence(feats);
    if (!H.empty()) {
        double s = 0.0;
        for (double v : H.back()) s += v * v;
        r.gruFinalNorm = std::sqrt(s);
    }
    auto conv = initConv1d20(1, 4, 3, 2, 7);
    std::vector<std::vector<double>> dbSeries(1, std::vector<double>(F));
    for (int i = 0; i < F; ++i) dbSeries[0][i] = feats[i][0];
    auto convOut = conv.forward(dbSeries, true, true);
    if (!convOut.empty()) {
        double s = 0.0;
        std::size_t cnt = 0;
        for (auto& ch : convOut)
            for (double v : ch) { s += std::abs(v); ++cnt; }
        r.convEnergy = cnt ? s / cnt : 0.0;
    }

    // Autoencoder anomaly score over frame features.
    r.autoencoder = trainAutoencoder20(feats, 6, 2, 200, 0.01, 3);
    auto per = r.autoencoder.perSampleMse(feats);
    for (int i = 0; i < F && i < int(per.size()); ++i)
        if (per[i] > r.maxFrameAnomaly) {
            r.maxFrameAnomaly = per[i];
            r.anomalyFrame = i;
        }

    // Preset bandit + ALS: split into 8 segments; heuristic reward/rating
    // of each preview preset (0 hold, 1 pulse, 2 wash, 3 chase) from the
    // segment's level/dynamics. Heuristic pseudo-feedback, labelled as such.
    const int segments = 8, presets = 4;
    std::vector<std::vector<double>> segReward(segments,
                                               std::vector<double>(presets));
    for (int s = 0; s < segments; ++s) {
        int lo = s * F / segments, hi = (s + 1) * F / segments;
        double meanDb = 0, meanZcr = 0, varDb = 0;
        for (int i = lo; i < hi; ++i) {
            meanDb += r.frameDb[i];
            meanZcr += r.frameZcr[i];
        }
        int cnt = std::max(hi - lo, 1);
        meanDb /= cnt;
        meanZcr /= cnt;
        for (int i = lo; i < hi; ++i)
            varDb += (r.frameDb[i] - meanDb) * (r.frameDb[i] - meanDb);
        double sdDb = std::sqrt(varDb / cnt);
        double loud = std::clamp((meanDb + 40.0) / 40.0, 0.0, 1.0);
        double dynamic = std::clamp(sdDb / 12.0, 0.0, 1.0);
        double bright = std::clamp(meanZcr * 4.0, 0.0, 1.0);
        segReward[s][0] = 1.0 - loud;                       // hold: quiet
        segReward[s][1] = loud * dynamic;                   // pulse: loud+dynamic
        segReward[s][2] = loud * (1.0 - dynamic);           // wash: loud+steady
        segReward[s][3] = dynamic * (0.5 + 0.5 * bright);   // chase: busy
    }
    r.presetBandit = ThompsonBeta20(presets, 5);
    std::vector<Rating20> ratings;
    for (int s = 0; s < segments; ++s)
        for (int p = 0; p < presets; ++p) {
            r.presetBandit.update(p, segReward[s][p]);
            ratings.push_back({s, p, 1.0 + 4.0 * segReward[s][p]});
        }
    r.presetPosteriorMeans = r.presetBandit.posteriorMeans();
    r.recommendedPreset = r.presetBandit.bestArm();
    r.presetMf = trainAls20(ratings, segments, presets, 2, 0.5, 30, 9);
    r.mfRecommendations = r.presetMf.recommend(segments - 1, presets, {});

    // Causal: loud frame (dB > -20) -> next frame's dB change, adjusting
    // for zcr/crest confounding via propensity IPW/AIPW.
    std::vector<double> y;
    std::vector<int> treat;
    Covariates20 X;
    for (int i = 0; i + 1 < F; ++i) {
        y.push_back(r.frameDb[i + 1] - r.frameDb[i]);
        treat.push_back(r.frameDb[i] > -20.0 ? 1 : 0);
        X.push_back({r.frameZcr[i] * 10.0, r.frameCrest[i]});
    }
    r.loudEffectNaive = naiveEffect20(y, treat);
    r.loudPropensity = fitPropensity20(X, treat);
    if (r.loudPropensity.valid) {
        r.loudEffectIpw = ipwAte20(y, treat, r.loudPropensity.scores);
        r.loudEffectAipw = aipwAte20(y, treat, X, r.loudPropensity.scores);
    }

    // Intents (ranked, preview-only).
    static const char* presetNames[4] = {"hold", "pulse", "wash", "chase"};
    if (r.rms < 1e-4 || r.peak < 1e-3) {
        r.intents.push_back({"hold-safe", 0.95,
                             "near-silence; hold current look", true});
    } else {
        if (r.peak > 0.98)
            r.intents.push_back({"clipping-risk", 0.9,
                                 "peak near full scale; ease input gain",
                                 true});
        if (r.recommendedPreset >= 0)
            r.intents.push_back(
                {"bandit-preset",
                 r.presetPosteriorMeans[r.recommendedPreset],
                 std::string("Thompson bandit favours preset '") +
                     presetNames[r.recommendedPreset] +
                     "' on heuristic segment rewards (preview)",
                 true});
        double uniformEntropy = std::log(double(F));
        if (r.attention.valid && uniformEntropy > 0 &&
            r.attention.entropy < 0.6 * uniformEntropy)
            r.intents.push_back(
                {"attention-focus", 0.7,
                 "attention concentrates on frame " +
                     std::to_string(r.attention.focusIndex) +
                     "; candidate cue point",
                 true});
        if (r.autoencoder.valid && r.autoencoder.finalMse > 0 &&
            r.maxFrameAnomaly > 9.0 * r.autoencoder.finalMse)
            r.intents.push_back(
                {"anomaly-frame", 0.65,
                 "frame " + std::to_string(r.anomalyFrame) +
                     " reconstructs poorly; possible section change",
                 true});
        if (r.loudEffectAipw.valid &&
            (r.loudEffectAipw.ciLow > 0 || r.loudEffectAipw.ciHigh < 0))
            r.intents.push_back(
                {"causal-loud-effect", 0.6,
                 "loud frames shift next-frame level by " +
                     fmt("%.3g", r.loudEffectAipw.estimate) +
                     " dB (AIPW, assumptions apply)",
                 true});
        if (r.intents.empty())
            r.intents.push_back({"stationary-ok", 0.6,
                                 "no strong sequence/causal signal", true});
    }
    std::sort(r.intents.begin(), r.intents.end(),
              [](const DirectorIntent20& a, const DirectorIntent20& b) {
                  if (a.kind == "hold-safe") return true;
                  if (b.kind == "hold-safe") return false;
                  return a.confidence01 > b.confidence01;
              });

    r.diagnosticsJson =
        "{\"valid\":true,\"frames\":" + std::to_string(F) +
        ",\"rms\":" + fmt("%.6g", r.rms) +
        ",\"peak\":" + fmt("%.6g", r.peak) +
        ",\"attentionEntropy\":" + fmt("%.6g", r.attention.entropy) +
        ",\"attentionFocus\":" + std::to_string(r.attention.focusIndex) +
        ",\"gruFinalNorm\":" + fmt("%.6g", r.gruFinalNorm) +
        ",\"convEnergy\":" + fmt("%.6g", r.convEnergy) +
        ",\"autoencoder\":" + autoencoderJson20(r.autoencoder) +
        ",\"maxFrameAnomaly\":" + fmt("%.6g", r.maxFrameAnomaly) +
        ",\"recommendedPreset\":" + std::to_string(r.recommendedPreset) +
        ",\"presetMf\":" + mfJson20(r.presetMf) +
        ",\"loudPropensity\":" + propensityJson20(r.loudPropensity) +
        ",\"loudEffectNaive\":" + effectJson20(r.loudEffectNaive) +
        ",\"loudEffectIpw\":" + effectJson20(r.loudEffectIpw) +
        ",\"loudEffectAipw\":" + effectJson20(r.loudEffectAipw) + "}";
    return r;
}

std::string Session20::explain(const Session20Report& r) const {
    if (!r.valid)
        return "Session20: insufficient input; hold-safe (preview only).";
    std::string s = "Session20: " + std::to_string(r.frameDb.size()) +
                    " frames, rms " + fmt("%.4g", r.rms) +
                    ", attention focus frame " +
                    std::to_string(r.attention.focusIndex) +
                    " (entropy " + fmt("%.3g", r.attention.entropy) +
                    "), bandit preset " +
                    std::to_string(r.recommendedPreset) +
                    ", autoencoder MSE " +
                    fmt("%.4g", r.autoencoder.finalMse) +
                    ", loud-frame AIPW effect " +
                    (r.loudEffectAipw.valid
                         ? fmt("%.3g", r.loudEffectAipw.estimate) + " dB"
                         : std::string("n/a")) +
                    ". Intents are preview-only suggestions.";
    return s;
}

}  // namespace lumen::audio20
