// LUMEN audio6 tests: fully synthetic. Standalone build:
//   g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/audio6/*.cpp
//       tests/audio6/main.cpp -o /tmp/audio6_tests
#include "lumen/audio6/audio6.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace lumen::audio6;
static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { if (cond) { ++g_pass; } else { ++g_fail; \
    std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); } } while (0)
static bool near(double a, double b, double tol) { return std::abs(a - b) <= tol; }
static const double PI = 3.141592653589793;
static std::uint32_t g_rng = 777;
static double noise() {
    g_rng = g_rng * 1664525u + 1013904223u;
    return double(g_rng >> 8) / 8388608.0 - 1.0;
}
static double midiHz(int m) { return 440.0 * std::pow(2.0, (m - 69) / 12.0); }
static void addNote(std::vector<float>& x, int sr, int midi, double start, double dur,
                    double amp = 0.6) {
    const std::size_t s = std::size_t(start * sr), e = std::min(x.size(), std::size_t((start + dur) * sr));
    for (std::size_t i = s; i < e; ++i) {
        const double t = double(i - s) / sr;
        const double env = std::min(1.0, std::min(t, dur - t) / 0.02 + 0.2);
        x[i] += float(amp * env * std::sin(2 * PI * midiHz(midi) * double(i) / sr));
    }
}
static bool hasNote(const std::vector<NoteEvent6>& notes, int midi, double nearStart, double tol = 0.15) {
    for (const auto& n : notes)
        if (n.midi == midi && std::abs(n.startSec - nearStart) <= tol) return true;
    return false;
}

