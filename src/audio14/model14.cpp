// LUMEN audio14 — sinusoidal modelling + LPC implementation.
#include "lumen/audio14/model14.hpp"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <numeric>

namespace lumen::audio14 {
namespace {
constexpr double PI = 3.14159265358979323846;

int pow2Clamp(int n, int lo, int hi) {
    int p = lo;
    while (p < n && p < hi) p <<= 1;
    return p;
}
void fft(std::vector<std::complex<double>>& a, bool inverse) {
    const std::size_t n = a.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        double ang = 2 * PI / double(len) * (inverse ? 1 : -1);
        std::complex<double> wlen(std::cos(ang), std::sin(ang));
        for (std::size_t i = 0; i < n; i += len) {
            std::complex<double> w(1, 0);
            for (std::size_t k = 0; k < len / 2; ++k) {
                auto u = a[i + k];
                auto v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wlen;
            }
        }
    }
    if (inverse)
        for (auto& v : a) v /= double(n);
}
double hann(std::size_t i, std::size_t n) {
    return n <= 1 ? 1.0 : 0.5 - 0.5 * std::cos(2 * PI * double(i) / double(n - 1));
}
std::string num(double v) {
    char b[64];
    std::snprintf(b, sizeof b, "%.6g", std::isfinite(v) ? v : 0.0);
    return b;
}
}  // namespace

std::vector<SpectralPeak> pickPeaks(std::span<const float> x, int sampleRate,
                                    int fftSize, int maxPeaks,
                                    double thresholdDb,
                                    int minSeparationBins) {
    std::vector<SpectralPeak> out;
    if (x.empty() || sampleRate <= 0 || maxPeaks <= 0) return out;
    const int n = pow2Clamp(fftSize, 64, 32768);
    std::vector<std::complex<double>> buf(static_cast<std::size_t>(n));
    double winSum = 0;
    const std::size_t take = std::min<std::size_t>(x.size(), std::size_t(n));
    for (std::size_t i = 0; i < take; ++i) {
        double w = hann(i, std::size_t(n));
        winSum += w;
        buf[i] = double(x[i]) * w;
    }
    if (winSum <= 0) return out;
    fft(buf, false);
    const int half = n / 2;
    std::vector<double> mag(std::size_t(half) + 1);
    double peakMag = 0;
    for (int k = 0; k <= half; ++k) {
        mag[std::size_t(k)] = std::abs(buf[std::size_t(k)]);
        peakMag = std::max(peakMag, mag[std::size_t(k)]);
    }
    if (peakMag <= 1e-12) return out;
    const double thresh = peakMag * std::pow(10.0, thresholdDb / 20.0);
    struct Cand { int bin; double mag; };
    std::vector<Cand> cands;
    for (int k = 1; k < half; ++k) {
        double m = mag[std::size_t(k)];
        if (m >= thresh && m >= mag[std::size_t(k - 1)] &&
            m > mag[std::size_t(k + 1)])
            cands.push_back({k, m});
    }
    std::sort(cands.begin(), cands.end(),
              [](const Cand& a, const Cand& b) { return a.mag > b.mag; });
    std::vector<int> chosen;
    for (const auto& c : cands) {
        if (int(out.size()) >= maxPeaks) break;
        bool tooClose = false;
        for (int b : chosen)
            if (std::abs(b - c.bin) < std::max(1, minSeparationBins))
                tooClose = true;
        if (tooClose) continue;
        chosen.push_back(c.bin);
        // Parabolic interpolation on log magnitude.
        double a = std::log(std::max(mag[std::size_t(c.bin - 1)], 1e-300));
        double b = std::log(std::max(mag[std::size_t(c.bin)], 1e-300));
        double g = std::log(std::max(mag[std::size_t(c.bin + 1)], 1e-300));
        double denom = a - 2 * b + g;
        double delta = denom != 0 ? 0.5 * (a - g) / denom : 0.0;
        delta = std::clamp(delta, -0.5, 0.5);
        double interpMag = std::exp(b - 0.25 * (a - g) * delta);
        SpectralPeak p;
        p.bin = c.bin + delta;
        p.freqHz = p.bin * sampleRate / n;
        // Refine amplitude/phase by evaluating the DTFT at the
        // interpolated frequency: bin phase alone is referenced to the
        // bin frequency and drifts across the frame, which would ruin
        // overlap-add resynthesis. arg(DTFT(f)) is the sine phase at
        // the frame start (negative-frequency leakage aside).
        std::complex<double> dtft(0, 0);
        double wStep = -2 * PI * p.freqHz / sampleRate;
        std::complex<double> rot(std::cos(wStep), std::sin(wStep)), cur(1, 0);
        for (std::size_t i = 0; i < take; ++i) {
            dtft += hann(i, std::size_t(n)) * double(x[i]) * cur;
            cur *= rot;
        }
        (void)interpMag;
        p.magnitude = 2.0 * std::abs(dtft) / winSum;
        p.phaseRad = std::arg(dtft);
        out.push_back(p);
    }
    return out;
}

