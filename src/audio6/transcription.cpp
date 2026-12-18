#include "lumen/audio6/transcription.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <numeric>
#include <sstream>

namespace lumen::audio6 {
namespace {
constexpr double kPi = 3.14159265358979323846;
double midiFreq(int midi) { return 440.0 * std::pow(2.0, (midi - 69) / 12.0); }
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }

// Goertzel amplitude estimate at one frequency over a pre-windowed frame.
double goertzelAmp(std::span<const double> frame, double freq, int sr) {
    const double w = 2.0 * kPi * freq / sr;
    const double coeff = 2.0 * std::cos(w);
    double s1 = 0, s2 = 0;
    const std::size_t n = frame.size();
    for (std::size_t i = 0; i < n; ++i) {
        const double s = frame[i] + coeff * s1 - s2;
        s2 = s1; s1 = s;
    }
    const double power = s1 * s1 + s2 * s2 - coeff * s1 * s2;
    // Hann coherent gain 0.5: amplitude ~= 4*|X|/N for an on-frequency sine.
    return 4.0 * std::sqrt(std::max(0.0, power)) / double(n);
}
void putVlq(std::vector<std::uint8_t>& out, std::uint32_t v) {
    std::uint8_t buf[5]; int n = 0;
    buf[n++] = std::uint8_t(v & 0x7F); v >>= 7;
    while (v) { buf[n++] = std::uint8_t(0x80 | (v & 0x7F)); v >>= 7; }
    while (n) out.push_back(buf[--n]);
}
} // namespace

