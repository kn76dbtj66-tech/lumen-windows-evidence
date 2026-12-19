// LUMEN S23.01 LTC tests: round-trips at 24/25/29.97DF/30, 44.1/48 kHz,
// polarity/level/DC robustness, noise, transition jitter, int16, chunked
// feeding, mid-stream join, reverse direction, lock/freewheel, DF counting,
// user bits, C ABI. Synthetic PCM only — no audio device, no real LTC source.
#include "lumen/timecode/timecode.hpp"
#include "lumen/timecode/timecode_c.h"

#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

using namespace lumen::timecode;

static int g_pass = 0, g_fail = 0;
#define CHECK(name, cond)                                              \
    do {                                                               \
        if (cond) { ++g_pass; }                                        \
        else { ++g_fail; std::printf("FAIL %s (line %d)\n", name, __LINE__); } \
    } while (0)

// Decode a whole buffer; returns frames.
static std::vector<Frame> run(const std::vector<float>& pcm, int sr,
                              Rate hint, Decoder* keep = nullptr) {
    Decoder dec(sr, hint);
    auto out = dec.feed(pcm);
    if (keep) *keep = dec;
    return out;
}

// Consecutive labels from start, direction dir.
static bool sequenceOk(const std::vector<Frame>& fs, const Timecode& start,
                       int dir, std::size_t minCount) {
    if (fs.size() < minCount) return false;
    // First decoded frame may be start or (mid-stream join) a later label;
    // require strict +dir steps and that the run covers start's neighbourhood.
    for (std::size_t i = 1; i < fs.size(); ++i)
        if (!(fs[i].tc == fs[i - 1].tc.addFrames(dir))) return false;
    std::int64_t first = fs.front().tc.toFrameNumber();
    std::int64_t want = start.toFrameNumber();
    std::int64_t d = dir > 0 ? first - want : want - first;
    return d >= 0 && d <= 2;
}