std::vector<FramePeaks> analyzeFrames(std::span<const float> x, int sampleRate,
                                      int frameSize, int hop,
                                      int maxPeaksPerFrame,
                                      double thresholdDb) {
    std::vector<FramePeaks> out;
    if (x.empty() || sampleRate <= 0) return out;
    frameSize = pow2Clamp(frameSize, 64, 32768);
    hop = std::clamp(hop, 1, frameSize);
    for (std::size_t start = 0; start < x.size(); start += std::size_t(hop)) {
        std::size_t len = std::min<std::size_t>(std::size_t(frameSize),
                                                x.size() - start);
        FramePeaks f;
        f.startSample = start;
        f.peaks = pickPeaks(x.subspan(start, len), sampleRate, frameSize,
                            maxPeaksPerFrame, thresholdDb);
        out.push_back(std::move(f));
        if (start + std::size_t(hop) >= x.size() && len < std::size_t(frameSize))
            break;
    }
    return out;
}

std::vector<PartialTrack> trackPartials(const std::vector<FramePeaks>& frames,
                                        double maxJumpCents, int minFrames) {
    std::vector<PartialTrack> tracks;
    std::vector<int> lastFrame;  // parallel to tracks
    for (std::size_t fi = 0; fi < frames.size(); ++fi) {
        const auto& peaks = frames[fi].peaks;
        std::vector<bool> peakUsed(peaks.size(), false);
        // Candidate (cost, track, peak) assignments, cheapest first.
        struct Cand { double cents; std::size_t track, peak; };
        std::vector<Cand> cands;
        for (std::size_t t = 0; t < tracks.size(); ++t) {
            if (lastFrame[t] != int(fi) - 1 || tracks[t].freqHz.empty())
                continue;
            double last = tracks[t].freqHz.back();
            if (last <= 0) continue;
            for (std::size_t p = 0; p < peaks.size(); ++p) {
                if (peaks[p].freqHz <= 0) continue;
                double cents = std::abs(1200.0 *
                    std::log2(peaks[p].freqHz / last));
                if (cents <= maxJumpCents) cands.push_back({cents, t, p});
            }
        }
        std::sort(cands.begin(), cands.end(),
                  [](const Cand& a, const Cand& b) { return a.cents < b.cents; });
        std::vector<bool> trackUsed(tracks.size(), false);
        for (const auto& c : cands) {
            if (trackUsed[c.track] || peakUsed[c.peak]) continue;
            trackUsed[c.track] = peakUsed[c.peak] = true;
            auto& tr = tracks[c.track];
            tr.frameIndex.push_back(int(fi));
            tr.startSample.push_back(frames[fi].startSample);
            tr.freqHz.push_back(peaks[c.peak].freqHz);
            tr.magnitude.push_back(peaks[c.peak].magnitude);
            tr.phaseRad.push_back(peaks[c.peak].phaseRad);
            lastFrame[c.track] = int(fi);
        }
        for (std::size_t p = 0; p < peaks.size(); ++p) {
            if (peakUsed[p]) continue;
            PartialTrack tr;
            tr.frameIndex.push_back(int(fi));
            tr.startSample.push_back(frames[fi].startSample);
            tr.freqHz.push_back(peaks[p].freqHz);
            tr.magnitude.push_back(peaks[p].magnitude);
            tr.phaseRad.push_back(peaks[p].phaseRad);
            tracks.push_back(std::move(tr));
            lastFrame.push_back(int(fi));
        }
    }
    std::vector<PartialTrack> kept;
    for (auto& tr : tracks) {
        if (int(tr.length()) < std::max(1, minFrames)) continue;
        double sf = 0, sm = 0;
        for (std::size_t i = 0; i < tr.length(); ++i) {
            sf += tr.freqHz[i] * tr.magnitude[i];
            sm += tr.magnitude[i];
        }
        tr.meanMagnitude = tr.length() ? 
            std::accumulate(tr.magnitude.begin(), tr.magnitude.end(), 0.0) /
                double(tr.length()) : 0;
        tr.meanFreqHz = sm > 0 ? sf / sm : 0;
        if (tr.meanFreqHz > 0 && tr.length() > 1) {
            double var = 0;
            for (double f : tr.freqHz) {
                double c = 1200.0 * std::log2(f / tr.meanFreqHz);
                var += c * c;
            }
            tr.freqStdCents = std::sqrt(var / double(tr.length()));
        }
        kept.push_back(std::move(tr));
    }
    std::sort(kept.begin(), kept.end(), [](const PartialTrack& a,
                                           const PartialTrack& b) {
        return a.meanMagnitude > b.meanMagnitude;
    });
    for (std::size_t i = 0; i < kept.size(); ++i) kept[i].id = int(i);
    return kept;
}