std::vector<NoteEvent6> transcribeMono(std::span<const float> mono, int sampleRate,
                                       TranscriptionOptions opt) {
    std::vector<NoteEvent6> out;
    if (sampleRate <= 0 || mono.empty() || opt.frameSize < 256 || opt.hopSize <= 0 ||
        opt.maxMidi < opt.minMidi)
        return out;
    opt.minMidi = std::clamp(opt.minMidi, 0, 127);
    opt.maxMidi = std::clamp(opt.maxMidi, opt.minMidi, 127);
    const int notes = opt.maxMidi - opt.minMidi + 1;
    const std::size_t frame = std::size_t(opt.frameSize);
    const std::size_t hop = std::size_t(opt.hopSize);
    const std::size_t frames = mono.size() >= frame ? (mono.size() - frame) / hop + 1 : 1;

    // scores[frame][note], harmonic-suppressed.
    std::vector<std::vector<double>> scores(frames, std::vector<double>(std::size_t(notes), 0.0));
    std::vector<float> buf(frame, 0.0f);
    std::vector<double> windowed(frame, 0.0), hann(frame, 0.0);
    for (std::size_t i = 0; i < frame; ++i)
        hann[i] = 0.5 - 0.5 * std::cos(2.0 * kPi * double(i) / double(frame));
    double globalMax = 0.0;
    static const double kHarmonicDecay[6] = {0, 0, 0.45, 0.30, 0.20, 0.15};
    for (std::size_t f = 0; f < frames; ++f) {
        std::fill(buf.begin(), buf.end(), 0.0f);
        const std::size_t start = f * hop;
        const std::size_t avail = std::min(frame, mono.size() - std::min(start, mono.size()));
        std::copy_n(mono.begin() + std::ptrdiff_t(std::min(start, mono.size())), avail, buf.begin());
        for (std::size_t i = 0; i < frame; ++i) windowed[i] = double(buf[i]) * hann[i];
        std::vector<double> raw(std::size_t(notes), 0.0);
        for (int i = 0; i < notes; ++i) {
            const double freq = midiFreq(opt.minMidi + i);
            if (freq < sampleRate * 0.48) raw[std::size_t(i)] = goertzelAmp(windowed, freq, sampleRate);
        }
        // Strongest first; a note explained as a harmonic of a stronger lower
        // note is discounted (pure-sine octave chords still survive).
        std::vector<int> order; order.resize(std::size_t(notes));
        std::iota(order.begin(), order.end(), 0);
        std::sort(order.begin(), order.end(),
                  [&](int a, int b) { return raw[std::size_t(a)] > raw[std::size_t(b)]; });
        std::vector<double> adjusted = raw;
        std::vector<int> accepted;
        for (int idx : order) {
            double v = raw[std::size_t(idx)];
            for (int low : accepted) {
                if (low >= idx) continue;
                const double ratio = midiFreq(opt.minMidi + idx) / midiFreq(opt.minMidi + low);
                const int k = int(std::lround(ratio));
                if (k >= 2 && k <= 5 && std::abs(ratio - k) < 0.03)
                    v -= raw[std::size_t(low)] * kHarmonicDecay[k];
            }
            adjusted[std::size_t(idx)] = std::max(0.0, v);
            accepted.push_back(idx);
        }
        // Semitone leakage: a note far weaker than an immediate neighbour is
        // spectral spill from that neighbour, not a separate pitch.
        for (int i = 0; i < notes; ++i) {
            const double left = i > 0 ? raw[std::size_t(i - 1)] : 0.0;
            const double right = i + 1 < notes ? raw[std::size_t(i + 1)] : 0.0;
            if (raw[std::size_t(i)] < 0.92 * std::max(left, right))
                adjusted[std::size_t(i)] = 0.0;
        }
        if (opt.maxPolyphony > 0 && notes > opt.maxPolyphony) {
            int kept = 0;
            std::vector<int> byScore; byScore.resize(std::size_t(notes));
            std::iota(byScore.begin(), byScore.end(), 0);
            std::sort(byScore.begin(), byScore.end(),
                      [&](int a, int b) { return adjusted[std::size_t(a)] > adjusted[std::size_t(b)]; });
            std::vector<char> keep(std::size_t(notes), 0);
            for (int idx : byScore) if (kept++ < opt.maxPolyphony) keep[std::size_t(idx)] = 1;
            for (int i = 0; i < notes; ++i) if (!keep[std::size_t(i)]) adjusted[std::size_t(i)] = 0.0;
        }
        scores[f] = adjusted;
        for (double v : adjusted) globalMax = std::max(globalMax, v);
    }
    if (globalMax <= opt.absoluteFloor) return out;
    const double onThresh = std::max(opt.relativeThreshold * globalMax, opt.absoluteFloor);
    const double offThresh = 0.55 * onThresh;
    const double hopSec = double(hop) / sampleRate;

    for (int i = 0; i < notes; ++i) {
        bool active = false; std::size_t startF = 0; double peak = 0, sum = 0; int cnt = 0;
        auto close = [&](std::size_t endF) {
            NoteEvent6 n;
            n.midi = opt.minMidi + i;
            n.startSec = double(startF) * hopSec;
            n.endSec = double(endF + 1) * hopSec + double(frame) / (2.0 * sampleRate);
            n.velocity01 = clamp01(peak / globalMax);
            n.confidence01 = clamp01(cnt ? (sum / cnt) / (2.0 * onThresh) : 0.0);
            out.push_back(n);
        };
        for (std::size_t f = 0; f < frames; ++f) {
            const double v = scores[f][std::size_t(i)];
            if (!active && v >= onThresh) { active = true; startF = f; peak = v; sum = v; cnt = 1; }
            else if (active) {
                if (v < offThresh) { close(f ? f - 1 : 0); active = false; }
                else { peak = std::max(peak, v); sum += v; ++cnt; }
            }
        }
        if (active) close(frames - 1);
    }
    out = mergeOverlapping(std::move(out), opt.mergeGapSec);
    out.erase(std::remove_if(out.begin(), out.end(),
                             [&](const NoteEvent6& n) { return n.durationSec() < opt.minDurationSec; }),
              out.end());
    std::sort(out.begin(), out.end(), [](const NoteEvent6& a, const NoteEvent6& b) {
        return a.startSec != b.startSec ? a.startSec < b.startSec : a.midi < b.midi;
    });
    return out;
}

