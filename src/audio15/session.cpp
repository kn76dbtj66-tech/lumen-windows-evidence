// LUMEN audio15 — session facade.
#include "lumen/audio15/session.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::audio15 {

Session15Report Session15::analyze(std::span<const float> mono) const {
    Session15Report r;
    r.sampleRate = sampleRate_;
    if (sampleRate_ <= 0 || mono.empty()) {
        r.diagnosticsJson = "{\"valid\":false}";
        r.intents.push_back({"hold-safe", 1.0,
                             "no usable audio input; hold current look", true});
        return r;
    }
    const std::size_t cap = std::size_t(sampleRate_) * 4;
    const std::span<const float> x = mono.first(std::min(mono.size(), cap));
    r.samples = x.size();
    double e = 0.0;
    for (float v : x) {
        e += double(v) * v;
        r.peak = std::max(r.peak, double(std::abs(v)));
    }
    r.rms = std::sqrt(e / double(x.size()));
    const bool silent = r.rms < 1e-5;
    const bool clipping = r.peak >= 0.999;
    const bool tooShort = x.size() < std::size_t(sampleRate_) / 10;

    r.quantize16 = quantize(x, 16, DitherMode::Tpdf);
    {  // Entropy coding estimate on 8-bit codes.
        const QuantizeResult q8 = quantize(x, 8, DitherMode::None);
        std::vector<int> codes(q8.codes.begin(), q8.codes.end());
        r.huffman8 = huffmanEncode(codes);
    }
    {  // Frame log-RMS -> 2-component GMM (quiet vs loud passages).
        constexpr std::size_t kFrame = 1024;
        Matrix15 feats;
        for (std::size_t off = 0; off + kFrame <= x.size(); off += kFrame) {
            double fe = 0.0;
            for (std::size_t i = off; i < off + kFrame; ++i)
                fe += double(x[i]) * x[i];
            const double frms = std::sqrt(fe / double(kFrame));
            feats.push_back({std::log10(frms + 1e-9)});
        }
        if (feats.size() >= 8) {
            r.energyGmm = gmm(feats, 2, 100);
            if (r.energyGmm.valid && r.energyGmm.means.size() == 2) {
                const int loud =
                    r.energyGmm.means[1][0] > r.energyGmm.means[0][0] ? 1 : 0;
                std::size_t count = 0;
                for (int label : r.energyGmm.labels)
                    if (label == loud) ++count;
                r.loudFrameShare =
                    double(count) / double(r.energyGmm.labels.size());
            }
        }
    }
    {  // HF balance: energy above a 4th-order Butterworth split.
        const double split = std::min(6000.0, sampleRate_ * 0.4);
        const SosFilter15 hp = butterworth(4, split, sampleRate_, true);
        if (hp.valid && e > 0.0) {
            SosProcessor15 proc(hp);
            const std::vector<float> hf = proc.process(x);
            double he = 0.0;
            for (float v : hf) he += double(v) * v;
            r.hfEnergyRatio = std::clamp(he / e, 0.0, 1.0);
        }
    }
    if (sampleRate_ != 16000) {
        const ResampleResult rs = resampleSinc(x, sampleRate_, 16000);
        if (rs.valid) r.resampled16k = rs.samples.size();
    }

    auto add = [&](const char* kind, double conf, const std::string& why) {
        r.intents.push_back({kind, std::clamp(conf, 0.0, 1.0), why, true});
    };
    if (silent || tooShort)
        add("hold-safe", 1.0,
            silent ? "input is silent; hold current look"
                   : "input too short to judge; hold current look");
    if (clipping)
        add("clipping-risk", 0.95,
            "peak at full scale; suggest gain reduction before reacting");
    if (!silent && r.huffman8.valid && r.huffman8.bitsPerSymbol < 5.0)
        add("compressible", 0.8 - 0.08 * r.huffman8.bitsPerSymbol,
            "low symbol entropy; sparse/tonal material, gentle movement");
    if (r.energyGmm.valid && r.energyGmm.means.size() == 2) {
        const double separation =
            std::abs(r.energyGmm.means[1][0] - r.energyGmm.means[0][0]);
        if (separation > 0.7 && r.loudFrameShare > 0.1 &&
            r.loudFrameShare < 0.9)
            add("dynamic-contrast", std::min(0.9, 0.4 + 0.25 * separation),
                "distinct quiet/loud passages; plan looks per section");
    }
    if (!silent && r.hfEnergyRatio > 0.35)
        add("hf-rich", std::min(0.9, r.hfEnergyRatio),
            "much energy above the split; bright/percussive material");
    else if (!silent && r.hfEnergyRatio < 0.02)
        add("hf-calm", 0.7,
            "little HF energy; warm/bass-led material, slower chases");
    if (!silent && !clipping && !tooShort)
        add("reactive-ok", 0.75,
            "clean level and usable length; audio-reactive looks are safe");
    std::stable_sort(r.intents.begin(), r.intents.end(),
                     [](const DirectorIntent15& a, const DirectorIntent15& b) {
                         const bool aHold = a.kind == "hold-safe";
                         const bool bHold = b.kind == "hold-safe";
                         if (aHold != bHold) return aHold;
                         return a.confidence01 > b.confidence01;
                     });

    r.valid = true;
    char buf[640];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":true,\"sampleRate\":%d,\"samples\":%zu,"
                  "\"rms\":%.6f,\"peak\":%.6f,\"quantize16SnrDb\":%.2f,"
                  "\"huffman8BitsPerSymbol\":%.3f,\"loudFrameShare\":%.3f,"
                  "\"hfEnergyRatio\":%.4f,\"resampled16k\":%zu,"
                  "\"intents\":%zu}",
                  sampleRate_, r.samples, r.rms, r.peak, r.quantize16.snrDb,
                  r.huffman8.bitsPerSymbol, r.loudFrameShare, r.hfEnergyRatio,
                  r.resampled16k, r.intents.size());
    r.diagnosticsJson = buf;
    return r;
}

std::string Session15::explain(const Session15Report& r) const {
    if (!r.valid) return "session15: no usable audio; hold-safe";
    char buf[512];
    std::snprintf(buf, sizeof buf,
                  "session15: %.2f s rms %.4f peak %.3f, 16-bit TPDF SNR "
                  "%.1f dB, entropy %.2f bits/symbol (8-bit codes), loud "
                  "frames %.0f%%, HF ratio %.3f; top intent %s (preview)",
                  double(r.samples) / std::max(1, r.sampleRate), r.rms,
                  r.peak, r.quantize16.snrDb, r.huffman8.bitsPerSymbol,
                  100.0 * r.loudFrameShare, r.hfEnergyRatio,
                  r.intents.empty() ? "none" : r.intents[0].kind.c_str());
    return buf;
}

}  // namespace lumen::audio15