int main() {
    const auto t0 = std::chrono::steady_clock::now();
    const int sr = 44100;

    // ---- transcription -------------------------------------------------------
    {
        std::vector<float> sig(std::size_t(2.0 * sr), 0.0f);
        addNote(sig, sr, 60, 0.1, 0.4);           // C4
        addNote(sig, sr, 64, 0.6, 0.4);           // E4
        addNote(sig, sr, 67, 1.1, 0.4);           // G4
        auto notes = transcribeMono(sig, sr);
        CHECK(hasNote(notes, 60, 0.1), "melody C4 found");
        CHECK(hasNote(notes, 64, 0.6), "melody E4 found");
        CHECK(hasNote(notes, 67, 1.1), "melody G4 found");
        CHECK(notes.size() <= 6, "melody not flooded with harmonics");
        for (const auto& n : notes) CHECK(n.endSec > n.startSec, "note duration positive");

        std::vector<float> chord(std::size_t(1.2 * sr), 0.0f);
        addNote(chord, sr, 60, 0.1, 0.8, 0.4);
        addNote(chord, sr, 64, 0.1, 0.8, 0.4);
        addNote(chord, sr, 67, 0.1, 0.8, 0.4);
        auto cn = transcribeMono(chord, sr);
        CHECK(hasNote(cn, 60, 0.1) && hasNote(cn, 64, 0.1) && hasNote(cn, 67, 0.1),
              "triad all three notes");
        CHECK(noteStats(cn).maxPolyphony >= 3, "polyphony counted");

        std::vector<float> silence(std::size_t(sr), 0.0f);
        CHECK(transcribeMono(silence, sr).empty(), "silence => no notes");
        CHECK(transcribeMono({}, sr).empty(), "empty => no notes");
        CHECK(transcribeMono(sig, 0).empty(), "bad sr => no notes");

        // Harmonic-rich tone should not spawn a full octave ghost at strength.
        std::vector<float> rich(std::size_t(1.0 * sr), 0.0f);
        addNote(rich, sr, 57, 0.1, 0.7, 0.6);
        addNote(rich, sr, 69, 0.1, 0.7, 0.25);    // 2nd harmonic level
        addNote(rich, sr, 76, 0.1, 0.7, 0.12);    // ~3rd harmonic
        auto rn = transcribeMono(rich, sr);
        CHECK(hasNote(rn, 57, 0.1), "rich tone fundamental");
        bool ghostStrong = false;
        for (const auto& n : rn) if (n.midi == 76 && n.velocity01 > 0.5) ghostStrong = true;
        CHECK(!ghostStrong, "harmonic ghost suppressed");
    }
    // ---- note utilities / interchange ---------------------------------------
    {
        std::vector<NoteEvent6> notes = {{60, 0.02, 0.48, 0.9, 1, 0},
                                         {60, 0.50, 0.90, 0.8, 1, 0},
                                         {64, 0.51, 0.99, 0.7, 1, 0},
                                         {40, 0.0, 0.03, 0.1, 1, 0}};
        CHECK(mergeOverlapping(notes, 0.05).size() == 3, "merge gap bridges same pitch");
        CHECK(filterNotes(notes, 50, 80, 0.1, 0.5).size() == 3, "filter range/dur/vel");
        auto tr = transposeNotes(notes, 12);
        CHECK(tr[0].midi == 72, "transpose +12");
        CHECK(transposeNotes(notes, 100).empty(), "transpose out of range dropped");
        auto q = quantizeNotes({{60, 0.13, 0.4, 1, 1, 0}}, 120.0, 0.0, 4, 1.0);
        CHECK(near(q[0].startSec, 0.125, 1e-9), "quantize to 16th at 120bpm");
        auto qHalf = quantizeNotes({{60, 0.13, 0.4, 1, 1, 0}}, 120.0, 0.0, 4, 0.5);
        CHECK(qHalf[0].startSec > 0.125 && qHalf[0].startSec < 0.13, "quantize strength blends");

        auto csv = notesToCsv(notes);
        std::string err;
        auto back = notesFromCsv(csv, &err);
        CHECK(back.size() == notes.size() && back[1].midi == 60, "csv roundtrip");
        CHECK(notesFromCsv("midi,start\nxx,yy\n", &err).empty() && !err.empty(), "csv bad line error");
        CHECK(notesToJson(notes).find("\"midi\":60") != std::string::npos, "json export");

        auto midi = writeMidi(notes, 120.0);
        CHECK(midi.size() > 14 && midi[0] == 'M' && midi[1] == 'T', "midi header");
        auto parsed = parseMidi(midi, &err);
        CHECK(parsed.size() == notes.size(), "midi roundtrip count");
        bool found = false;
        for (const auto& n : parsed)
            if (n.midi == 64 && near(n.startSec, 0.51, 0.01) && near(n.endSec, 0.99, 0.01)) found = true;
        CHECK(found, "midi roundtrip timing");
        CHECK(writeMidi(notes, 0).empty(), "midi bad bpm");
        CHECK(parseMidi(std::vector<std::uint8_t>{1, 2, 3}, &err).empty() && !err.empty(),
              "midi garbage rejected");
        CHECK(!explainTranscription(notes).empty(), "explain notes");
    }
    // ---- biquad / spatial -----------------------------------------------------
    {
        Biquad lp(BiquadType::LowPass, sr, 1000.0);
        CHECK(lp.valid(), "biquad valid");
        CHECK(near(lp.magnitudeDbAt(100.0, sr), 0.0, 0.5), "lp passband ~0dB");
        CHECK(lp.magnitudeDbAt(10000.0, sr) < -30.0, "lp stopband attenuated");
        Biquad hp(BiquadType::HighPass, sr, 1000.0);
        CHECK(hp.magnitudeDbAt(100.0, sr) < -30.0, "hp stopband attenuated");
        Biquad peak(BiquadType::Peaking, sr, 1000.0, 1.0, 6.0);
        CHECK(near(peak.magnitudeDbAt(1000.0, sr), 6.0, 0.6), "peaking +6dB at centre");
        Biquad notch(BiquadType::Notch, sr, 1000.0, 8.0);
        CHECK(notch.magnitudeDbAt(1000.0, sr) < -40.0, "notch deep at centre");
        Biquad bad(BiquadType::LowPass, sr, 99999.0);
        CHECK(!bad.valid() && near(bad.process(0.5), 0.5, 1e-12), "invalid biquad = identity");
        // DC through lowpass settles to DC.
        std::vector<float> dc(4000, 0.5f);
        auto dcOut = lp.process(dc);
        CHECK(near(dcOut.back(), 0.5, 0.01), "lp DC settles");

        std::vector<float> l(4096), r(4096);
        for (int i = 0; i < 4096; ++i) l[std::size_t(i)] = r[std::size_t(i)] = float(noise() * 0.5);
        auto ms = encodeMidSide(l, r);
        CHECK(near(std::abs(ms.side[10]), 0.0, 1e-6), "mono => side zero");
        auto back = decodeMidSide(ms.mid, ms.side);
        CHECK(near(back.left[10], l[10], 1e-6) && near(back.right[10], r[10], 1e-6), "ms roundtrip");
        auto mMono = stereoMetrics(l, r);
        CHECK(near(mMono.correlation, 1.0, 1e-6) && !mMono.phaseRisk, "mono correlation 1");
        std::vector<float> rInv = r;
        for (auto& v : rInv) v = -v;
        auto mInv = stereoMetrics(l, rInv);
        CHECK(mInv.correlation < -0.99 && mInv.phaseRisk && mInv.monoLossDb < -20,
              "out of phase flagged");
        std::vector<float> zeros(1024, 0.0f);
        CHECK(stereoMetrics(zeros, zeros).silent, "silent metrics");
        auto mLeft = stereoMetrics(l, zeros);
        CHECK(mLeft.balance01 < -0.99, "left-only balance");

        // GCC-PHAT: right delayed by 20 samples.
        std::vector<float> src; src.resize(std::size_t(sr));
        for (auto& v : src) v = float(noise() * 0.7);
        auto delayed = delayChannel(src, 20.0);
        auto d = gccPhatDelay(src, delayed, sr, 0.002);
        CHECK(d.valid && near(d.lagSamples, 20.0, 1.5), "gcc-phat finds +20 sample delay");
        CHECK(d.confidence01 > 0.3, "gcc-phat confidence");
        auto d0 = gccPhatDelay(src, src, sr, 0.002);
        CHECK(near(d0.lagSamples, 0.0, 1.5), "gcc-phat zero delay");
        CHECK(near(azimuthDegrees(0.0, 0.17), 0.0, 1e-9), "azimuth front");
        CHECK(azimuthDegrees(0.17 / 343.0, 0.17) > 80.0, "azimuth hard right clamps");
        auto shifted = delayChannel(std::vector<float>{1, 0, 0, 0}, 2.0);
        CHECK(shifted[2] == 1.0f && shifted[0] == 0.0f, "delayChannel shifts");

        auto gC = panGains(0.0, PanLaw::ConstantPower);
        CHECK(near(gC.left * gC.left + gC.right * gC.right, 1.0, 1e-9), "constant power law");
        CHECK(near(panGains(-1.0).right, 0.0, 1e-9), "pan hard left");
        CHECK(near(panGains(0.0, PanLaw::Minus45Db).left, std::pow(10.0, -4.5 / 20), 1e-6),
              "-4.5dB centre");
        CHECK(downmixGains("5.1").size() == 6 && downmixGains("bogus").empty(), "downmix gains");

        // Stems: centre sine + wide noise + bass sine.
        std::vector<float> sl, srr;
        sl.resize(std::size_t(sr)); srr.resize(std::size_t(sr));
        for (int i = 0; i < sr; ++i) {
            const double centre = 0.5 * std::sin(2 * PI * 1000 * i / sr);
            const double bass = 0.5 * std::sin(2 * PI * 60 * i / sr);
            const double wide = 0.3 * noise();
            sl[std::size_t(i)] = float(centre + bass + wide);
            srr[std::size_t(i)] = float(centre + bass - wide);
        }
        auto stems = extractStems(sl, srr, sr);
        CHECK(stems.center.size() == sl.size(), "stem sizes");
        CHECK(stems.centerEnergy01 > 0.1, "centre stem has energy");
        CHECK(stems.sidesEnergy01 > 0.02, "side stem captures wide noise");
        CHECK(stems.bassEnergy01 > 0.05, "bass stem captures 60Hz");
        CHECK(!explainSpatial(mMono, d).empty(), "explain spatial");
    }
    // ---- room -----------------------------------------------------------------
    {
        // Synthetic IR: direct spike + exponentially decaying noise, RT60 ~1.2 s.
        const double rt60 = 1.2;
        std::vector<float> ir(std::size_t(2.5 * sr), 0.0f);
        ir[100] = 1.0f;
        for (std::size_t i = 101; i < ir.size(); ++i) {
            const double t = double(i - 100) / sr;
            ir[i] = float(0.35 * noise() * std::pow(10.0, -3.0 * t / rt60));
        }
        // Strong early reflection at +30 ms.
        ir[100 + std::size_t(0.030 * sr)] += 0.5f;
        auto room = analyzeImpulseResponse(ir, sr);
        CHECK(room.valid, "room valid");
        CHECK(near(room.rt60Sec, rt60, 0.35), "rt60 recovered");
        CHECK(room.edtSec > 0.3 && room.edtSec < 2.5, "edt sane");
        CHECK(room.c50Db > -20 && room.c50Db < 30, "c50 sane");
        CHECK(room.d50 > 0 && room.d50 < 1, "d50 in range");
        CHECK(room.centreTimeMs > 0, "centre time positive");
        bool refl = false;
        for (const auto& e : room.reflections) if (near(e.timeSec, 0.030, 0.01)) refl = true;
        CHECK(refl, "early reflection found");
        CHECK(room.verdict == "live" || room.verdict == "controlled", "verdict plausible");
        auto curve = schroederCurveDb(ir, sr, 128);
        CHECK(curve.size() == 128 && curve[0] <= 0.01 && curve.back() < curve[0], "schroeder falls");
        CHECK(roomToJson(room).find("rt60") != std::string::npos, "room json");
        CHECK(!explainRoom(room).empty(), "explain room");

        // Dead room: very fast decay.
        std::vector<float> dead(std::size_t(1.0 * sr), 0.0f);
        dead[10] = 1.0f;
        for (std::size_t i = 11; i < dead.size(); ++i) {
            const double t = double(i - 10) / sr;
            dead[i] = float(0.3 * noise() * std::pow(10.0, -3.0 * t / 0.25));
        }
        auto deadRoom = analyzeImpulseResponse(dead, sr);
        CHECK(deadRoom.rt60Sec < 0.6, "dead room short rt60");
        CHECK(feedbackRisk01(deadRoom) <= feedbackRisk01(room) + 0.01, "dead room lower risk");
        CHECK(!analyzeImpulseResponse(std::vector<float>(1000, 0.0f), sr).valid,
              "silent IR invalid");

        // Modal peak: add a ringing 80 Hz mode.
        std::vector<float> modal = ir;
        for (std::size_t i = 100; i < modal.size(); ++i) {
            const double t = double(i - 100) / sr;
            modal[i] += float(0.6 * std::sin(2 * PI * 80 * t) * std::exp(-t * 6));
        }
        auto modalRoom = analyzeImpulseResponse(modal, sr);
        bool mode80 = false;
        for (const auto& mp : modalRoom.modes) if (mp.freqHz > 55 && mp.freqHz < 115) mode80 = true;
        CHECK(mode80, "80Hz mode detected");
        auto eq = suggestRoomEq(modalRoom);
        for (const auto& s : eq) CHECK(s.gainDb < 0 && s.gainDb >= -6.0, "eq cuts only, bounded");
    }
    // ---- setlist / timbre -------------------------------------------------------
    {
        CHECK(camelotCode(0, false) == "8B", "C major = 8B");
        CHECK(camelotCode(9, true) == "8A", "A minor = 8A");
        CHECK(camelotCode(99, false).empty(), "camelot invalid");
        CHECK(camelotDistance(0, false, 9, true) == 0, "relative key distance 0");
        CHECK(camelotDistance(0, false, 7, false) == 1, "C->G distance 1");
        CHECK(camelotDistance(0, false, 6, false) >= 5, "C->F# far");

        TrackFeatures6 chill{"c", "Chill", 82, 0, false, 0.25, 0.4, 0.1, 0.5, 0.3, 200};
        TrackFeatures6 peak{"p", "Peak", 132, 9, true, 0.95, 0.8, 0.5, 0.3, 0.9, 200};
        CHECK(classifyMood(chill).dominant == "chill", "chill mood");
        auto pm = classifyMood(peak);
        CHECK(pm.dominant == "driving" || pm.dominant == "tense", "peak mood energetic");
        CHECK(!explainMood(peak, pm).empty(), "explain mood");

        auto emb = timbreEmbedding(peak);
        double norm = 0; for (double v : emb) norm += v * v;
        CHECK(near(std::sqrt(norm), 1.0, 1e-9), "embedding normalised");
        CHECK(near(cosineSimilarity(emb, emb), 1.0, 1e-9), "cosine self = 1");

        TrackFeatures6 a{"a", "A", 124, 0, false, 0.6, 0.5, 0.3, 0.3, 0.6, 180};
        TrackFeatures6 b{"b", "B", 126, 7, false, 0.65, 0.5, 0.3, 0.3, 0.6, 180};
        TrackFeatures6 far{"f", "F", 90, 6, true, 0.2, 0.2, 0.8, 0.1, 0.2, 180};
        CHECK(transitionScore(a, b).score01 > transitionScore(a, far).score01,
              "compatible transition scores higher");
        TrackFeatures6 half = a; half.bpm = 62;
        CHECK(transitionScore(a, half).halfDoubleTime, "half-time detected");
        CHECK(transitionScore(a, half).bpmPenalty < 0.1, "half-time not penalised");

        std::vector<TrackFeatures6> tracks;
        for (int i = 0; i < 10; ++i) {
            TrackFeatures6 t;
            t.id = "t" + std::to_string(i); t.title = t.id;
            t.bpm = 118 + i * 2; t.keyRoot = (i * 7) % 12; t.keyMinor = i % 2;
            t.energy01 = 0.25 + 0.07 * i; t.durationSec = 180;
            tracks.push_back(t);
        }
        auto plan = sequenceSetlist(tracks, {EnergyArc::Build, 0.12, -1, true});
        CHECK(plan.order.size() == tracks.size(), "setlist covers all");
        std::vector<int> seen(tracks.size(), 0);
        for (auto idx : plan.order) seen[idx]++;
        CHECK(std::all_of(seen.begin(), seen.end(), [](int v) { return v == 1; }),
              "setlist is a permutation");
        CHECK(plan.transitions.size() == tracks.size() - 1, "setlist transitions");
        CHECK(tracks[plan.order.front()].energy01 <= tracks[plan.order.back()].energy01,
              "build arc rises");
        CHECK(plan.totalScore01 > 0 && plan.totalScore01 <= 1.0, "setlist score range");
        CHECK(near(plan.totalDurationSec, 1800.0, 1e-9), "setlist duration");
        CHECK(setlistToJson(tracks, plan).find("\"order\"") != std::string::npos, "setlist json");
        auto plan2 = sequenceSetlist(tracks, {EnergyArc::Build, 0.12, -1, true});
        CHECK(plan.order == plan2.order, "setlist deterministic");
        CHECK(sequenceSetlist({}).order.empty(), "empty setlist");
        CHECK(arcTargetEnergy(EnergyArc::Build, 0) < arcTargetEnergy(EnergyArc::Build, 1),
              "arc build monotonic ends");
        auto neigh = nearestTracks(tracks, 0, 3);
        CHECK(neigh.size() == 3 && neigh[0].similarity >= neigh[2].similarity, "neighbours sorted");

        std::vector<float> bassSig; bassSig.resize(std::size_t(sr));
        for (int i = 0; i < sr; ++i) bassSig[std::size_t(i)] = float(0.8 * std::sin(2 * PI * 55 * i / sr));
        auto tb = timbreFromPcm(bassSig, sr, "bass");
        std::vector<float> brightSig; brightSig.resize(std::size_t(sr));
        for (int i = 0; i < sr; ++i) brightSig[std::size_t(i)] = float(0.8 * std::sin(2 * PI * 6000 * i / sr));
        auto th = timbreFromPcm(brightSig, sr, "bright");
        CHECK(tb.bass01 > th.bass01, "bass timbre bassier");
        CHECK(th.brightness01 > tb.brightness01, "bright timbre brighter");
        CHECK(tb.energy01 > 0.5, "loud timbre energy");
    }
    // ---- session ----------------------------------------------------------------
    {
        std::vector<float> l(std::size_t(1.5 * sr), 0.0f), r;
        addNote(l, sr, 69, 0.1, 1.0, 0.6);
        r = l;
        Session6 session;
        auto snap = session.analyze(l, r, sr);
        CHECK(snap.noteStats.count >= 1, "session finds note");
        CHECK(near(snap.stereo.correlation, 1.0, 0.01), "session mono correlation");
        CHECK(!snap.intents.empty() && snap.intents[0].previewOnly, "session intents preview-only");
        CHECK(session.diagnosticsJson(snap).find("preview_only") != std::string::npos,
              "session json");
        CHECK(!session.explain(snap).empty(), "session explain");

        std::vector<float> inv = l;
        for (auto& v : inv) v = -v;
        auto snapInv = session.analyze(l, inv, sr);
        bool monoSafe = false;
        for (const auto& in : snapInv.intents) if (in.kind == "mono-safe") monoSafe = true;
        CHECK(monoSafe, "phase risk => mono-safe intent");

        std::vector<float> zeros(std::size_t(sr), 0.0f);
        auto snapSilent = session.analyze(zeros, zeros, sr);
        CHECK(!snapSilent.intents.empty() && snapSilent.intents[0].kind == "hold-safe",
              "silence => hold-safe");

        std::vector<float> ir(std::size_t(2.0 * sr), 0.0f);
        ir[50] = 1.0f;
        for (std::size_t i = 51; i < ir.size(); ++i) {
            const double t = double(i - 50) / sr;
            ir[i] = float(0.3 * noise() * std::pow(10.0, -3.0 * t / 1.0));
        }
        auto snapRoom = session.analyze(l, r, sr, ir);
        CHECK(snapRoom.hasRoom && snapRoom.room.rt60Sec > 0.4, "session room analysis");
    }

    const double secs = std::chrono::duration<double>(
        std::chrono::steady_clock::now() - t0).count();
    std::printf("audio6: %d passed, %d failed (%.2f s)\n", g_pass, g_fail, secs);
    return g_fail ? 1 : 0;
}