std::vector<NoteEvent6> mergeOverlapping(std::vector<NoteEvent6> notes, double gapSec) {
    std::sort(notes.begin(), notes.end(), [](const NoteEvent6& a, const NoteEvent6& b) {
        return a.midi != b.midi ? a.midi < b.midi : a.startSec < b.startSec;
    });
    std::vector<NoteEvent6> out;
    for (const auto& n : notes) {
        if (!out.empty() && out.back().midi == n.midi &&
            n.startSec <= out.back().endSec + std::max(0.0, gapSec)) {
            out.back().endSec = std::max(out.back().endSec, n.endSec);
            out.back().velocity01 = std::max(out.back().velocity01, n.velocity01);
            out.back().confidence01 = std::max(out.back().confidence01, n.confidence01);
        } else out.push_back(n);
    }
    std::sort(out.begin(), out.end(), [](const NoteEvent6& a, const NoteEvent6& b) {
        return a.startSec != b.startSec ? a.startSec < b.startSec : a.midi < b.midi;
    });
    return out;
}

std::vector<NoteEvent6> filterNotes(const std::vector<NoteEvent6>& notes, int minMidi,
                                    int maxMidi, double minDurationSec, double minVelocity01) {
    std::vector<NoteEvent6> out;
    for (const auto& n : notes)
        if (n.midi >= minMidi && n.midi <= maxMidi && n.durationSec() >= minDurationSec &&
            n.velocity01 >= minVelocity01)
            out.push_back(n);
    return out;
}

std::vector<NoteEvent6> transposeNotes(std::vector<NoteEvent6> notes, int semitones) {
    std::vector<NoteEvent6> out;
    for (auto n : notes) {
        n.midi += semitones;
        if (n.midi >= 0 && n.midi <= 127) out.push_back(n);
    }
    return out;
}

std::vector<NoteEvent6> quantizeNotes(std::vector<NoteEvent6> notes, double bpm,
                                      double firstBeatSec, int subdivisionsPerBeat,
                                      double strength01, bool quantizeEnds) {
    if (bpm <= 0 || subdivisionsPerBeat <= 0) return notes;
    const double grid = 60.0 / bpm / subdivisionsPerBeat;
    const double s = clamp01(strength01);
    auto snap = [&](double t) {
        const double q = firstBeatSec + std::round((t - firstBeatSec) / grid) * grid;
        return t + (q - t) * s;
    };
    for (auto& n : notes) {
        n.startSec = snap(n.startSec);
        if (quantizeEnds) n.endSec = std::max(n.startSec + grid * 0.5, snap(n.endSec));
    }
    return notes;
}

NoteStats noteStats(const std::vector<NoteEvent6>& notes, double spanSec) {
    NoteStats st;
    st.count = int(notes.size());
    st.pitchClassHistogram.assign(12, 0);
    if (notes.empty()) return st;
    double minT = notes[0].startSec, maxT = notes[0].endSec, durSum = 0, velSum = 0;
    st.minMidi = st.maxMidi = notes[0].midi;
    std::vector<std::pair<double, int>> events;
    for (const auto& n : notes) {
        st.minMidi = std::min(st.minMidi, n.midi);
        st.maxMidi = std::max(st.maxMidi, n.midi);
        st.pitchClassHistogram[std::size_t(((n.midi % 12) + 12) % 12)]++;
        minT = std::min(minT, n.startSec); maxT = std::max(maxT, n.endSec);
        durSum += std::max(0.0, n.durationSec()); velSum += n.velocity01;
        events.emplace_back(n.startSec, +1); events.emplace_back(n.endSec, -1);
    }
    std::sort(events.begin(), events.end(),
              [](const auto& a, const auto& b) { return a.first != b.first ? a.first < b.first : a.second < b.second; });
    int cur = 0;
    for (const auto& e : events) { cur += e.second; st.maxPolyphony = std::max(st.maxPolyphony, cur); }
    const double span = spanSec > 0 ? spanSec : std::max(1e-9, maxT - minT);
    st.meanPolyphony = durSum / span;
    st.notesPerSecond = st.count / span;
    st.meanDurationSec = durSum / st.count;
    st.meanVelocity01 = velSum / st.count;
    return st;
}