int main() {
    // ---- timecode maths / DF counting -------------------------------------
    CHECK("parse colon", Timecode::parse("01:02:03:04", Rate::Fps25) ==
                             Timecode({1, 2, 3, 4, Rate::Fps25}));
    CHECK("parse semicolon = DF",
          Timecode::parse("01:02:03;04", Rate::Fps25)->rate ==
              Rate::Fps2997Drop);
    CHECK("parse rejects dropped label",
          !Timecode::parse("00:01:00;00", Rate::Fps2997Drop));
    CHECK("parse rejects garbage", !Timecode::parse("hello", Rate::Fps25));
    CHECK("format DF uses ;",
          Timecode({0, 1, 0, 2, Rate::Fps2997Drop}).toString() == "00:01:00;02");
    CHECK("DF step over minute drops 00/01",
          Timecode({0, 0, 59, 29, Rate::Fps2997Drop}).addFrames(1) ==
              Timecode({0, 1, 0, 2, Rate::Fps2997Drop}));
    CHECK("DF no drop at 10th minute",
          Timecode({0, 9, 59, 29, Rate::Fps2997Drop}).addFrames(1) ==
              Timecode({0, 10, 0, 0, Rate::Fps2997Drop}));
    CHECK("DF hour step",
          Timecode({0, 59, 59, 29, Rate::Fps2997Drop}).addFrames(1) ==
              Timecode({1, 0, 0, 0, Rate::Fps2997Drop}));
    bool dfRoundTrip = true;
    for (std::int64_t n = 0; n < 200000; n += 37)
        if (Timecode::fromFrameNumber(n, Rate::Fps2997Drop)
                .toFrameNumber() != n)
            dfRoundTrip = false;
    CHECK("DF frame-number round-trip (sampled 200k)", dfRoundTrip);
    CHECK("wrap at 24h", Timecode({23, 59, 59, 24, Rate::Fps25}).addFrames(1) ==
                             Timecode({0, 0, 0, 0, Rate::Fps25}));
    CHECK("sync word in bits",
          bitsFor({1, 0, 0, 0, Rate::Fps25})[64] == 0 &&
              bitsFor({1, 0, 0, 0, Rate::Fps25})[66] == 1 &&
              bitsFor({1, 0, 0, 0, Rate::Fps25})[79] == 1);

    // ---- round-trip every rate, both sample rates --------------------------
    for (Rate rate : {Rate::Fps24, Rate::Fps25, Rate::Fps2997Drop, Rate::Fps30}) {
        for (int sr : {44100, 48000}) {
            Timecode start{10, 20, 30, 0, rate};
            auto pcm = encode(start, 30, sr, 0.8f, 0xDEADBEEF);
            Decoder dec(sr, rate);
            auto fs = dec.feed(pcm);
            char name[64];
            std::snprintf(name, sizeof name, "round-trip %s @%d",
                          toString(rate), sr);
            CHECK(name, sequenceOk(fs, start, +1, 28));
            CHECK("user bits survive",
                  !fs.empty() && fs.back().userBits == 0xDEADBEEF);
            CHECK("drop flag matches rate",
                  !fs.empty() &&
                      fs.back().dropFrame == isDropFrame(rate));
            CHECK("locked after stream", dec.locked());
            CHECK("direction forward", dec.direction() == 1);
            CHECK("measured fps close",
                  std::abs(dec.measuredFps() - exactFps(rate)) < 0.05);
        }
    }

    // DF labels across a dropped minute, end to end through PCM.
    {
        Timecode start{0, 0, 59, 20, Rate::Fps2997Drop};
        auto fs = run(encode(start, 25, 48000), 48000, Rate::Fps2997Drop);
        bool sawDrop = false;
        for (auto& f : fs)
            if (f.tc == Timecode({0, 1, 0, 2, Rate::Fps2997Drop})) sawDrop = true;
        CHECK("DF minute crossing via PCM", sawDrop && sequenceOk(fs, start, 1, 23));
    }

    // ---- robustness: polarity, level, DC, noise, jitter --------------------
    {
        Timecode start{2, 0, 0, 0, Rate::Fps25};
        auto pcm = encode(start, 30, 48000, 0.8f);
        auto inv = pcm;
        for (auto& x : inv) x = -x;
        CHECK("polarity inverted",
              sequenceOk(run(inv, 48000, Rate::Fps25), start, 1, 28));
        auto quiet = encode(start, 30, 48000, 0.05f);
        CHECK("low level 0.05",
              sequenceOk(run(quiet, 48000, Rate::Fps25), start, 1, 28));
        auto dc = pcm;
        for (auto& x : dc) x = x * 0.5f + 0.3f;  // DC offset + lower level
        CHECK("DC offset +0.3",
              sequenceOk(run(dc, 48000, Rate::Fps25), start, 1, 27));
        std::mt19937 rng(42);
        std::normal_distribution<float> noise(0.0f, 0.18f);
        auto noisy = pcm;
        for (auto& x : noisy) x += noise(rng);
        CHECK("gaussian noise sigma=0.18 (A=0.8)",
              sequenceOk(run(noisy, 48000, Rate::Fps25), start, 1, 27));
        // Transition jitter: rebuild waveform with each transition time
        // shifted by up to +-18% of a half-bit (deterministic pattern).
        double T = 48000 / (25.0 * 80);
        std::vector<std::uint8_t> bits;
        for (int f = 0; f < 30; ++f) {
            auto fb = bitsFor(start.addFrames(f));
            bits.insert(bits.end(), fb.begin(), fb.end());
        }
        std::vector<double> trans;
        std::mt19937 jrng(7);
        std::uniform_real_distribution<double> jit(-0.18, 0.18);
        for (std::size_t k = 0; k < bits.size(); ++k) {
            if (k > 0) trans.push_back(k * T + jit(jrng) * T * 0.5);
            if (bits[k]) trans.push_back((k + 0.5) * T + jit(jrng) * T * 0.5);
        }
        std::vector<float> jp(std::size_t(bits.size() * T));
        float lvl = -0.8f;
        std::size_t ti = 0;
        for (std::size_t i = 0; i < jp.size(); ++i) {
            while (ti < trans.size() && trans[ti] <= i + 0.5) { lvl = -lvl; ++ti; }
            jp[i] = lvl;
        }
        CHECK("transition jitter +-18% half-bit",
              sequenceOk(run(jp, 48000, Rate::Fps25), start, 1, 27));
        // Bandwidth-limited (one-pole lowpass) edges.
        auto lp = pcm;
        float y = 0;
        for (auto& x : lp) { y += 0.25f * (x - y); x = y; }
        CHECK("lowpassed edges",
              sequenceOk(run(lp, 48000, Rate::Fps25), start, 1, 27));
        // Varispeed +3%: resample by linear interpolation.
        std::vector<float> fast;
        for (double p = 0; p + 1 < double(pcm.size()); p += 1.03) {
            std::size_t i = std::size_t(p);
            double fr = p - i;
            fast.push_back(float(pcm[i] * (1 - fr) + pcm[i + 1] * fr));
        }
        CHECK("varispeed +3%",
              sequenceOk(run(fast, 48000, Rate::Fps25), start, 1, 27));
    }

    // ---- int16, chunked, mid-stream join, wrong hint -----------------------
    {
        Timecode start{3, 4, 5, 6, Rate::Fps30};
        Decoder dec(44100, Rate::Fps30);
        auto fs = dec.feedInt16(encodeInt16(start, 30, 44100));
        CHECK("int16 PCM", sequenceOk(fs, start, 1, 28));
    }
    {
        Timecode start{4, 0, 0, 0, Rate::Fps25};
        auto pcm = encode(start, 30, 48000);
        Decoder dec(48000, Rate::Fps25);
        std::vector<Frame> fs;
        for (std::size_t i = 0; i < pcm.size(); i += 137) {  // odd chunks
            auto part = dec.feed(std::span<const float>(
                pcm.data() + i, std::min<std::size_t>(137, pcm.size() - i)));
            fs.insert(fs.end(), part.begin(), part.end());
        }
        CHECK("chunked feeding (137-sample blocks)",
              sequenceOk(fs, start, 1, 28));
        // Join mid-frame: drop the first 1.37 frames of samples.
        std::vector<float> tail(pcm.begin() + 2630, pcm.end());
        auto fs2 = run(tail, 48000, Rate::Fps25);
        bool steps = fs2.size() >= 26;
        for (std::size_t i = 1; i < fs2.size(); ++i)
            steps = steps && fs2[i].tc == fs2[i - 1].tc.addFrames(1);
        CHECK("mid-stream join re-locks", steps);
        // Wrong rate hint: measured period snaps to the real rate.
        auto fs3 = run(pcm, 48000, Rate::Fps30);
        CHECK("wrong hint still decodes + labels 25",
              sequenceOk(fs3, start, 1, 27) &&
                  fs3.back().tc.rate == Rate::Fps25);
    }

    // ---- reverse direction --------------------------------------------------
    {
        Timecode start{5, 0, 10, 0, Rate::Fps25};
        Decoder dec(48000, Rate::Fps25);
        auto fs = dec.feed(encode(start, 30, 48000, 0.8f, 0, -1));
        CHECK("reverse playback decodes counting down",
              sequenceOk(fs, start, -1, 27));
        CHECK("direction reported -1", dec.direction() == -1);
    }

    // ---- lock / freewheel / silence -----------------------------------------
    {
        Timecode start{6, 0, 0, 0, Rate::Fps25};
        Decoder dec(48000, Rate::Fps25);
        dec.feed(encode(start, 10, 48000));
        CHECK("locked", dec.state() == LockState::Locked);
        dec.advanceSilence(48000 / 25 * 5);  // 5 frames of silence
        CHECK("freewheel after signal loss",
              dec.state() == LockState::Freewheel);
        auto cur = dec.currentTc();
        CHECK("freewheel extrapolates TC",
              cur && cur->toFrameNumber() >=
                         start.addFrames(10).toFrameNumber());
        dec.advanceSilence(48000 * 3);  // way past freewheel window
        CHECK("unlocks after freewheel expires",
              dec.state() == LockState::Unlocked && !dec.currentTc());
        // Silence and pure noise never lock.
        Decoder quiet(48000, Rate::Fps25);
        quiet.feed(std::vector<float>(48000, 0.0f));
        CHECK("silence never locks", quiet.framesDecoded() == 0);
        std::mt19937 rng(1);
        std::normal_distribution<float> n(0.0f, 0.3f);
        std::vector<float> nz(48000);
        for (auto& x : nz) x = n(rng);
        Decoder noisyDec(48000, Rate::Fps25);
        noisyDec.feed(nz);
        CHECK("white noise never locks", noisyDec.framesDecoded() == 0);
        // Dropout mid-stream then recovery.
        auto pcm = encode(start, 40, 48000);
        std::vector<float> cut(pcm.begin(), pcm.begin() + 48000 / 25 * 10);
        cut.insert(cut.end(), 48000 / 25 * 3, 0.0f);
        cut.insert(cut.end(), pcm.begin() + 48000 / 25 * 13, pcm.end());
        auto fs = run(cut, 48000, Rate::Fps25);
        CHECK("dropout then re-lock", fs.size() >= 34);
    }

    // ---- C ABI ----------------------------------------------------------------
    {
        int need = lumen_ltc_encode(2, 0, 1, 0, 2, 20, 48000, 0.8f,
                                    0x12345678, 1, nullptr, 0);
        CHECK("C ABI encode size query", need > 0);
        std::vector<float> pcm((std::size_t(need)));
        int wrote = lumen_ltc_encode(2, 0, 1, 0, 2, 20, 48000, 0.8f,
                                     0x12345678, 1, pcm.data(), need);
        lumen_ltc_decoder* dec = lumen_ltc_create(48000, 2);
        lumen_ltc_frame out[32];
        int n = lumen_ltc_feed_float(dec, pcm.data(), wrote, out, 32);
        CHECK("C ABI round-trip DF", n >= 18 && out[n - 1].drop_frame == 1 &&
                                         out[n - 1].rate_code == 2);
        CHECK("C ABI user bits", n > 0 && out[n - 1].user_bits == 0x12345678);
        int flushed = lumen_ltc_flush(dec, out + n, 32 - n);
        CHECK("C ABI flush completes final frame (20 total)",
              n + flushed == 20);
        CHECK("C ABI state locked", lumen_ltc_state(dec) == 1);
        char buf[16] = {};
        CHECK("C ABI current TC", lumen_ltc_current_tc(dec, buf, 16) == 1 &&
                                      buf[8] == ';');
        lumen_ltc_advance_silence(dec, 48000 * 5);
        CHECK("C ABI unlocks after silence", lumen_ltc_state(dec) == 0);
        lumen_ltc_destroy(dec);
        CHECK("C ABI null-safe", lumen_ltc_state(nullptr) == 0);
    }

    std::printf("timecode tests: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
