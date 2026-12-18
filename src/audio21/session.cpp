// LUMEN audio21 — session facade implementation. See session.hpp.
#include "lumen/audio21/session.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>

namespace lumen::audio21 {
namespace {
std::string fmt(const char* f, double v) {
    char buf[64];
    if (!std::isfinite(v)) return "null";
    std::snprintf(buf, sizeof buf, f, v);
    return buf;
}
double medianOf(std::vector<double> v) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    return v[v.size() / 2];
}
}  // namespace

Session21Report Session21::analyze(std::span<const float> mono) const {
    Session21Report r;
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
                if (!std::isfinite(prev)) prev = 0.0;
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
                             "input too short for generative/GP analysis",
                             true});
        r.diagnosticsJson = "{\"valid\":false,\"frames\":" +
                            std::to_string(frames) + "}";
        return r;
    }
    const int F = int(frames);
    r.meanDb = std::accumulate(r.frameDb.begin(), r.frameDb.end(), 0.0) / F;

    // Standardised frame features [dB, zcr, crest].
    Matrix21 feats(F, Vec21(3));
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

    // VAE over frame features; reconstruction error = anomaly score.
    r.vae = trainVae21(feats, 2, 12, 250, 0.01, 0.5, 21);
    std::vector<double> recon(F, 0.0);
    if (r.vae.valid)
        for (int i = 0; i < F; ++i) {
            recon[i] = r.vae.reconMse(feats[i]);
            if (recon[i] > r.maxFrameAnomaly) {
                r.maxFrameAnomaly = recon[i];
                r.anomalyFrame = i;
            }
        }
    double medianRecon = medianOf(recon);

    // VQ tokenisation of frames.
    r.vq = vectorQuantize21(feats, std::min(4, F), 100, 21);
    if (r.vq.valid) {
        r.dominantToken = int(std::max_element(r.vq.usage.begin(),
                                               r.vq.usage.end()) -
                              r.vq.usage.begin());
    }

    // GP over normalised time -> level, tuned by marginal likelihood.
    Matrix21 tx(F, Vec21(1));
    for (int i = 0; i < F; ++i) tx[i][0] = double(i) / F;
    KernelSpec21 base;
    double varDb = 0.0;
    for (double v : r.frameDb) varDb += (v - r.meanDb) * (v - r.meanDb);
    base.signalVar = std::max(varDb / F, 1.0);
    auto tuned = tuneGp21(tx, r.frameDb, {0.03, 0.07, 0.15, 0.3},
                          {0.01, 0.1, 1.0}, base);
    r.levelGp = tuned.best;
    if (r.levelGp.valid) {
        for (int k = 0; k < 4; ++k) {
            auto p = r.levelGp.predict(Vec21{double(F + k) / F});
            r.forecastMeanDb.push_back(p.valid ? p.mean : r.meanDb);
            r.forecastVarDb.push_back(p.valid ? p.var : 0.0);
        }
        double bestDb = *std::max_element(r.frameDb.begin(), r.frameDb.end());
        for (int i = 0; i < F; ++i) {
            auto p = r.levelGp.predict(tx[i]);
            if (!p.valid) continue;
            double ei = expectedImprovement21(p.mean, std::sqrt(p.var), bestDb);
            if (ei > r.inspectEi) { r.inspectEi = ei; r.inspectFrame = i; }
        }
    }

    // Bayesian network: Loud -> CrestHigh, Loud -> ZcrHigh, CPTs from
    // smoothed frame counts; exact posterior given the last frame.
    {
        double medDb = medianOf(r.frameDb), medCrest = medianOf(r.frameCrest),
               medZcr = medianOf(r.frameZcr);
        double cntLoud[2] = {1.0, 1.0};              // Laplace smoothing
        double cntCrest[2][2] = {{1, 1}, {1, 1}};    // [loud][crestHigh]
        double cntZcr[2][2] = {{1, 1}, {1, 1}};
        for (int i = 0; i < F; ++i) {
            int loud = r.frameDb[i] > medDb ? 1 : 0;
            cntLoud[loud]++;
            cntCrest[loud][r.frameCrest[i] > medCrest ? 1 : 0]++;
            cntZcr[loud][r.frameZcr[i] > medZcr ? 1 : 0]++;
        }
        auto bn = makeBayesianNetwork21(
            {2, 2, 2}, {{}, {0}, {0}},
            {{cntLoud[0] / (cntLoud[0] + cntLoud[1]),
              cntLoud[1] / (cntLoud[0] + cntLoud[1])},
             {cntCrest[0][0] / (cntCrest[0][0] + cntCrest[0][1]),
              cntCrest[0][1] / (cntCrest[0][0] + cntCrest[0][1]),
              cntCrest[1][0] / (cntCrest[1][0] + cntCrest[1][1]),
              cntCrest[1][1] / (cntCrest[1][0] + cntCrest[1][1])},
             {cntZcr[0][0] / (cntZcr[0][0] + cntZcr[0][1]),
              cntZcr[0][1] / (cntZcr[0][0] + cntZcr[0][1]),
              cntZcr[1][0] / (cntZcr[1][0] + cntZcr[1][1]),
              cntZcr[1][1] / (cntZcr[1][0] + cntZcr[1][1])}});
        if (bn.valid) {
            auto inf = infer21(bn, {0},
                               {{1, r.frameCrest.back() > medCrest ? 1 : 0},
                                {2, r.frameZcr.back() > medZcr ? 1 : 0}});
            if (inf.valid && inf.marginal.table.size() == 2)
                r.posteriorLoud = inf.marginal.table[1];
        }
    }

    // Label propagation from loudest/quietest deciles + active query.
    {
        std::vector<int> order(F);
        std::iota(order.begin(), order.end(), 0);
        std::sort(order.begin(), order.end(),
                  [&](int a, int b) { return r.frameDb[a] < r.frameDb[b]; });
        int seedCount = std::max(1, F / 10);
        std::vector<int> seedLabels(F, -1);
        std::vector<bool> labelled(F, false);
        for (int i = 0; i < seedCount; ++i) {
            seedLabels[order[i]] = 0;
            labelled[order[i]] = true;
            seedLabels[order[F - 1 - i]] = 1;
            labelled[order[F - 1 - i]] = true;
        }
        r.labelProp = labelPropagation21(feats, seedLabels, 0.8, 0.0, 300);
        if (r.labelProp.valid) {
            int loud = 0;
            for (int v : r.labelProp.labels)
                if (v == 1) loud++;
            r.loudFraction = double(loud) / F;
            auto q = queryActive21(r.labelProp.distributions,
                                   QueryStrategy21::Entropy, 1, labelled);
            if (!q.empty()) r.queryFrame = q[0];
        }
    }

    // Laplace-DP release of the mean level (epsilon=1, sensitivity from
    // the observed dB range over F frames — preview mechanism maths).
    {
        double lo = *std::min_element(r.frameDb.begin(), r.frameDb.end());
        double hi = *std::max_element(r.frameDb.begin(), r.frameDb.end());
        double sensitivity = std::max(hi - lo, 1.0) / F;
        r.dpMeanDb = laplaceMechanism21(r.meanDb, sensitivity, 1.0, 21);
    }

    // Ranked preview-only intents.
    if (r.rms < 1e-4)
        r.intents.push_back({"hold-safe", 0.95,
                             "near-silence; hold current look", true});
    if (r.peak >= 0.999)
        r.intents.push_back({"clipping-risk", 0.9,
                             "peak at full scale; check gain staging "
                             "before trusting level features", true});
    if (r.anomalyFrame >= 0 && r.maxFrameAnomaly > 1.0 &&
        r.maxFrameAnomaly > 4.0 * std::max(medianRecon, 1e-9))
        r.intents.push_back(
            {"vae-anomaly", 0.7,
             "frame " + std::to_string(r.anomalyFrame) +
                 " reconstructs poorly under the frame VAE; preview "
                 "inspection candidate", true});
    if (r.forecastMeanDb.size() == 4 &&
        r.forecastMeanDb.back() > r.frameDb.back() + 3.0)
        r.intents.push_back({"gp-forecast-rise", 0.65,
                             "GP level forecast rises >3 dB over the next "
                             "4 frames; consider preparing a brighter look",
                             true});
    if (r.queryFrame >= 0 && r.labelProp.valid &&
        entropy21(r.labelProp.distributions[r.queryFrame]) > 0.6)
        r.intents.push_back(
            {"uncertain-frame-query", 0.6,
             "frame " + std::to_string(r.queryFrame) +
                 " is the most uncertain loud/quiet case; an operator "
                 "label would help most there", true});
    if (r.vq.valid && r.dominantToken >= 0 &&
        double(r.vq.usage[r.dominantToken]) > 0.6 * F)
        r.intents.push_back({"token-dominant", 0.55,
                             "one VQ frame token dominates (>60%); "
                             "material is highly repetitive", true});
    if (r.posteriorLoud > 0.8)
        r.intents.push_back({"posterior-loud", 0.6,
                             "Bayesian-network posterior says the current "
                             "frame is loud given crest/ZCR evidence", true});
    if (r.intents.empty())
        r.intents.push_back({"stationary-ok", 0.5,
                             "no anomaly/forecast/uncertainty trigger; "
                             "current look can hold", true});

    r.diagnosticsJson =
        "{\"valid\":true,\"frames\":" + std::to_string(F) +
        ",\"rms\":" + fmt("%.6g", r.rms) +
        ",\"peak\":" + fmt("%.6g", r.peak) +
        ",\"meanDb\":" + fmt("%.4g", r.meanDb) +
        ",\"dpMeanDb\":" + fmt("%.4g", r.dpMeanDb) +
        ",\"maxFrameAnomaly\":" + fmt("%.6g", r.maxFrameAnomaly) +
        ",\"anomalyFrame\":" + std::to_string(r.anomalyFrame) +
        ",\"dominantToken\":" + std::to_string(r.dominantToken) +
        ",\"inspectFrame\":" + std::to_string(r.inspectFrame) +
        ",\"inspectEi\":" + fmt("%.6g", r.inspectEi) +
        ",\"posteriorLoud\":" + fmt("%.4g", r.posteriorLoud) +
        ",\"loudFraction\":" + fmt("%.4g", r.loudFraction) +
        ",\"queryFrame\":" + std::to_string(r.queryFrame) +
        ",\"vae\":" + vaeJson21(r.vae) +
        ",\"vq\":" + vqJson21(r.vq) +
        ",\"gp\":" + gpJson21(r.levelGp) +
        ",\"labelProp\":" + labelPropJson21(r.labelProp) + "}";
    return r;
}

std::string Session21::explain(const Session21Report& r) const {
    if (!r.valid)
        return "Session21: not enough usable input; hold-safe preview only.";
    std::string s = "Session21 over " + std::to_string(r.frameDb.size()) +
                    " frames: mean " + fmt("%.1f", r.meanDb) +
                    " dBFS, VAE anomaly " + fmt("%.3g", r.maxFrameAnomaly) +
                    " at frame " + std::to_string(r.anomalyFrame) +
                    ", loud fraction " + fmt("%.2f", r.loudFraction) +
                    ", P(loud|evidence) " + fmt("%.2f", r.posteriorLoud) +
                    ". Models fit on these frames only (untrained "
                    "elsewhere); intents are preview suggestions.";
    return s;
}

}  // namespace lumen::audio21
