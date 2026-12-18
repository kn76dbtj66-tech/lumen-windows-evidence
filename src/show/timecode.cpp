// LUMEN show-control timecode implementation. See timecode.hpp.
// Demo/virtual only: no MIDI/audio hardware is touched.
#include "lumen/show/timecode.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::show {

double fpsValue(FrameRate r) {
    switch (r) {
        case FrameRate::Fps24: return 24.0;
        case FrameRate::Fps25: return 25.0;
        case FrameRate::Fps2997Drop: return 30000.0 / 1001.0;
        case FrameRate::Fps30: return 30.0;
    }
    return 25.0;
}
int nominalFps(FrameRate r) { return r == FrameRate::Fps24 ? 24 : r == FrameRate::Fps25 ? 25 : 30; }
bool isDropFrame(FrameRate r) { return r == FrameRate::Fps2997Drop; }
int mtcRateCode(FrameRate r) {
    switch (r) {
        case FrameRate::Fps24: return 0;
        case FrameRate::Fps25: return 1;
        case FrameRate::Fps2997Drop: return 2;
        case FrameRate::Fps30: return 3;
    }
    return 1;
}
std::optional<FrameRate> frameRateFromMtcCode(int code) {
    switch (code) {
        case 0: return FrameRate::Fps24;
        case 1: return FrameRate::Fps25;
        case 2: return FrameRate::Fps2997Drop;
        case 3: return FrameRate::Fps30;
        default: return std::nullopt;
    }
}

bool Timecode::valid() const {
    if (hours < 0 || hours > 23 || minutes < 0 || minutes > 59 ||
        seconds < 0 || seconds > 59 || frames < 0 || frames >= nominalFps(rate))
        return false;
    // Drop-frame: frame numbers 0 and 1 are skipped at the start of every
    // minute except multiples of ten.
    if (dropFrame() && seconds == 0 && frames < 2 && (minutes % 10) != 0) return false;
    return true;
}

std::int64_t Timecode::totalFrames() const {
    const std::int64_t nominal = nominalFps(rate);
    std::int64_t total = ((std::int64_t(hours) * 60 + minutes) * 60 + seconds) * nominal + frames;
    if (dropFrame()) {
        const std::int64_t totalMinutes = std::int64_t(hours) * 60 + minutes;
        total -= 2 * (totalMinutes - totalMinutes / 10);
    }
    return total;
}

std::optional<Timecode> Timecode::fromTotalFrames(std::int64_t n, FrameRate r) {
    if (n < 0) return std::nullopt;
    const std::int64_t nominal = nominalFps(r);
    std::int64_t frameNumber = n;
    if (isDropFrame(r)) {
        // Standard drop-frame inversion (17982 frames per 10 minutes).
        const std::int64_t d = n / 17982;
        const std::int64_t m = n % 17982;
        frameNumber = n + 18 * d + (m >= 2 ? 2 * ((m - 2) / 1798) : 0);
    }
    Timecode tc;
    tc.rate = r;
    tc.frames = int(frameNumber % nominal);
    std::int64_t s = frameNumber / nominal;
    tc.seconds = int(s % 60);
    tc.minutes = int((s / 60) % 60);
    tc.hours = int((s / 3600) % 24);
    if (!tc.valid()) return std::nullopt;
    return tc;
}

Timecode Timecode::addFrames(std::int64_t n) const {
    const std::int64_t day = Timecode{23, 59, 59, nominalFps(rate) - 1, rate}.totalFrames() + 1;
    std::int64_t t = (totalFrames() + n) % day;
    if (t < 0) t += day;
    return fromTotalFrames(t, rate).value_or(Timecode{0, 0, 0, 0, rate});
}

std::string Timecode::toString() const {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%02d:%02d:%02d%c%02d", hours, minutes, seconds,
                  dropFrame() ? ';' : ':', frames);
    return buf;
}