std::vector<float> resynthesizePartials(const std::vector<PartialTrack>& tracks,
                                        int sampleRate, std::size_t numSamples,
                                        int frameSize) {
    std::vector<float> out(numSamples, 0.0f);
    if (sampleRate <= 0 || numSamples == 0) return out;
    frameSize = pow2Clamp(frameSize, 64, 32768);
    std::vector<double> acc(numSamples, 0.0), wsum(numSamples, 0.0);
    // Window sum once per distinct frame start (not once per track,
    // which would attenuate by the track count).
    {
        std::vector<std::size_t> starts;
        for (const auto& tr : tracks)
            starts.insert(starts.end(), tr.startSample.begin(),
                          tr.startSample.end());
        std::sort(starts.begin(), starts.end());
        starts.erase(std::unique(starts.begin(), starts.end()),
                     starts.end());
        for (std::size_t start : starts) {
            if (start >= numSamples) continue;
            std::size_t len = std::min<std::size_t>(std::size_t(frameSize),
                                                    numSamples - start);
            for (std::size_t i = 0; i < len; ++i)
                wsum[start + i] += hann(i, std::size_t(frameSize));
        }
    }
    for (const auto& tr : tracks) {
        for (std::size_t o = 0; o < tr.length(); ++o) {
            std::size_t start = tr.startSample[o];
            if (start >= numSamples) continue;
            double w = 2 * PI * tr.freqHz[o] / sampleRate;
            std::size_t len = std::min<std::size_t>(std::size_t(frameSize),
                                                    numSamples - start);
            for (std::size_t i = 0; i < len; ++i) {
                double win = hann(i, std::size_t(frameSize));
                acc[start + i] += win * tr.magnitude[o] *
                    std::cos(w * double(i) + tr.phaseRad[o]);
            }
        }
    }
    for (std::size_t i = 0; i < numSamples; ++i)
        if (wsum[i] > 1e-6) out[i] = float(acc[i] / wsum[i]);
    return out;
}

// ---- LPC -----------------------------------------------------------------

