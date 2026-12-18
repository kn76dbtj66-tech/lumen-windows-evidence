#include "lumen/audio/audio_intelligence.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>

namespace lumen::audio {
namespace { constexpr double kPi = 3.14159265358979323846;
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); } }

bool isPowerOfTwo(std::size_t n) { return n && (n & (n - 1)) == 0; }

RingBuffer::RingBuffer(std::size_t cap) {
    std::size_t c = 1; while (c < cap) c <<= 1;
    buf_.assign(c, 0.0f);
}
void RingBuffer::write(std::span<const float> s) {
    const std::size_t mask = buf_.size() - 1;
    for (float v : s) buf_[static_cast<std::size_t>(total_++) & mask] = v;
}
bool RingBuffer::readAbsolute(std::uint64_t start, std::span<float> out) const {
    if (start + out.size() > total_) return false;
    if (total_ - start > buf_.size()) return false;  // overwritten
    const std::size_t mask = buf_.size() - 1;
    for (std::size_t i = 0; i < out.size(); ++i)
        out[i] = buf_[static_cast<std::size_t>(start + i) & mask];
    return true;
}
void RingBuffer::clear() { std::fill(buf_.begin(), buf_.end(), 0.0f); total_ = 0; }

bool fftRadix2(std::vector<std::complex<double>>& x) {
    const std::size_t n = x.size();
    if (!isPowerOfTwo(n)) return false;
    for (std::size_t i = 1, j = 0; i < n; ++i) {          // bit reversal
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(x[i], x[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        double ang = -2 * kPi / static_cast<double>(len);
        std::complex<double> wlen(std::cos(ang), std::sin(ang));
        for (std::size_t i = 0; i < n; i += len) {
            std::complex<double> w(1, 0);
            for (std::size_t j = 0; j < len / 2; ++j) {
                auto u = x[i + j], v = x[i + j + len / 2] * w;
                x[i + j] = u + v; x[i + j + len / 2] = u - v; w *= wlen;
            }
        }
    }
    return true;
}

std::vector<double> hannWindow(std::size_t n) {
    std::vector<double> w(n);
    if (n < 2) { if (n) w[0] = 1; return w; }
    for (std::size_t i = 0; i < n; ++i)
        w[i] = 0.5 - 0.5 * std::cos(2 * kPi * static_cast<double>(i) / (n - 1));
    return w;
}

const char* toString(Section s) {
    switch (s) {
        case Section::Intro: return "intro"; case Section::Build: return "build";
        case Section::Drop: return "drop"; case Section::Breakdown: return "breakdown";
        case Section::Outro: return "outro"; default: return "unknown";
    }
}

AudioIntelligence::AudioIntelligence(AudioConfig cfg) : cfg_(cfg) {
    if (!isPowerOfTwo(cfg_.fftSize)) cfg_.fftSize = 2048;
    window_ = hannWindow(cfg_.fftSize);
}
void AudioIntelligence::reset() {
    ring_.clear(); nextFrameStart_ = 0; prevSpectrum_.clear();
    fluxHistory_.clear(); onsetEnvelope_.clear(); history_.clear();
    framesSinceOnset_ = 1000000; onsets_ = 0; lastOnsetTime_ = -1;
    lastFrameTime_ = 0; bpm_ = bpmConf_ = 0; frameIndex_ = 0; peakRmsSeen_ = 0;
}
void AudioIntelligence::pushSamples(std::span<const float> s) { ring_.write(s); }

std::vector<AnalysisFrame> AudioIntelligence::processAvailable() {
    std::vector<AnalysisFrame> out;
    while (nextFrameStart_ + cfg_.fftSize <= ring_.totalWritten()) {
        // If producer outran the ring, skip to the oldest readable frame.
        if (ring_.totalWritten() - nextFrameStart_ > ring_.capacity())
            nextFrameStart_ = ring_.totalWritten() - ring_.capacity();
        out.push_back(analyseWindow(nextFrameStart_));
        nextFrameStart_ += cfg_.hopSize;
    }
    return out;
}
AnalysisFrame AudioIntelligence::processBlock(std::span<const float> s) {
    pushSamples(s);
    auto frames = processAvailable();
    return frames.empty() ? AnalysisFrame{} : frames.back();
}

AnalysisFrame AudioIntelligence::analyseWindow(std::uint64_t start) {
    AnalysisFrame f;
    std::vector<float> raw(cfg_.fftSize);
    if (!ring_.readAbsolute(start, raw)) return f;
    f.timeSec = (static_cast<double>(start) + cfg_.fftSize / 2.0) / cfg_.sampleRate;
    double sumSq = 0;
    std::vector<std::complex<double>> x(cfg_.fftSize);
    for (std::size_t i = 0; i < cfg_.fftSize; ++i) {
        sumSq += double(raw[i]) * raw[i];
        f.peak = std::max(f.peak, std::abs(double(raw[i])));
        x[i] = raw[i] * window_[i];
    }
    f.rms = std::sqrt(sumSq / cfg_.fftSize);
    f.energy = f.rms * f.rms;
    f.silence = f.rms < cfg_.silenceRmsThreshold;
    peakRmsSeen_ = std::max(peakRmsSeen_, f.rms);

    fftRadix2(x);
    const std::size_t bins = cfg_.fftSize / 2;
    f.spectrum.resize(bins);
    double bestMag = 0; std::size_t bestBin = 0;
    // Hann coherent gain 0.5: full-scale sine peaks at fftSize/4.
    for (std::size_t i = 0; i < bins; ++i) {
        f.spectrum[i] = std::abs(x[i]) / (cfg_.fftSize / 4.0);
        if (i > 0 && f.spectrum[i] > bestMag) { bestMag = f.spectrum[i]; bestBin = i; }
    }
    f.dominantFreqHz = bestBin * double(cfg_.sampleRate) / cfg_.fftSize;

    auto band = [&](double lo, double hi) {
        std::size_t a = std::size_t(lo * cfg_.fftSize / cfg_.sampleRate);
        std::size_t b = std::min(bins, std::size_t(hi * cfg_.fftSize / cfg_.sampleRate));
        double e = 0; for (std::size_t i = a; i < b; ++i) e += f.spectrum[i] * f.spectrum[i];
        return e;
    };
    f.bands.sub = band(20, 60); f.bands.bass = band(60, 250);
    f.bands.lowMid = band(250, 500); f.bands.mid = band(500, 2000);
    f.bands.highMid = band(2000, 6000); f.bands.high = band(6000, 20000);

    // Spectral flux (positive magnitude increases only).
    if (prevSpectrum_.size() == bins) {
        double flux = 0;
        for (std::size_t i = 0; i < bins; ++i)
            flux += std::max(0.0, f.spectrum[i] - prevSpectrum_[i]);
        f.spectralFlux = flux / bins * 100.0;  // scaled to a handy range
    }
    prevSpectrum_ = f.spectrum;

    // Onset: flux above adaptive threshold (mean + 1.5 sigma of ~1 s history),
    // with a ~90 ms refractory period.
    ++framesSinceOnset_;
    if (fluxHistory_.size() >= 20 && !f.silence) {
        double mean = std::accumulate(fluxHistory_.begin(), fluxHistory_.end(), 0.0) / fluxHistory_.size();
        double var = 0; for (double v : fluxHistory_) var += (v - mean) * (v - mean);
        double sd = std::sqrt(var / fluxHistory_.size());
        double thr = mean + 1.5 * sd + 1e-4;
        std::size_t refractory = std::max<std::size_t>(1, std::size_t(0.09 * cfg_.sampleRate / cfg_.hopSize));
        if (f.spectralFlux > thr && framesSinceOnset_ >= refractory) {
            f.onset = true;
            f.onsetStrength = clamp01((f.spectralFlux - thr) / (thr + 0.05));
            framesSinceOnset_ = 0; ++onsets_; lastOnsetTime_ = f.timeSec;
        }
    }
    fluxHistory_.push_back(f.spectralFlux);
    if (fluxHistory_.size() > 86) fluxHistory_.pop_front();
    onsetEnvelope_.push_back(f.spectralFlux);
    if (onsetEnvelope_.size() > 1200) onsetEnvelope_.pop_front();

    history_.push_back({f.timeSec, f.rms, f.bands.bassRatio(), f.onset});
    while (!history_.empty() && f.timeSec - history_.front().t > 12.0) history_.pop_front();
    lastFrameTime_ = f.timeSec;
    if (++frameIndex_ % 10 == 0) updateBpm();
    f.bpm = bpm_; f.bpmConfidence = bpmConf_; f.beatPhase = beatPhaseAt(f.timeSec);
    return f;
}

void AudioIntelligence::updateBpm() {
    const double fps = double(cfg_.sampleRate) / cfg_.hopSize;
    const std::size_t n = onsetEnvelope_.size();
    if (n < 256 || onsets_ < 4) return;  // need ~3 s and some onsets
    std::vector<double> x(onsetEnvelope_.begin(), onsetEnvelope_.end());
    double mean = std::accumulate(x.begin(), x.end(), 0.0) / n;
    double energy = 0;
    for (double& v : x) { v -= mean; energy += v * v; }
    if (energy <= 1e-12) { bpmConf_ = 0; return; }
    std::size_t lagMin = std::max<std::size_t>(2, std::size_t(fps * 60.0 / cfg_.maxBpm));
    std::size_t lagMax = std::min(n / 2, std::size_t(fps * 60.0 / cfg_.minBpm));
    double bestScore = -1, bestCorr = 0; std::size_t bestLag = 0;
    std::vector<double> corr(lagMax + 2, 0);
    for (std::size_t lag = lagMin; lag <= lagMax; ++lag) {
        double s = 0; for (std::size_t i = 0; i + lag < n; ++i) s += x[i] * x[i + lag];
        corr[lag] = s / energy;
        double bpm = 60.0 * fps / lag;
        // Mild log-tempo prior centred at 120 BPM suppresses octave errors.
        double prior = std::exp(-0.5 * std::pow(std::log2(bpm / 120.0) / 0.7, 2));
        double score = corr[lag] * prior;
        if (score > bestScore) { bestScore = score; bestCorr = corr[lag]; bestLag = lag; }
    }
    if (!bestLag) return;
    // Parabolic interpolation for sub-hop period resolution.
    double shift = 0;
    if (bestLag > lagMin && bestLag < lagMax) {
        double a = corr[bestLag - 1], b = corr[bestLag], c = corr[bestLag + 1];
        double d = a - 2 * b + c;
        if (std::abs(d) > 1e-12) shift = std::clamp(0.5 * (a - c) / d, -0.5, 0.5);
    }
    bpm_ = 60.0 * fps / (bestLag + shift);
    bpmConf_ = clamp01(bestCorr * 1.6);  // periodic click trains correlate ~0.6+
}

double AudioIntelligence::beatPhaseAt(double t) const {
    if (bpm_ <= 0) return 0;
    double period = 60.0 / bpm_;
    double ref = lastOnsetTime_ >= 0 ? lastOnsetTime_ : 0;
    double ph = std::fmod(t - ref, period) / period;
    return ph < 0 ? ph + 1 : ph;
}

SectionEstimate AudioIntelligence::estimateSection() const {
    SectionEstimate out;
    if (history_.empty()) { out.provenance = "no audio analysed yet"; return out; }
    // Recent 4 s window (or whatever exists).
    double tEnd = history_.back().t;
    std::vector<Hist> w;
    for (auto& h : history_) if (tEnd - h.t <= 4.0) w.push_back(h);
    double avgRms = 0, avgBass = 0; int onsetN = 0;
    for (auto& h : w) { avgRms += h.rms; avgBass += h.bassRatio; onsetN += h.onset; }
    avgRms /= w.size(); avgBass /= w.size();
    double dur = std::max(0.1, w.back().t - w.front().t);
    double onsetDensity = onsetN / dur;
    double rel = peakRmsSeen_ > 0 ? avgRms / peakRmsSeen_ : 0;
    std::size_t half = w.size() / 2;
    double first = 0, second = 0;
    for (std::size_t i = 0; i < w.size(); ++i) (i < half ? first : second) += w[i].rms;
    if (half) { first /= half; second /= (w.size() - half); }
    double trend = first > 1e-6 ? (second - first) / first : 0;

    char buf[256];
    std::snprintf(buf, sizeof buf,
        "rule-based heuristic: relEnergy=%.2f bassRatio=%.2f onsets/s=%.2f trend=%+.2f elapsed=%.1fs peakRms=%.3f",
        rel, avgBass, onsetDensity, trend, tEnd, peakRmsSeen_);
    out.provenance = buf;

    if (avgRms < cfg_.silenceRmsThreshold) {
        if (peakRmsSeen_ > 0.1 && tEnd > 20) { out.section = Section::Outro; out.confidence = 0.6; }
        else { out.section = Section::Intro; out.confidence = 0.8; }
    } else if (rel > 0.55 && avgBass > 0.30 && onsetDensity > 0.8) {
        out.section = Section::Drop; out.confidence = clamp01(0.5 + 0.5 * rel);
    } else if (trend > 0.30 && rel > 0.15 && rel < 0.85) {
        out.section = Section::Build; out.confidence = 0.65;
    } else if (trend < -0.30 && rel < 0.45 && peakRmsSeen_ > 0.1 && tEnd > 20) {
        out.section = Section::Outro; out.confidence = 0.6;
    } else if (rel < 0.40 && avgBass < 0.25) {
        out.section = tEnd < 15 ? Section::Intro : Section::Breakdown;
        out.confidence = 0.6;
    } else if (rel >= 0.55) {
        out.section = Section::Drop; out.confidence = 0.5;
    } else {
        out.section = Section::Build; out.confidence = 0.4;
    }
    return out;
}

} // namespace lumen::audio