std::optional<Timecode> Timecode::parse(const std::string& s, FrameRate r) {
    int h, m, sec, f;
    char sep = ':';
    if (std::sscanf(s.c_str(), "%d:%d:%d%c%d", &h, &m, &sec, &sep, &f) != 5)
        return std::nullopt;
    if (sep != ':' && sep != ';') return std::nullopt;
    Timecode tc{h, m, sec, f, r};
    if (!tc.valid()) return std::nullopt;
    return tc;
}

// ---- internal clock --------------------------------------------------------
void InternalClock::setTimecode(const Timecode& tc) { positionSec_ = tc.toSeconds(); }

std::int64_t InternalClock::advance(double dtSeconds) {
    if (!running_ || dtSeconds == 0.0) return 0;
    const std::int64_t before = now().totalFrames();
    positionSec_ += dtSeconds * speed_;
    if (positionSec_ < 0) positionSec_ = 0;
    return now().totalFrames() - before;
}

Timecode InternalClock::now() const {
    const auto frames = std::int64_t(std::floor(positionSec_ * fpsValue(rate_)));
    const std::int64_t day = Timecode{23, 59, 59, nominalFps(rate_) - 1, rate_}.totalFrames() + 1;
    return Timecode::fromTotalFrames(frames % day, rate_).value_or(Timecode{0, 0, 0, 0, rate_});
}

// ---- MTC -------------------------------------------------------------------
std::array<std::array<std::uint8_t, 2>, 8> mtcEncodeQuarterFrames(const Timecode& tc) {
    const int nib[8] = {tc.frames & 0xF, (tc.frames >> 4) & 0x1,
                        tc.seconds & 0xF, (tc.seconds >> 4) & 0x3,
                        tc.minutes & 0xF, (tc.minutes >> 4) & 0x3,
                        tc.hours & 0xF, ((tc.hours >> 4) & 0x1) | (mtcRateCode(tc.rate) << 1)};
    std::array<std::array<std::uint8_t, 2>, 8> out{};
    for (int i = 0; i < 8; ++i)
        out[i] = {0xF1, std::uint8_t((i << 4) | nib[i])};
    return out;
}

std::array<std::uint8_t, 10> mtcEncodeFullFrame(const Timecode& tc) {
    return {0xF0, 0x7F, 0x7F, 0x01, 0x01,
            std::uint8_t((mtcRateCode(tc.rate) << 5) | (tc.hours & 0x1F)),
            std::uint8_t(tc.minutes & 0x3F), std::uint8_t(tc.seconds & 0x3F),
            std::uint8_t(tc.frames & 0x1F), 0xF7};
}

std::optional<Timecode> mtcDecodeFullFrame(std::span<const std::uint8_t> b) {
    if (b.size() != 10 || b[0] != 0xF0 || b[1] != 0x7F || b[3] != 0x01 || b[4] != 0x01 ||
        b[9] != 0xF7)
        return std::nullopt;
    auto rate = frameRateFromMtcCode((b[5] >> 5) & 0x3);
    if (!rate) return std::nullopt;
    Timecode tc{b[5] & 0x1F, b[6] & 0x3F, b[7] & 0x3F, b[8] & 0x1F, *rate};
    if (!tc.valid()) return std::nullopt;
    return tc;
}

void MtcDecoder::reset() {
    expectedPiece_ = 0;
    awaitingData_ = false;
    sysex_.clear();
}

std::optional<Timecode> MtcDecoder::feed(std::span<const std::uint8_t> bytes) {
    std::optional<Timecode> out;
    for (auto b : bytes)
        if (auto tc = feed(b)) out = tc;
    return out;
}