LpcModel lpcAnalyze(std::span<const float> x, int order, double preEmphasis) {
    LpcModel m;
    order = std::clamp(order, 1, 64);
    m.preEmphasis = std::clamp(preEmphasis, 0.0, 0.99);
    m.coeff.assign(std::size_t(order), 0.0);
    m.reflection.assign(std::size_t(order), 0.0);
    m.valid = true;
    m.stable = true;
    if (x.empty()) return m;
    std::vector<double> y(x.size());
    double prev = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        y[i] = double(x[i]) - m.preEmphasis * prev;
        prev = double(x[i]);
    }
    std::vector<double> r(std::size_t(order) + 1, 0.0);
    for (int lag = 0; lag <= order; ++lag) {
        double s = 0;
        for (std::size_t i = std::size_t(lag); i < y.size(); ++i)
            s += y[i] * y[i - std::size_t(lag)];
        r[std::size_t(lag)] = s / double(y.size());
    }
    if (r[0] <= 1e-18) return m;  // silence: zero model
    r[0] *= 1.0 + 1e-7;           // white-noise floor keeps |k| < 1
    std::vector<double> a(std::size_t(order) + 1, 0.0), prevA;
    double err = r[0];
    for (int i = 1; i <= order; ++i) {
        double acc = r[std::size_t(i)];
        for (int j = 1; j < i; ++j)
            acc -= a[std::size_t(j)] * r[std::size_t(i - j)];
        double k = err > 0 ? acc / err : 0.0;
        k = std::clamp(k, -0.999999, 0.999999);
        m.reflection[std::size_t(i - 1)] = k;
        prevA = a;
        a[std::size_t(i)] = k;
        for (int j = 1; j < i; ++j)
            a[std::size_t(j)] = prevA[std::size_t(j)] -
                                k * prevA[std::size_t(i - j)];
        err *= (1.0 - k * k);
        if (err <= 0) { err = 0; break; }
    }
    for (int i = 1; i <= order; ++i)
        m.coeff[std::size_t(i - 1)] = a[std::size_t(i)];
    m.gain = std::sqrt(std::max(err, 0.0));
    m.predictionGainDb = err > 0 ? 10.0 * std::log10(r[0] / err) : 0.0;
    m.stable = std::all_of(m.reflection.begin(), m.reflection.end(),
                           [](double k) { return std::abs(k) < 1.0; });
    return m;
}

std::vector<float> lpcResidual(std::span<const float> x, const LpcModel& m) {
    std::vector<float> out(x.size(), 0.0f);
    if (!m.valid) return out;
    std::vector<double> y(x.size());
    double prev = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        y[i] = double(x[i]) - m.preEmphasis * prev;
        prev = double(x[i]);
    }
    for (std::size_t i = 0; i < y.size(); ++i) {
        double pred = 0;
        for (std::size_t k = 0; k < m.coeff.size() && k < i; ++k)
            pred += m.coeff[k] * y[i - 1 - k];
        out[i] = float(y[i] - pred);
    }
    return out;
}

std::vector<float> lpcSynthesize(std::span<const float> excitation,
                                 const LpcModel& m) {
    std::vector<float> out(excitation.size(), 0.0f);
    if (!m.valid) return out;
    std::vector<double> y(excitation.size(), 0.0);
    for (std::size_t i = 0; i < y.size(); ++i) {
        double v = double(excitation[i]);
        for (std::size_t k = 0; k < m.coeff.size() && k < i; ++k)
            v += m.coeff[k] * y[i - 1 - k];
        y[i] = v;
    }
    double prev = 0;
    for (std::size_t i = 0; i < y.size(); ++i) {
        double v = y[i] + m.preEmphasis * prev;
        out[i] = float(v);
        prev = v;
    }
    return out;
}

std::vector<double> lpcSpectrumDb(const LpcModel& m, int sampleRate,
                                  int points) {
    points = std::clamp(points, 16, 8192);
    std::vector<double> out(std::size_t(points), 0.0);
    if (!m.valid || sampleRate <= 0) return out;
    for (int i = 0; i < points; ++i) {
        double w = PI * double(i) / double(points - 1);  // 0..pi
        std::complex<double> A(1.0, 0.0);
        for (std::size_t k = 0; k < m.coeff.size(); ++k) {
            double ang = -w * double(k + 1);
            A -= m.coeff[k] * std::complex<double>(std::cos(ang), std::sin(ang));
        }
        double mag = 1.0 / std::max(std::abs(A), 1e-12);
        out[std::size_t(i)] = 20.0 * std::log10(mag);
    }
    return out;
}

