#pragma once
// LUMEN show-control timecode: internal (virtual) clock, MIDI Time Code
// quarter-frame / full-frame encode+decode, and a Linear Time Code concept
// decoder working from audio samples (biphase-mark). Pure C++20, no deps,
// no hardware access: callers feed bytes/samples, nothing is transmitted.
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace lumen::show {

enum class FrameRate { Fps24, Fps25, Fps2997Drop, Fps30 };

[[nodiscard]] double fpsValue(FrameRate r);       // 24, 25, 30000/1001, 30
[[nodiscard]] int nominalFps(FrameRate r);        // 24, 25, 30, 30
[[nodiscard]] bool isDropFrame(FrameRate r);
[[nodiscard]] int mtcRateCode(FrameRate r);       // 0..3 as in MTC hour piece
[[nodiscard]] std::optional<FrameRate> frameRateFromMtcCode(int code);

struct Timecode {
    int hours = 0, minutes = 0, seconds = 0, frames = 0;
    FrameRate rate = FrameRate::Fps25;
    [[nodiscard]] bool valid() const;
    [[nodiscard]] bool dropFrame() const { return isDropFrame(rate); }
    // Frame count since 00:00:00:00 (drop-frame numbers skipped correctly).
    [[nodiscard]] std::int64_t totalFrames() const;
    static std::optional<Timecode> fromTotalFrames(std::int64_t n, FrameRate r);
    [[nodiscard]] double toSeconds() const { return double(totalFrames()) / fpsValue(rate); }
    [[nodiscard]] Timecode addFrames(std::int64_t n) const;  // wraps at 24h
    // "HH:MM:SS:FF", ';' before FF for drop-frame.
    [[nodiscard]] std::string toString() const;
    static std::optional<Timecode> parse(const std::string& s, FrameRate r);
    auto operator<=>(const Timecode& o) const {
        // Compare by position; rates are expected to match in show use.
        return totalFrames() <=> o.totalFrames();
    }
    bool operator==(const Timecode& o) const {
        return hours == o.hours && minutes == o.minutes && seconds == o.seconds &&
               frames == o.frames && rate == o.rate;
    }
};

// Deterministic internal clock: time only moves when advance() is called
// (the app feeds it real dt; tests feed exact dt). No wall-clock reads.
class InternalClock {
public:
    explicit InternalClock(FrameRate r = FrameRate::Fps25) : rate_(r) {}
    void setRate(FrameRate r) { rate_ = r; }
    [[nodiscard]] FrameRate rate() const { return rate_; }
    void start() { running_ = true; }
    void pause() { running_ = false; }
    void stop() { running_ = false; positionSec_ = 0.0; }
    void reset() { positionSec_ = 0.0; }
    [[nodiscard]] bool running() const { return running_; }
    void setSpeed(double s) { speed_ = s; }  // may be negative (rewind)
    [[nodiscard]] double speed() const { return speed_; }
    void setTimecode(const Timecode& tc);
    void seekSeconds(double s) { positionSec_ = s < 0 ? 0 : s; }
    // Advance by dt seconds (ignored while paused). Returns frames crossed.
    std::int64_t advance(double dtSeconds);
    [[nodiscard]] double positionSeconds() const { return positionSec_; }
    [[nodiscard]] Timecode now() const;
private:
    FrameRate rate_;
    bool running_ = false;
    double speed_ = 1.0;
    double positionSec_ = 0.0;
};

// ---- MTC -----------------------------------------------------------------
// Quarter-frame messages: 8 messages of {0xF1, (piece<<4)|nibble}.
[[nodiscard]] std::array<std::array<std::uint8_t, 2>, 8> mtcEncodeQuarterFrames(const Timecode& tc);
// Full-frame SysEx: F0 7F 7F 01 01 hr mn sc fr F7 (hr carries rate bits).
[[nodiscard]] std::array<std::uint8_t, 10> mtcEncodeFullFrame(const Timecode& tc);
[[nodiscard]] std::optional<Timecode> mtcDecodeFullFrame(std::span<const std::uint8_t> bytes);

class MtcDecoder {
public:
    // Feed one byte; returns a timecode when a full 0..7 quarter-frame
    // sequence (or a full-frame SysEx) completes. Resyncs on disorder.
    std::optional<Timecode> feed(std::uint8_t byte);
    std::optional<Timecode> feed(std::span<const std::uint8_t> bytes);
    void reset();
    [[nodiscard]] std::uint64_t decodedCount() const { return decoded_; }
    [[nodiscard]] std::uint64_t resyncCount() const { return resyncs_; }
private:
    int expectedPiece_ = 0;
    std::array<int, 8> nibbles_{};
    bool awaitingData_ = false;               // saw 0xF1
    std::vector<std::uint8_t> sysex_;         // collecting F0..F7
    std::uint64_t decoded_ = 0, resyncs_ = 0;
};

// ---- LTC (concept, from samples) ------------------------------------------
// 80-bit frame, bit 0 transmitted first, sync word in bits 64..79.
[[nodiscard]] std::array<bool, 80> ltcEncodeBits(const Timecode& tc);
[[nodiscard]] std::optional<Timecode> ltcDecodeBits(std::span<const bool> bits80, FrameRate r);
// Biphase-mark sample rendering of one frame (for loopback/testing/preview).
[[nodiscard]] std::vector<float> ltcRenderSamples(const Timecode& tc, double sampleRate,
                                                  float amplitude = 0.8f);
// Continuous multi-frame rendering (biphase level carries across frames,
// as in a real LTC stream; concatenating single frames would glitch).
[[nodiscard]] std::vector<float> ltcRenderStream(std::span<const Timecode> frames,
                                                 double sampleRate, float amplitude = 0.8f);

class LtcDecoder {
public:
    LtcDecoder(double sampleRate, FrameRate r) : sampleRate_(sampleRate), rate_(r) {}
    // Feed mono samples (any chunking, either polarity). Returns the most
    // recent complete frame decoded from this chunk, if any.
    std::optional<Timecode> feed(std::span<const float> samples);
    void reset();
    [[nodiscard]] std::uint64_t decodedCount() const { return decoded_; }
private:
    void pushBit(bool b, std::optional<Timecode>& out);
    double sampleRate_;
    FrameRate rate_;
    float prev_ = 0.0f;
    bool havePrev_ = false;
    std::uint64_t sampleIndex_ = 0;
    double lastCrossing_ = -1.0;   // fractional sample position
    bool pendingHalf_ = false;     // first half of a '1' bit seen
    std::vector<char> bits_;  // not vector<bool>: need contiguous access       // rolling bit buffer
    std::uint64_t decoded_ = 0;
};

}  // namespace lumen::show