std::string notesToCsv(const std::vector<NoteEvent6>& notes) {
    std::ostringstream os;
    os << "midi,start_sec,end_sec,velocity,confidence\n";
    char buf[160];
    for (const auto& n : notes) {
        std::snprintf(buf, sizeof buf, "%d,%.6f,%.6f,%.4f,%.4f\n", n.midi, n.startSec,
                      n.endSec, n.velocity01, n.confidence01);
        os << buf;
    }
    return os.str();
}

std::vector<NoteEvent6> notesFromCsv(const std::string& csv, std::string* error) {
    std::vector<NoteEvent6> out;
    std::istringstream is(csv);
    std::string line; bool first = true;
    while (std::getline(is, line)) {
        if (line.empty()) continue;
        if (first && line.rfind("midi", 0) == 0) { first = false; continue; }
        first = false;
        NoteEvent6 n; char extra = 0;
        const int got = std::sscanf(line.c_str(), "%d,%lf,%lf,%lf,%lf%c", &n.midi,
                                    &n.startSec, &n.endSec, &n.velocity01, &n.confidence01, &extra);
        if (got < 3 || n.midi < 0 || n.midi > 127 || n.endSec < n.startSec) {
            if (error) *error = "bad CSV line: " + line;
            return {};
        }
        out.push_back(n);
    }
    return out;
}

std::string notesToJson(const std::vector<NoteEvent6>& notes) {
    std::ostringstream os; os << "{\"notes\":[";
    char buf[220];
    for (std::size_t i = 0; i < notes.size(); ++i) {
        const auto& n = notes[i];
        std::snprintf(buf, sizeof buf,
                      "%s{\"midi\":%d,\"start\":%.6f,\"end\":%.6f,\"velocity\":%.4f,\"confidence\":%.4f}",
                      i ? "," : "", n.midi, n.startSec, n.endSec, n.velocity01, n.confidence01);
        os << buf;
    }
    os << "]}";
    return os.str();
}

std::vector<std::uint8_t> writeMidi(const std::vector<NoteEvent6>& notes, double bpm) {
    if (bpm <= 0) return {};
    constexpr int kPpq = 480;
    struct Ev { std::uint32_t tick; bool on; int midi; int vel; };
    std::vector<Ev> evs;
    const double ticksPerSec = bpm / 60.0 * kPpq;
    for (const auto& n : notes) {
        if (n.midi < 0 || n.midi > 127 || n.endSec <= n.startSec) continue;
        const auto on = std::uint32_t(std::max(0.0, n.startSec) * ticksPerSec + 0.5);
        const auto off = std::max(on + 1, std::uint32_t(std::max(0.0, n.endSec) * ticksPerSec + 0.5));
        evs.push_back({on, true, n.midi, std::clamp(int(n.velocity01 * 127 + 0.5), 1, 127)});
        evs.push_back({off, false, n.midi, 0});
    }
    std::sort(evs.begin(), evs.end(), [](const Ev& a, const Ev& b) {
        return a.tick != b.tick ? a.tick < b.tick : a.on < b.on; // offs before ons
    });
    std::vector<std::uint8_t> track;
    const std::uint32_t mpq = std::uint32_t(60000000.0 / bpm + 0.5);
    track.insert(track.end(), {0x00, 0xFF, 0x51, 0x03, std::uint8_t(mpq >> 16),
                               std::uint8_t(mpq >> 8), std::uint8_t(mpq)});
    std::uint32_t last = 0;
    for (const auto& e : evs) {
        putVlq(track, e.tick - last); last = e.tick;
        track.push_back(std::uint8_t(e.on ? 0x90 : 0x80));
        track.push_back(std::uint8_t(e.midi));
        track.push_back(std::uint8_t(e.vel));
    }
    track.insert(track.end(), {0x00, 0xFF, 0x2F, 0x00});
    std::vector<std::uint8_t> out = {'M','T','h','d',0,0,0,6,0,0,0,1,
                                     std::uint8_t(kPpq >> 8), std::uint8_t(kPpq),
                                     'M','T','r','k',
                                     std::uint8_t(track.size() >> 24), std::uint8_t(track.size() >> 16),
                                     std::uint8_t(track.size() >> 8), std::uint8_t(track.size())};
    out.insert(out.end(), track.begin(), track.end());
    return out;
}