std::vector<Formant> lpcFormants(const LpcModel& m, int sampleRate,
                                 int maxFormants, double fMinHz,
                                 double fMaxHz) {
    std::vector<Formant> out;
    if (!m.valid || sampleRate <= 0 || maxFormants <= 0) return out;
    const int points = 2048;
    auto spec = lpcSpectrumDb(m, sampleRate, points);
    std::vector<double> sorted = spec;
    std::nth_element(sorted.begin(), sorted.begin() + points / 2, sorted.end());
    double median = sorted[std::size_t(points / 2)];
    auto freqOf = [&](int i) {
        return double(i) / double(points - 1) * sampleRate / 2.0;
    };
    struct Cand { Formant f; };
    std::vector<Cand> cands;
    for (int i = 1; i < points - 1; ++i) {
        double f = freqOf(i);
        if (f < fMinHz || f > std::min(fMaxHz, sampleRate / 2.0)) continue;
        if (!(spec[std::size_t(i)] >= spec[std::size_t(i - 1)] &&
              spec[std::size_t(i)] > spec[std::size_t(i + 1)]))
            continue;
        // -3 dB width around the peak.
        double level = spec[std::size_t(i)] - 3.0;
        int lo = i, hi = i;
        while (lo > 0 && spec[std::size_t(lo)] > level) --lo;
        while (hi < points - 1 && spec[std::size_t(hi)] > level) ++hi;
        Formant fm;
        fm.freqHz = f;
        fm.bandwidthHz = std::max(freqOf(hi) - freqOf(lo), freqOf(1));
        fm.magnitudeDb = spec[std::size_t(i)] - median;
        cands.push_back({fm});
    }
    std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) {
        return a.f.magnitudeDb > b.f.magnitudeDb;
    });
    for (const auto& c : cands) {
        if (int(out.size()) >= maxFormants) break;
        bool close = false;
        for (const auto& o : out)
            if (std::abs(o.freqHz - c.f.freqHz) < 150.0) close = true;
        if (!close) out.push_back(c.f);
    }
    std::sort(out.begin(), out.end(),
              [](const Formant& a, const Formant& b) {
                  return a.freqHz < b.freqHz;
              });
    return out;
}

std::string peaksToJson(const std::vector<SpectralPeak>& peaks) {
    std::string s = "{\"peaks\":[";
    for (std::size_t i = 0; i < peaks.size(); ++i) {
        if (i) s += ",";
        s += "{\"freqHz\":" + num(peaks[i].freqHz) +
             ",\"magnitude\":" + num(peaks[i].magnitude) + "}";
    }
    return s + "]}";
}
std::string tracksToJson(const std::vector<PartialTrack>& tracks) {
    std::string s = "{\"tracks\":[";
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        if (i) s += ",";
        s += "{\"id\":" + std::to_string(tracks[i].id) +
             ",\"meanFreqHz\":" + num(tracks[i].meanFreqHz) +
             ",\"freqStdCents\":" + num(tracks[i].freqStdCents) +
             ",\"meanMagnitude\":" + num(tracks[i].meanMagnitude) +
             ",\"frames\":" + std::to_string(tracks[i].length()) + "}";
    }
    return s + "]}";
}
std::string lpcToJson(const LpcModel& m,
                      const std::vector<Formant>& formants) {
    std::string s = "{\"valid\":" + std::string(m.valid ? "true" : "false") +
        ",\"stable\":" + (m.stable ? "true" : "false") +
        ",\"order\":" + std::to_string(m.order()) +
        ",\"gain\":" + num(m.gain) +
        ",\"predictionGainDb\":" + num(m.predictionGainDb) +
        ",\"formants\":[";
    for (std::size_t i = 0; i < formants.size(); ++i) {
        if (i) s += ",";
        s += "{\"freqHz\":" + num(formants[i].freqHz) +
             ",\"bandwidthHz\":" + num(formants[i].bandwidthHz) +
             ",\"magnitudeDb\":" + num(formants[i].magnitudeDb) + "}";
    }
    return s + "]}";
}
std::string explainModel(const std::vector<PartialTrack>& tracks,
                         const LpcModel& m,
                         const std::vector<Formant>& formants) {
    char b[512];
    std::snprintf(b, sizeof b,
        "%zu partial track(s)%s; LPC order %d, prediction gain %.1f dB, "
        "%s, %zu formant candidate(s)%s. Preview/suggestion only.",
        tracks.size(),
        tracks.empty() ? "" : (", strongest " +
            num(tracks[0].meanFreqHz) + " Hz").c_str(),
        m.order(), m.predictionGainDb, m.stable ? "stable" : "UNSTABLE",
        formants.size(),
        formants.empty() ? "" : (", first " +
            num(formants[0].freqHz) + " Hz").c_str());
    return b;
}

}  // namespace lumen::audio14
