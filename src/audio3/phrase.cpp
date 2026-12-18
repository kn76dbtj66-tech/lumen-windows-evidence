#include "lumen/audio3/phrase.hpp"

#include <algorithm>
#include <cmath>

#include "internal.hpp"

namespace lumen::audio3 {
using namespace detail;

std::vector<BarFeature> barFeaturesFrom(const EnergyCurve& energy,
                                        const std::vector<OnsetFrame>& frames,
                                        const BeatGrid& grid, int beatsPerBar) {
    std::vector<BarFeature> out;
    auto bars = barsFromGrid(grid, beatsPerBar);
    // Onset peaks for density.
    std::vector<double> flux;
    for (auto& f : frames) flux.push_back(f.flux + 0.7 * f.lowFlux);
    const double thresh = median(flux) + 0.4 * (percentile(flux, 90.0) - median(flux));
    std::vector<double> peaks;
    for (std::size_t i = 1; i + 1 < frames.size(); ++i)
        if (flux[i] > thresh && flux[i] >= flux[i - 1] && flux[i] >= flux[i + 1])
            peaks.push_back(frames[i].timeSec);
    auto accents = accentsFromEnvelope(frames, grid);
    for (auto& bar : bars) {
        if (bar.pickup) continue;  // phrases start at the first full bar
        BarFeature bf;
        bf.barIndex = bar.index;
        bf.startSec = bar.startSec;
        bf.endSec = bar.endSec;
        bf.energyNorm = energy.meanNorm(bar.startSec, bar.endSec);
        double dbSum = 0, bassSum = 0, centSum = 0;
        int n = 0;
        for (auto& f : frames)
            if (f.timeSec >= bar.startSec && f.timeSec < bar.endSec) {
                dbSum += f.rmsDb; bassSum += f.bassRatio; centSum += f.centroidHz; ++n;
            }
        bf.energyDb = n ? dbSum / n : -80.0;
        bf.bassRatio = n ? bassSum / n : 0.0;
        bf.centroidHz = n ? centSum / n : 0.0;
        int pk = 0;
        for (double t : peaks) if (t >= bar.startSec && t < bar.endSec) ++pk;
        const double dur = std::max(0.1, bar.endSec - bar.startSec);
        bf.onsetDensity = pk / dur;
        if (bar.downbeatBeatIndex >= 0 &&
            bar.downbeatBeatIndex < int(accents.size()))
            bf.downbeatAccent = accents[std::size_t(bar.downbeatBeatIndex)].low +
                                accents[std::size_t(bar.downbeatBeatIndex)].total;
        out.push_back(bf);
    }
    return out;
}

std::vector<BarFeature> barFeatures(std::span<const float> mono, int sampleRate,
                                    const BeatGrid& grid, int beatsPerBar) {
    auto frames = extractOnsetEnvelope(mono, sampleRate);
    auto energy = energyCurveFromFrames(frames);
    return barFeaturesFrom(energy, frames, grid, beatsPerBar);
}

static std::vector<double> featureVec(const BarFeature& b) {
    return {b.energyNorm * 2.0, clamp01(b.onsetDensity / 8.0), b.bassRatio,
            clamp01(b.centroidHz / 6000.0), clamp01(b.downbeatAccent)};
}
static double vecDist(const std::vector<double>& a, const std::vector<double>& b) {
    double s = 0;
    for (std::size_t i = 0; i < std::min(a.size(), b.size()); ++i) s += (a[i] - b[i]) * (a[i] - b[i]);
    return std::sqrt(s);
}

std::vector<double> barNovelty(const std::vector<BarFeature>& bars) {
    const std::size_t n = bars.size();
    std::vector<double> nov(n + 1, 0.0);
    auto meanVec = [&](std::size_t a, std::size_t b) {
        std::vector<double> m(5, 0.0);
        if (b <= a) return m;
        for (std::size_t i = a; i < b; ++i) {
            auto v = featureVec(bars[i]);
            for (std::size_t k = 0; k < 5; ++k) m[k] += v[k] / double(b - a);
        }
        return m;
    };
    for (std::size_t i = 1; i < n; ++i) {
        const std::size_t a0 = i > 4 ? i - 4 : 0;
        const std::size_t b1 = std::min(n, i + 4);
        nov[i] = vecDist(meanVec(a0, i), meanVec(i, b1));
    }
    return nov;
}

const char* toString(PhraseLabel l) {
    switch (l) {
        case PhraseLabel::Intro: return "intro";
        case PhraseLabel::Verse: return "verse";
        case PhraseLabel::Build: return "build";
        case PhraseLabel::Chorus: return "chorus";
        case PhraseLabel::Drop: return "drop";
        case PhraseLabel::Breakdown: return "breakdown";
        case PhraseLabel::Bridge: return "bridge";
        case PhraseLabel::Outro: return "outro";
        case PhraseLabel::Unknown: return "unknown";
    }
    return "unknown";
}

std::vector<Phrase> segmentPhrases(const std::vector<BarFeature>& bars,
                                   const PhraseOptions& opt) {
    std::vector<Phrase> phrases;
    const int n = int(bars.size());
    if (n == 0) return phrases;
    auto novelty = barNovelty(bars);
    auto lengthPenalty = [&](int len) {
        double best = 1e9;
        for (int p : opt.preferredLengths)
            best = std::min(best, std::abs(std::log2(double(len) / double(p))));
        return opt.lengthPriorWeight * best;
    };
    auto varianceCost = [&](int a, int b) {
        if (b - a < 2) return 0.0;
        std::vector<double> e;
        for (int i = a; i < b; ++i) e.push_back(bars[std::size_t(i)].energyNorm);
        return opt.varianceWeight * stddev(e) * double(b - a);
    };
    // DP: maximise sum(boundary novelty) - length prior - internal variance.
    const double neg = -1e18;
    std::vector<double> dp(std::size_t(n) + 1, neg);
    std::vector<int> back(std::size_t(n) + 1, -1);
    dp[0] = 0;
    for (int end = 1; end <= n; ++end) {
        for (int len = opt.minBars; len <= opt.maxBars && len <= end; ++len) {
            const int start = end - len;
            if (dp[std::size_t(start)] <= neg / 2) continue;
            // Final phrase may be short (outro tail): relax min at the end.
            double score = dp[std::size_t(start)] - lengthPenalty(len) - varianceCost(start, end);
            if (start > 0) score += opt.noveltyWeight * novelty[std::size_t(start)] - opt.boundaryCost;
            if (score > dp[std::size_t(end)]) { dp[std::size_t(end)] = score; back[std::size_t(end)] = start; }
        }
        // Allow a short final phrase.
        if (end == n) {
            for (int len = 1; len < opt.minBars && len <= end; ++len) {
                const int start = end - len;
                if (dp[std::size_t(start)] <= neg / 2) continue;
                double score = dp[std::size_t(start)] - lengthPenalty(len) - 0.3;
                if (start > 0) score += opt.noveltyWeight * novelty[std::size_t(start)] - opt.boundaryCost;
                if (score > dp[std::size_t(end)]) { dp[std::size_t(end)] = score; back[std::size_t(end)] = start; }
            }
        }
    }
    if (back[std::size_t(n)] < 0 && n > 0) {
        // Degenerate (fewer bars than minBars): one phrase for everything.
        back[std::size_t(n)] = 0;
    }
    std::vector<std::pair<int, int>> spans;
    for (int end = n; end > 0;) {
        const int start = back[std::size_t(end)] >= 0 ? back[std::size_t(end)] : 0;
        spans.push_back({start, end});
        end = start;
    }
    std::reverse(spans.begin(), spans.end());

    double globalMean = 0;
    for (auto& b : bars) globalMean += b.energyNorm;
    globalMean /= double(n);
    for (std::size_t pi = 0; pi < spans.size(); ++pi) {
        const int a = spans[pi].first, b = spans[pi].second;
        Phrase p;
        p.index = int(pi);
        p.startBar = a;
        p.endBar = b;
        p.startSec = bars[std::size_t(a)].startSec;
        p.endSec = bars[std::size_t(b) - 1].endSec;
        double eSum = 0;
        for (int i = a; i < b; ++i) eSum += bars[std::size_t(i)].energyNorm;
        p.meanEnergy = eSum / double(b - a);
        if (b - a >= 2) {
            // Least-squares slope of energy vs bar.
            double sx = 0, sy = 0, sxx = 0, sxy = 0;
            for (int i = a; i < b; ++i) {
                const double x = i - a, y = bars[std::size_t(i)].energyNorm;
                sx += x; sy += y; sxx += x * x; sxy += x * y;
            }
            const double cnt = b - a;
            const double denom = cnt * sxx - sx * sx;
            p.energySlopePerBar = denom > 0 ? (cnt * sxy - sx * sy) / denom : 0.0;
        }
        // Labelling rules with provenance.
        const bool first = pi == 0, last = pi + 1 == spans.size();
        const double prevEnergy = pi > 0 ? phrases.back().meanEnergy : p.meanEnergy;
        std::string why;
        if (p.energySlopePerBar > 0.06 && p.meanEnergy < 0.85) {
            p.label = PhraseLabel::Build;
            why = "energy rising " + fmt(p.energySlopePerBar, 2) + "/bar";
        } else if (p.meanEnergy > 0.72 && p.meanEnergy - prevEnergy > 0.18 && !first) {
            p.label = PhraseLabel::Drop;
            why = "high energy after lower phrase (+" + fmt(p.meanEnergy - prevEnergy, 2) + ")";
        } else if (p.meanEnergy > 0.72) {
            p.label = PhraseLabel::Chorus;
            why = "sustained high energy " + fmt(p.meanEnergy, 2);
        } else if (first && p.meanEnergy < globalMean) {
            p.label = PhraseLabel::Intro;
            why = "opening phrase below mean energy";
        } else if (last && p.meanEnergy < globalMean) {
            p.label = PhraseLabel::Outro;
            why = "closing phrase below mean energy";
        } else if (p.meanEnergy < 0.32 && prevEnergy - p.meanEnergy > 0.2) {
            p.label = PhraseLabel::Breakdown;
            why = "energy fell to " + fmt(p.meanEnergy, 2);
        } else if (p.meanEnergy < 0.4) {
            p.label = PhraseLabel::Bridge;
            why = "low-energy mid phrase";
        } else {
            p.label = PhraseLabel::Verse;
            why = "mid energy " + fmt(p.meanEnergy, 2);
        }
        p.confidence = clamp01(0.45 + 0.4 * std::abs(p.meanEnergy - globalMean) +
                               (a > 0 ? 0.15 * clamp01(novelty[std::size_t(a)]) : 0.1));
        p.provenance = why + "; " + std::to_string(b - a) + " bars";
        phrases.push_back(p);
    }
    // Repetition: compare per-bar feature sequences (equal length only,
    // plus mean-feature similarity for unequal lengths).
    for (std::size_t i = 0; i < phrases.size(); ++i) {
        double best = 0;
        int bestJ = -1;
        for (std::size_t j = 0; j < phrases.size(); ++j) {
            if (i == j) continue;
            const int la = phrases[i].barCount(), lb = phrases[j].barCount();
            double sim;
            if (la == lb) {
                double d = 0;
                for (int k = 0; k < la; ++k)
                    d += vecDist(featureVec(bars[std::size_t(phrases[i].startBar + k)]),
                                 featureVec(bars[std::size_t(phrases[j].startBar + k)]));
                sim = clamp01(1.0 - d / double(la) / 1.5);
            } else {
                sim = clamp01(1.0 - std::abs(phrases[i].meanEnergy - phrases[j].meanEnergy) * 1.5);
                sim *= 0.7;
            }
            if (sim > best) { best = sim; bestJ = int(j); }
        }
        phrases[i].repetition = best;
        phrases[i].repeatsPhrase = best > 0.75 ? bestJ : -1;
    }
    return phrases;
}

MusicalStructure analyzeMusicalStructure(std::span<const float> mono, int sampleRate,
                                         const BeatGridOptions& gridOpt,
                                         const DownbeatOptions& downOpt,
                                         const PhraseOptions& phraseOpt) {
    MusicalStructure ms;
    auto frames = extractOnsetEnvelope(mono, sampleRate, gridOpt.onset);
    ms.grid = trackBeats(frames, gridOpt);
    if (sampleRate > 0) ms.grid.durationSec = double(mono.size()) / sampleRate;
    ms.energy = energyCurveFromFrames(frames);
    if (ms.grid.beats.size() < 8) {
        ms.provenance = "no reliable beat grid; phrases unavailable";
        return ms;
    }
    ms.downbeat = estimateDownbeat(ms.grid, accentsFromEnvelope(frames, ms.grid), downOpt);
    applyDownbeat(ms.grid, ms.downbeat.phase, ms.downbeat.meter.beatsPerBar);
    ms.bars = barsFromGrid(ms.grid, ms.downbeat.meter.beatsPerBar);
    ms.barFeatures = barFeaturesFrom(ms.energy, frames, ms.grid, ms.downbeat.meter.beatsPerBar);
    ms.phrases = segmentPhrases(ms.barFeatures, phraseOpt);
    ms.provenance = explainBeatGrid(ms.grid) + " " + explainDownbeat(ms.downbeat) + " " +
                    std::to_string(ms.phrases.size()) + " phrases over " +
                    std::to_string(ms.barFeatures.size()) + " bars.";
    return ms;
}

PhrasePosition phrasePositionAt(const std::vector<Phrase>& phrases,
                                const std::vector<BarFeature>& bars, double t) {
    PhrasePosition pos;
    for (auto& p : phrases) {
        if (t >= p.startSec && t < p.endSec) {
            pos.phrase = p.index;
            pos.nextBoundarySec = p.endSec;
            int barIn = 0;
            for (int i = p.startBar; i < p.endBar && i < int(bars.size()); ++i)
                if (t >= bars[std::size_t(i)].startSec) barIn = i - p.startBar;
            pos.barInPhrase = barIn;
            pos.barsRemaining = p.barCount() - barIn;
            const double dur = p.endSec - p.startSec;
            pos.phaseInPhrase = dur > 0 ? clamp01((t - p.startSec) / dur) : 0.0;
            return pos;
        }
    }
    return pos;
}

std::vector<PhraseCue> suggestPhraseCues(const std::vector<Phrase>& phrases) {
    std::vector<PhraseCue> cues;
    for (auto& p : phrases) {
        PhraseCue c;
        c.timeSec = p.startSec;
        c.barIndex = p.startBar;
        c.intensity = clamp01(0.25 + 0.75 * p.meanEnergy);
        switch (p.label) {
            case PhraseLabel::Drop:
                c.kind = "drop-hit"; c.intensity = 1.0; break;
            case PhraseLabel::Build:
                c.kind = "build-ramp"; break;
            case PhraseLabel::Breakdown:
            case PhraseLabel::Bridge:
                c.kind = "breakdown-fade"; c.intensity *= 0.6; break;
            default:
                c.kind = "phrase-start"; break;
        }
        c.provenance = std::string(toString(p.label)) + " phrase, mean energy " +
                       fmt(p.meanEnergy, 2) + " (" + p.provenance + ")";
        cues.push_back(c);
    }
    return cues;
}

std::string phrasesToJson(const std::vector<Phrase>& phrases) {
    std::string o = "{\"phrases\":[";
    for (std::size_t i = 0; i < phrases.size(); ++i) {
        const auto& p = phrases[i];
        if (i) o += ",";
        o += "{\"index\":" + std::to_string(p.index) + ",\"label\":\"" + toString(p.label) +
             "\",\"startBar\":" + std::to_string(p.startBar) +
             ",\"endBar\":" + std::to_string(p.endBar) +
             ",\"startSec\":" + fmt(p.startSec, 3) + ",\"endSec\":" + fmt(p.endSec, 3) +
             ",\"meanEnergy\":" + fmt(p.meanEnergy, 3) +
             ",\"confidence\":" + fmt(p.confidence, 3) +
             ",\"repetition\":" + fmt(p.repetition, 3) +
             ",\"provenance\":\"" + jsonEscape(p.provenance) + "\"}";
    }
    return o + "]}";
}
std::string explainPhrases(const std::vector<Phrase>& phrases) {
    if (phrases.empty()) return "No phrases segmented.";
    std::string o;
    for (auto& p : phrases) {
        if (!o.empty()) o += " | ";
        o += std::string(toString(p.label)) + " bars " + std::to_string(p.startBar) + "-" +
             std::to_string(p.endBar - 1) + " (" + fmt(p.startSec, 1) + "s, E=" +
             fmt(p.meanEnergy, 2) + ")";
    }
    return o;
}

}  // namespace lumen::audio3