std::vector<NoteEvent6> parseMidi(std::span<const std::uint8_t> b, std::string* error) {
    auto fail = [&](const char* msg) { if (error) *error = msg; return std::vector<NoteEvent6>{}; };
    if (b.size() < 14 || std::string(reinterpret_cast<const char*>(b.data()), 4) != "MThd")
        return fail("not a Standard MIDI File");
    auto u16 = [&](std::size_t i) { return (int(b[i]) << 8) | b[i + 1]; };
    auto u32 = [&](std::size_t i) {
        return (std::uint32_t(b[i]) << 24) | (std::uint32_t(b[i+1]) << 16) |
               (std::uint32_t(b[i+2]) << 8) | b[i+3];
    };
    const int ppq = u16(12) & 0x7FFF;
    if (ppq <= 0) return fail("SMPTE division unsupported");
    double secPerTick = 0.5 / ppq; // 120 BPM default
    std::map<int, std::pair<double, double>> open; // midi -> (startSec, vel01)
    std::vector<NoteEvent6> out;
    std::size_t pos = 14;
    while (pos + 8 <= b.size()) {
        const std::string id(reinterpret_cast<const char*>(b.data() + pos), 4);
        const std::uint32_t len = u32(pos + 4);
        pos += 8;
        const std::size_t end = std::min(b.size(), pos + len);
        if (id != "MTrk") { pos = end; continue; }
        std::uint64_t tick = 0; std::uint8_t status = 0;
        std::size_t i = pos;
        auto readVlq = [&]() -> std::uint32_t {
            std::uint32_t v = 0;
            while (i < end) { const std::uint8_t c = b[i++]; v = (v << 7) | (c & 0x7F); if (!(c & 0x80)) break; }
            return v;
        };
        while (i < end) {
            tick += readVlq();
            if (i >= end) break;
            if (b[i] & 0x80) status = b[i++];
            if (status == 0xFF) {
                const std::uint8_t type = i < end ? b[i++] : 0;
                const std::uint32_t mlen = readVlq();
                if (type == 0x51 && mlen == 3 && i + 3 <= end) {
                    const std::uint32_t mpq = (std::uint32_t(b[i]) << 16) |
                                              (std::uint32_t(b[i+1]) << 8) | b[i+2];
                    if (mpq) secPerTick = double(mpq) / 1e6 / ppq;
                }
                i = std::min(end, i + mlen);
            } else if (status == 0xF0 || status == 0xF7) {
                i = std::min(end, i + readVlq());
            } else {
                const int hi = status & 0xF0;
                const int dataBytes = (hi == 0xC0 || hi == 0xD0) ? 1 : 2;
                if (i + std::size_t(dataBytes) > end) break;
                const int d1 = b[i], d2 = dataBytes > 1 ? b[i + 1] : 0;
                i += std::size_t(dataBytes);
                const double t = double(tick) * secPerTick;
                if (hi == 0x90 && d2 > 0) open[d1] = {t, d2 / 127.0};
                else if (hi == 0x80 || (hi == 0x90 && d2 == 0)) {
                    auto it = open.find(d1);
                    if (it != open.end()) {
                        out.push_back({d1, it->second.first, t, it->second.second, 1.0, 0.0});
                        open.erase(it);
                    }
                }
            }
        }
        pos = end;
    }
    std::sort(out.begin(), out.end(), [](const NoteEvent6& a, const NoteEvent6& b2) {
        return a.startSec != b2.startSec ? a.startSec < b2.startSec : a.midi < b2.midi;
    });
    return out;
}

std::string explainTranscription(const std::vector<NoteEvent6>& notes) {
    if (notes.empty()) return "No notes detected (silence or below threshold).";
    const auto st = noteStats(notes);
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "%d notes, MIDI %d..%d, max polyphony %d, %.2f notes/s, mean duration %.2f s.",
                  st.count, st.minMidi, st.maxMidi, st.maxPolyphony, st.notesPerSecond,
                  st.meanDurationSec);
    return buf;
}

} // namespace lumen::audio6