std::optional<Timecode> MtcDecoder::feed(std::uint8_t byte) {
    if (!sysex_.empty() || byte == 0xF0) {
        sysex_.push_back(byte);
        if (byte == 0xF7) {
            auto tc = mtcDecodeFullFrame(sysex_);
            sysex_.clear();
            if (tc) { ++decoded_; return tc; }
        }
        if (sysex_.size() > 32) sysex_.clear();  // runaway: resync
        return std::nullopt;
    }
    if (byte == 0xF1) { awaitingData_ = true; return std::nullopt; }
    if (!awaitingData_) return std::nullopt;      // stray data byte: ignore
    awaitingData_ = false;
    const int piece = (byte >> 4) & 0x7;
    const int nibble = byte & 0xF;
    if (piece != expectedPiece_) {
        ++resyncs_;
        expectedPiece_ = 0;
        if (piece != 0) return std::nullopt;
    }
    nibbles_[piece] = nibble;
    expectedPiece_ = piece + 1;
    if (piece != 7) return std::nullopt;
    expectedPiece_ = 0;
    auto rate = frameRateFromMtcCode((nibbles_[7] >> 1) & 0x3);
    if (!rate) return std::nullopt;
    Timecode tc{nibbles_[6] | ((nibbles_[7] & 0x1) << 4),
                nibbles_[4] | ((nibbles_[5] & 0x3) << 4),
                nibbles_[2] | ((nibbles_[3] & 0x3) << 4),
                nibbles_[0] | ((nibbles_[1] & 0x1) << 4), *rate};
    if (!tc.valid()) return std::nullopt;
    ++decoded_;
    return tc;
}

// ---- LTC -------------------------------------------------------------------
namespace {
void putBcd(std::array<bool, 80>& bits, int pos, int value, int width) {
    for (int i = 0; i < width; ++i) bits[pos + i] = (value >> i) & 1;
}
int getBcd(std::span<const bool> bits, int pos, int width) {
    int v = 0;
    for (int i = 0; i < width; ++i) if (bits[pos + i]) v |= 1 << i;
    return v;
}
constexpr std::array<bool, 16> kLtcSync = {0,0,1,1,1,1,1,1,1,1,1,1,1,1,0,1};
}  // namespace

std::array<bool, 80> ltcEncodeBits(const Timecode& tc) {
    std::array<bool, 80> bits{};
    putBcd(bits, 0, tc.frames % 10, 4);
    putBcd(bits, 8, tc.frames / 10, 2);
    bits[10] = tc.dropFrame();
    putBcd(bits, 16, tc.seconds % 10, 4);
    putBcd(bits, 24, tc.seconds / 10, 3);
    putBcd(bits, 32, tc.minutes % 10, 4);
    putBcd(bits, 40, tc.minutes / 10, 3);
    putBcd(bits, 48, tc.hours % 10, 4);
    putBcd(bits, 56, tc.hours / 10, 2);
    for (int i = 0; i < 16; ++i) bits[64 + i] = kLtcSync[i];
    return bits;
}

std::optional<Timecode> ltcDecodeBits(std::span<const bool> b, FrameRate r) {
    if (b.size() < 80) return std::nullopt;
    for (int i = 0; i < 16; ++i)
        if (b[64 + i] != kLtcSync[i]) return std::nullopt;
    Timecode tc{getBcd(b, 48, 4) + 10 * getBcd(b, 56, 2),
                getBcd(b, 32, 4) + 10 * getBcd(b, 40, 3),
                getBcd(b, 16, 4) + 10 * getBcd(b, 24, 3),
                getBcd(b, 0, 4) + 10 * getBcd(b, 8, 2), r};
    if (!tc.valid()) return std::nullopt;
    return tc;
}

