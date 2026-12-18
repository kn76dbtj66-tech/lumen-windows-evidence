// LUMEN audio9 — synthesis preview (oscillators/ADSR/score/FM/pluck/
// wavetable/metronome). Buffers only; nothing is played out.
#include "lumen/audio9/synth.hpp"
#include <algorithm>
#include <cmath>

namespace lumen::audio9 {
namespace {
constexpr double PI = 3.14159265358979323846;
double polyBlep(double t, double dt) {
    if (dt <= 0) return 0.0;
    if (t < dt) { t /= dt; return t + t - t * t - 1.0; }
    if (t > 1.0 - dt) { t = (t - 1.0) / dt; return t * t + t + t + 1.0; }
    return 0.0;
}
} // namespace

double oscillatorSample(Waveform w, double phase, double phaseInc,
                        std::uint32_t& rngState) {
    double t = phase - std::floor(phase);
    switch (w) {
    case Waveform::Sine: return std::sin(2.0 * PI * t);
    case Waveform::Saw: return 2.0 * t - 1.0 - polyBlep(t, phaseInc);
    case Waveform::Square: {
        double v = t < 0.5 ? 1.0 : -1.0;
        v += polyBlep(t, phaseInc);
        double t2 = t + 0.5;
        if (t2 >= 1.0) t2 -= 1.0;
        v -= polyBlep(t2, phaseInc);
        return v;
    }
    case Waveform::Triangle:
        return t < 0.5 ? 4.0 * t - 1.0 : 3.0 - 4.0 * t;
    case Waveform::Noise:
        rngState = rngState * 1664525u + 1013904223u;
        return double(rngState >> 8) / 8388608.0 - 1.0;
    }
    return 0.0;
}

double adsrValue(const Adsr& e, double tSec, double gateSec) {
    if (tSec < 0) return 0.0;
    double sustain = std::clamp(e.sustain01, 0.0, 1.0);
    if (tSec < gateSec) {
        if (e.attackSec > 0 && tSec < e.attackSec) return tSec / e.attackSec;
        double td = tSec - e.attackSec;
        if (e.decaySec > 0 && td < e.decaySec)
            return 1.0 - (1.0 - sustain) * (td / e.decaySec);
        return sustain;
    }
    double levelAtGate;
    if (gateSec < e.attackSec && e.attackSec > 0)
        levelAtGate = gateSec / e.attackSec;
    else if (gateSec - e.attackSec < e.decaySec && e.decaySec > 0)
        levelAtGate = 1.0 - (1.0 - sustain) * ((gateSec - e.attackSec) / e.decaySec);
    else
        levelAtGate = sustain;
    double tr = tSec - gateSec;
    if (e.releaseSec <= 0 || tr >= e.releaseSec) return 0.0;
    return levelAtGate * (1.0 - tr / e.releaseSec);
}
double adsrTotalSec(const Adsr& e, double gateSec) {
    return gateSec + std::max(0.0, e.releaseSec);
}
double midiToHz(double midiNote, double a4Hz) {
    return a4Hz * std::pow(2.0, (midiNote - 69.0) / 12.0);
}

std::vector<float> renderScore(const std::vector<NoteEvent9>& notes,
                               const SynthParams& params, int sampleRate,
                               double durationSec) {
    std::vector<float> out;
    if (sampleRate <= 0) return out;
    double total = durationSec;
    if (total <= 0) {
        for (auto& n : notes)
            total = std::max(total, n.startSec + adsrTotalSec(params.adsr, n.gateSec));
    }
    if (total <= 0) return out;
    std::vector<double> mix(std::size_t(total * sampleRate), 0.0);
    double detune = std::pow(2.0, params.detuneCents / 1200.0);
    for (std::size_t ni = 0; ni < notes.size(); ++ni) {
        const auto& note = notes[ni];
        double hz = midiToHz(note.midi) * detune;
        double inc = hz / sampleRate;
        std::size_t begin = std::size_t(std::max(0.0, note.startSec) * sampleRate);
        std::size_t len = std::size_t(adsrTotalSec(params.adsr, note.gateSec) * sampleRate);
        std::uint32_t rng = params.seed + std::uint32_t(ni) * 2654435761u;
        double phase = 0.0, lpState = 0.0;
        double lpAlpha = params.lowpassHz > 0
            ? 1.0 - std::exp(-2.0 * PI * params.lowpassHz / sampleRate) : 1.0;
        for (std::size_t i = 0; i < len && begin + i < mix.size(); ++i) {
            double t = double(i) / sampleRate;
            double v = oscillatorSample(params.waveform, phase, inc, rng);
            phase += inc;
            if (params.lowpassHz > 0) {
                lpState += lpAlpha * (v - lpState);
                v = lpState;
            }
            mix[begin + i] += v * adsrValue(params.adsr, t, note.gateSec) *
                              std::clamp(note.velocity01, 0.0, 1.0);
        }
    }
    out.resize(mix.size());
    for (std::size_t i = 0; i < mix.size(); ++i) {
        double v = mix[i] * params.masterGain;
        if (params.softClip) v = std::tanh(v);
        out[i] = float(std::clamp(v, -1.0, 1.0));
    }
    return out;
}

std::vector<float> renderFm(const FmParams& p, int sampleRate) {
    std::vector<float> out;
    if (sampleRate <= 0 || p.durationSec <= 0 || p.carrierHz <= 0) return out;
    std::size_t n = std::size_t(p.durationSec * sampleRate);
    out.assign(n, 0.0f);
    double gate = std::max(0.0, p.durationSec - p.adsr.releaseSec);
    double modHz = p.carrierHz * std::max(0.0, p.modRatio);
    for (std::size_t i = 0; i < n; ++i) {
        double t = double(i) / sampleRate;
        double frac = p.durationSec > 0 ? t / p.durationSec : 1.0;
        double index = p.indexStart + (p.indexEnd - p.indexStart) * frac;
        double v = std::sin(2.0 * PI * p.carrierHz * t +
                            index * std::sin(2.0 * PI * modHz * t));
        out[i] = float(std::clamp(p.amplitude * adsrValue(p.adsr, t, gate) * v,
                                  -1.0, 1.0));
    }
    return out;
}

std::vector<float> renderPluck(double hz, double durationSec, int sampleRate,
                               double decay01, double brightness01,
                               std::uint32_t seed) {
    std::vector<float> out;
    if (sampleRate <= 0 || durationSec <= 0 || hz <= 20.0 || hz >= sampleRate / 2.0)
        return out;
    std::size_t n = std::size_t(durationSec * sampleRate);
    out.assign(n, 0.0f);
    std::size_t period = std::max<std::size_t>(2, std::size_t(sampleRate / hz));
    std::vector<double> line(period);
    std::uint32_t rng = seed ? seed : 1;
    for (auto& v : line) {
        rng = rng * 1664525u + 1013904223u;
        v = double(rng >> 8) / 8388608.0 - 1.0;
    }
    double gain = std::clamp(decay01, 0.5, 0.9995);
    double bright = std::clamp(brightness01, 0.0, 1.0);
    std::size_t idx = 0;
    for (std::size_t i = 0; i < n; ++i) {
        double cur = line[idx];
        double nxt = line[(idx + 1) % period];
        // Blend: bright=1 keeps the sample, bright=0 averages (darker).
        double filtered = bright * cur + (1.0 - bright) * 0.5 * (cur + nxt);
        line[idx] = gain * filtered;
        out[i] = float(std::clamp(cur * 0.8, -1.0, 1.0));
        idx = (idx + 1) % period;
    }
    return out;
}

std::vector<float> buildWavetable(const std::vector<double>& harmonicAmps,
                                  int tableSize) {
    std::vector<float> table;
    if (harmonicAmps.empty() || tableSize < 16) return table;
    table.assign(std::size_t(tableSize), 0.0f);
    double peak = 0.0;
    for (int i = 0; i < tableSize; ++i) {
        double v = 0.0;
        for (std::size_t h = 0; h < harmonicAmps.size(); ++h)
            v += harmonicAmps[h] *
                 std::sin(2.0 * PI * double(h + 1) * i / tableSize);
        table[std::size_t(i)] = float(v);
        peak = std::max(peak, std::abs(v));
    }
    if (peak > 0)
        for (auto& v : table) v = float(v / peak);
    return table;
}

std::vector<float> renderWavetable(const std::vector<float>& table, double hz,
                                   double gateSec, const Adsr& adsr,
                                   int sampleRate, double amplitude) {
    std::vector<float> out;
    if (table.size() < 16 || sampleRate <= 0 || hz <= 0) return out;
    std::size_t n = std::size_t(adsrTotalSec(adsr, gateSec) * sampleRate);
    out.assign(n, 0.0f);
    double phase = 0.0, inc = hz / sampleRate;
    for (std::size_t i = 0; i < n; ++i) {
        double pos = (phase - std::floor(phase)) * double(table.size());
        std::size_t i0 = std::size_t(pos) % table.size();
        std::size_t i1 = (i0 + 1) % table.size();
        double f = pos - std::floor(pos);
        double v = table[i0] * (1.0 - f) + table[i1] * f;
        out[i] = float(std::clamp(amplitude * adsrValue(adsr, double(i) / sampleRate,
                                                        gateSec) * v, -1.0, 1.0));
        phase += inc;
    }
    return out;
}

double metronomeDurationSec(double bpm, int beatsPerBar, int bars) {
    if (bpm <= 0 || beatsPerBar <= 0 || bars <= 0) return 0.0;
    return 60.0 / bpm * beatsPerBar * bars;
}

std::vector<float> renderMetronome(double bpm, int beatsPerBar, int bars,
                                   int sampleRate, int subdivisions,
                                   double accentHz, double clickHz) {
    std::vector<float> out;
    double dur = metronomeDurationSec(bpm, beatsPerBar, bars);
    if (dur <= 0 || sampleRate <= 0) return out;
    out.assign(std::size_t(dur * sampleRate), 0.0f);
    double beatSec = 60.0 / bpm;
    int subs = std::max(1, subdivisions);
    int totalBeats = beatsPerBar * bars;
    auto click = [&](double startSec, double hz, double amp) {
        std::size_t begin = std::size_t(startSec * sampleRate);
        std::size_t len = std::size_t(0.03 * sampleRate);
        for (std::size_t i = 0; i < len && begin + i < out.size(); ++i) {
            double t = double(i) / sampleRate;
            double env = std::exp(-t / 0.008);
            out[begin + i] = float(std::clamp(
                out[begin + i] + amp * env * std::sin(2.0 * PI * hz * t), -1.0, 1.0));
        }
    };
    for (int b = 0; b < totalBeats; ++b) {
        bool accent = (b % beatsPerBar) == 0;
        click(b * beatSec, accent ? accentHz : clickHz, accent ? 0.9 : 0.6);
        for (int s = 1; s < subs; ++s)
            click((b + double(s) / subs) * beatSec, clickHz * 0.75, 0.3);
    }
    return out;
}

} // namespace lumen::audio9
