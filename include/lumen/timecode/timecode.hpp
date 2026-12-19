#pragma once
// LUMEN S23.01 — SMPTE LTC (linear timecode) decode + labelled generator.
//
// Real biphase-mark (Manchester) 80-bit LTC decoding from mono PCM samples
// (float or int16), sample-rate generic, polarity/level/DC robust, with
// sync-word detection, drop-frame flag, 32 user bits, lock/freewheel state
// and forward/reverse direction detection. The encoder is a *generator*
// for test/demo round-trips: it produces PCM buffers only. Nothing here
// opens an audio device or transmits anything (demo-mode rule, SAFETY.md).
// No MTC/VITC here; no real LTC source has been validated yet.
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace lumen::timecode {

enum class Rate { Fps24 = 0, Fps25 = 1, Fps2997Drop = 2, Fps30 = 3 };

const char* toString(Rate r);          // "24" / "25" / "29.97 DF" / "30"
int nominalFps(Rate r);                // label rate: 24/25/30/30
double exactFps(Rate r);               // 24/25/(30000/1001)/30
bool isDropFrame(Rate r);

struct Timecode {
    int hours = 0, minutes = 0, seconds = 0, frames = 0;
    Rate rate = Rate::Fps25;
    bool valid() const;  // ranges + dropped labels rejected at 29.97 DF
    std::int64_t toFrameNumber() const;  // frames since 00:00:00:00 (DF-aware)
    static Timecode fromFrameNumber(std::int64_t n, Rate rate);  // wraps 24 h
    Timecode addFrames(std::int64_t delta) const;                // wraps 24 h
    std::string toString() const;  // HH:MM:SS:FF, ';' before FF if drop-frame
    // Parses HH:MM:SS:FF or HH:MM:SS;FF (';' selects 29.97 DF).
    static std::optional<Timecode> parse(const std::string& s, Rate rate);
    bool operator==(const Timecode& o) const {
        return hours == o.hours && minutes == o.minutes &&
               seconds == o.seconds && frames == o.frames && rate == o.rate;
    }
};

// 80-bit LTC frame layout (SMPTE 12M): BCD time, drop/color flags, eight
// user-bit nibbles, sync word 0011111111111101 in bits 64..79.
std::array<std::uint8_t, 80> bitsFor(const Timecode& tc,
                                     std::uint32_t userBits = 0,
                                     bool colorFrame = false);

struct Frame {
    Timecode tc;
    std::uint32_t userBits = 0;
    bool dropFrame = false;
    bool colorFrame = false;
    int direction = 0;        // +1 forward, -1 reverse, 0 first/unknown
    double measuredFps = 0.0; // from the adapted bit period
    double startSample = 0.0; // stream position of bit 0
    double endSample = 0.0;   // stream position just past bit 79
};

enum class LockState { Unlocked, Locked, Freewheel };

class Decoder {
public:
    struct Config {
        int sampleRate = 48000;
        Rate hint = Rate::Fps25;    // expected rate; measured rate wins
        int freewheelFrames = 30;   // extrapolated frames after signal loss
        double minAmplitude = 0.01; // below this peak, input counts as silence
    };
    explicit Decoder(Config cfg);
    explicit Decoder(int sampleRate, Rate hint = Rate::Fps25)
        : Decoder(Config{sampleRate, hint, 30, 0.01}) {}

    // Feed mono PCM; returns frames completed inside the block. Streaming:
    // blocks may split a frame anywhere.
    std::vector<Frame> feed(std::span<const float> mono);
    std::vector<Frame> feedInt16(std::span<const std::int16_t> mono);
    // Age the lock without input (e.g. device stopped): locked ->
    // freewheel (extrapolated TC) -> unlocked after freewheelFrames.
    void advanceSilence(std::int64_t samples);
    // End-of-stream: complete a final frame whose last boundary transition
    // never arrived (the sync word ends in '1', so its mid-bit transition
    // is already known). Returns frames completed by the flush.
    std::vector<Frame> flush();
    void reset();

    LockState state() const;
    bool locked() const { return state() == LockState::Locked; }
    bool freewheeling() const { return state() == LockState::Freewheel; }
    // Last decoded frame extrapolated to "now" while locked/freewheeling.
    std::optional<Timecode> currentTc() const;
    std::optional<Frame> lastFrame() const { return last_; }
    int direction() const { return direction_; }
    double measuredFps() const;
    double peakLevel() const { return peak_; }
    std::uint64_t framesDecoded() const { return decoded_; }
    std::uint64_t syncErrors() const { return syncErrors_; }
    std::uint64_t glitches() const { return glitches_; }  // rejected spikes

private:
    Config cfg_;
    double expectedBitPeriod() const;
    void onCrossing(double t, std::vector<Frame>& out);
    void pushBit(int bit, double start, std::vector<Frame>& out);
    void trySync(std::vector<Frame>& out);
    void emit(const std::array<std::uint8_t, 80>& bits, int dir,
              std::vector<Frame>& out);

    double samplePos_ = 0.0;
    double dc_ = 0.0, prevY_ = 0.0, peak_ = 0.0;
    bool havePrev_ = false, armed_ = false;
    double lastCross_ = -1.0;
    double bitPeriod_ = 0.0;   // adapted samples-per-bit estimate
    bool pendingHalf_ = false; // one half-bit interval seen, awaiting pair
    double pendingStart_ = 0.0, pendingDt_ = 0.0;
    std::vector<int> bits_;          // rolling, capped
    std::vector<double> bitStarts_;
    std::optional<Frame> last_;
    int direction_ = 0;
    std::uint64_t decoded_ = 0, syncErrors_ = 0, glitches_ = 0;
};

// ---- Generator (test/demo only; PCM buffers, never played/output) --------
// Biphase-mark waveform for `frameCount` consecutive frames from `start`
// (direction -1 emits reversed-bit frames counting down, as reverse
// playback would). Fractional samples-per-bit handled by exact transition
// times, so 44.1 kHz / 29.97 DF does not drift.
std::vector<float> encode(const Timecode& start, int frameCount,
                          int sampleRate, float amplitude = 0.8f,
                          std::uint32_t userBits = 0, int direction = 1,
                          bool colorFrame = false);
std::vector<std::int16_t> encodeInt16(const Timecode& start, int frameCount,
                                      int sampleRate, float amplitude = 0.8f,
                                      std::uint32_t userBits = 0,
                                      int direction = 1);

}  // namespace lumen::timecode