namespace {
std::vector<float> renderBits(const std::vector<bool>& bits, double fps,
                              double sampleRate, float amplitude) {
    const double bitPeriod = sampleRate / (fps * 80.0);
    const std::size_t count = std::size_t(std::llround(bitPeriod * double(bits.size())));
    std::vector<float> out(count);
    // Prefix count of '1' bits for transition parity.
    std::vector<int> onesBefore(bits.size() + 1, 0);
    for (std::size_t i = 0; i < bits.size(); ++i)
        onesBefore[i + 1] = onesBefore[i] + (bits[i] ? 1 : 0);
    // Biphase-mark: toggle at every bit boundary, plus mid-bit for a '1'.
    for (std::size_t i = 0; i < count; ++i) {
        const double pos = (double(i) + 0.5) / bitPeriod;  // in bit units
        const int bit = std::min(int(bits.size()) - 1, int(pos));
        int transitions = bit + 1 + onesBefore[bit];
        if (bits[bit] && (pos - bit) >= 0.5) ++transitions;
        out[i] = (transitions % 2 == 0) ? amplitude : -amplitude;
    }
    return out;
}
}  // namespace

std::vector<float> ltcRenderSamples(const Timecode& tc, double sampleRate, float amplitude) {
    auto bits = ltcEncodeBits(tc);
    return renderBits(std::vector<bool>(bits.begin(), bits.end()), fpsValue(tc.rate),
                      sampleRate, amplitude);
}

std::vector<float> ltcRenderStream(std::span<const Timecode> frames, double sampleRate,
                                   float amplitude) {
    if (frames.empty()) return {};
    std::vector<bool> bits;
    bits.reserve(frames.size() * 80);
    for (auto& tc : frames) {
        auto b = ltcEncodeBits(tc);
        bits.insert(bits.end(), b.begin(), b.end());
    }
    return renderBits(bits, fpsValue(frames[0].rate), sampleRate, amplitude);
}

void LtcDecoder::reset() {
    havePrev_ = false;
    sampleIndex_ = 0;
    lastCrossing_ = -1.0;
    pendingHalf_ = false;
    bits_.clear();
}

void LtcDecoder::pushBit(bool b, std::optional<Timecode>& out) {
    bits_.push_back(b ? 1 : 0);
    // Search for the sync word anywhere (recovers alignment after joining
    // mid-stream or a glitch, instead of assuming 80-bit phase).
    for (std::size_t p = 64; p + 16 <= bits_.size(); ++p) {
        bool match = true;
        for (int i = 0; i < 16; ++i)
            if ((bits_[p + i] != 0) != kLtcSync[i]) { match = false; break; }
        if (!match) continue;
        std::array<bool, 80> frame{};
        for (int i = 0; i < 80; ++i) frame[i] = bits_[p - 64 + i] != 0;
        if (auto tc = ltcDecodeBits(frame, rate_)) {
            out = tc;
            ++decoded_;
            bits_.erase(bits_.begin(), bits_.begin() + std::ptrdiff_t(p + 16));
            return;
        }
    }
    if (bits_.size() > 240) bits_.erase(bits_.begin(), bits_.begin() + 160);
}

std::optional<Timecode> LtcDecoder::feed(std::span<const float> samples) {
    std::optional<Timecode> out;
    const double bitPeriod = sampleRate_ / (fpsValue(rate_) * 80.0);
    for (float s : samples) {
        if (havePrev_ && ((prev_ < 0 && s >= 0) || (prev_ > 0 && s <= 0)) && prev_ != s) {
            // Interpolated zero-crossing position.
            const double frac = double(prev_) / (double(prev_) - double(s));
            const double crossing = double(sampleIndex_ - 1) + frac;
            if (lastCrossing_ >= 0) {
                const double interval = crossing - lastCrossing_;
                if (interval > bitPeriod * 0.75 && interval < bitPeriod * 1.35) {
                    if (pendingHalf_) { pendingHalf_ = false; }  // resync
                    pushBit(false, out);
                } else if (interval > bitPeriod * 0.28 && interval < bitPeriod * 0.75) {
                    if (pendingHalf_) { pendingHalf_ = false; pushBit(true, out); }
                    else pendingHalf_ = true;
                } else {
                    pendingHalf_ = false;  // gap/glitch: drop partial bit
                }
            }
            lastCrossing_ = crossing;
        }
        prev_ = s;
        havePrev_ = true;
        ++sampleIndex_;
    }
    return out;
}

}  // namespace lumen::show
