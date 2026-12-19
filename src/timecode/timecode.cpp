// LUMEN S23.01 — SMPTE LTC decode + generator. See timecode.hpp.
#include "lumen/timecode/timecode.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::timecode {
namespace {

constexpr std::array<std::uint8_t, 16> kSync = {
    0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 1};

int bcd(const std::array<std::uint8_t, 80>& b, int pos, int count) {
    int v = 0;
    for (int i = count - 1; i >= 0; --i) v = (v << 1) | (b[pos + i] & 1);
    return v;
}
void putBcd(std::array<std::uint8_t, 80>& b, int pos, int count, int v) {
    for (int i = 0; i < count; ++i) b[pos + i] = std::uint8_t((v >> i) & 1);
}

std::int64_t framesPerDay(Rate r) {
    return Timecode{23, 59, 59, nominalFps(r) - 1, r}.toFrameNumber() + 1;
}

}  // namespace

const char* toString(Rate r) {
    switch (r) {
        case Rate::Fps24: return "24";
        case Rate::Fps25: return "25";
        case Rate::Fps2997Drop: return "29.97 DF";
        case Rate::Fps30: return "30";
    }
    return "?";
}
int nominalFps(Rate r) {
    return r == Rate::Fps24 ? 24 : r == Rate::Fps25 ? 25 : 30;
}
double exactFps(Rate r) {
    return r == Rate::Fps2997Drop ? 30000.0 / 1001.0 : double(nominalFps(r));
}
bool isDropFrame(Rate r) { return r == Rate::Fps2997Drop; }

bool Timecode::valid() const {
    if (hours < 0 || hours > 23 || minutes < 0 || minutes > 59 ||
        seconds < 0 || seconds > 59 || frames < 0 ||
        frames >= nominalFps(rate))
        return false;
    // Dropped labels never exist: ;00 and ;01 at most minute starts.
    if (isDropFrame(rate) && seconds == 0 && frames < 2 && minutes % 10 != 0)
        return false;
    return true;
}

std::int64_t Timecode::toFrameNumber() const {
    std::int64_t n =
        ((std::int64_t(hours) * 60 + minutes) * 60 + seconds) *
            nominalFps(rate) +
        frames;
    if (isDropFrame(rate)) {
        std::int64_t totalMinutes = std::int64_t(hours) * 60 + minutes;
        n -= 2 * (totalMinutes - totalMinutes / 10);
    }
    return n;
}

Timecode Timecode::fromFrameNumber(std::int64_t n, Rate rate) {
    std::int64_t day = framesPerDay(rate);
    n %= day;
    if (n < 0) n += day;
    std::int64_t nominal = n;
    if (isDropFrame(rate)) {
        // 17982 real frames per 10 labelled minutes (18 labels dropped);
        // inside a block only the first minute keeps all 1800 labels.
        std::int64_t d = n / 17982, m = n % 17982;
        nominal = n + 18 * d + (m >= 2 ? 2 * ((m - 2) / 1798) : 0);
    }
    int fps = nominalFps(rate);
    Timecode tc;
    tc.rate = rate;
    tc.frames = int(nominal % fps);
    std::int64_t s = nominal / fps;
    tc.seconds = int(s % 60);
    tc.minutes = int((s / 60) % 60);
    tc.hours = int(s / 3600);
    return tc;
}

Timecode Timecode::addFrames(std::int64_t delta) const {
    return fromFrameNumber(toFrameNumber() + delta, rate);
}

std::string Timecode::toString() const {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%02d:%02d:%02d%c%02d", hours, minutes,
                  seconds, isDropFrame(rate) ? ';' : ':', frames);
    return buf;
}

std::optional<Timecode> Timecode::parse(const std::string& s, Rate rate) {
    int h, m, sec, f;
    char sep = ':';
    if (std::sscanf(s.c_str(), "%d:%d:%d%c%d", &h, &m, &sec, &sep, &f) != 5)
        return std::nullopt;
    if (sep == ';') rate = Rate::Fps2997Drop;
    else if (sep != ':') return std::nullopt;
    Timecode tc{h, m, sec, f, rate};
    if (!tc.valid()) return std::nullopt;
    return tc;
}

std::array<std::uint8_t, 80> bitsFor(const Timecode& tc,
                                     std::uint32_t userBits, bool colorFrame) {
    std::array<std::uint8_t, 80> b{};
    putBcd(b, 0, 4, tc.frames % 10);
    putBcd(b, 8, 2, tc.frames / 10);
    b[10] = isDropFrame(tc.rate) ? 1 : 0;
    b[11] = colorFrame ? 1 : 0;
    putBcd(b, 16, 4, tc.seconds % 10);
    putBcd(b, 24, 3, tc.seconds / 10);
    putBcd(b, 32, 4, tc.minutes % 10);
    putBcd(b, 40, 3, tc.minutes / 10);
    putBcd(b, 48, 4, tc.hours % 10);
    putBcd(b, 56, 2, tc.hours / 10);
    // Eight user-bit nibbles interleaved with the BCD fields.
    for (int g = 0; g < 8; ++g)
        putBcd(b, 4 + g * 8, 4, int((userBits >> (g * 4)) & 0xF));
    for (int i = 0; i < 16; ++i) b[64 + i] = kSync[i];
    return b;
}

// ---------------------------------------------------------------- decoder

Decoder::Decoder(Config cfg) : cfg_(cfg) {
    if (cfg_.sampleRate < 4000) cfg_.sampleRate = 48000;
    if (cfg_.freewheelFrames < 0) cfg_.freewheelFrames = 0;
    bitPeriod_ = expectedBitPeriod();
}

double Decoder::expectedBitPeriod() const {
    return cfg_.sampleRate / (exactFps(cfg_.hint) * 80.0);
}

void Decoder::reset() {
    samplePos_ = dc_ = prevY_ = peak_ = 0.0;
    havePrev_ = armed_ = pendingHalf_ = false;
    lastCross_ = -1.0;
    bitPeriod_ = expectedBitPeriod();
    bits_.clear();
    bitStarts_.clear();
    last_.reset();
    direction_ = 0;
    decoded_ = syncErrors_ = glitches_ = 0;
}

std::vector<Frame> Decoder::feed(std::span<const float> mono) {
    std::vector<Frame> out;
    const double sr = cfg_.sampleRate;
    const double dcAlpha = 1.0 - std::exp(-2.0 * M_PI * 15.0 / sr);
    const double peakDecay = std::exp(-1.0 / (0.05 * sr));
    for (float x : mono) {
        dc_ += (double(x) - dc_) * dcAlpha;  // strip DC offset
        double y = double(x) - dc_;
        peak_ = std::max(std::abs(y), peak_ * peakDecay);
        double thr = std::max(0.35 * peak_, 1e-6);
        if (std::abs(y) > thr && peak_ >= cfg_.minAmplitude) armed_ = true;
        if (havePrev_ && armed_ && peak_ >= cfg_.minAmplitude &&
            ((prevY_ < 0.0 && y >= 0.0) || (prevY_ > 0.0 && y <= 0.0))) {
            double frac = prevY_ / (prevY_ - y);  // linear zero crossing
            onCrossing(samplePos_ - 1.0 + frac, out);
            armed_ = std::abs(y) > thr;
        }
        prevY_ = y;
        havePrev_ = true;
        samplePos_ += 1.0;
    }
    return out;
}

std::vector<Frame> Decoder::feedInt16(std::span<const std::int16_t> mono) {
    std::vector<float> buf(mono.size());
    for (std::size_t i = 0; i < mono.size(); ++i)
        buf[i] = mono[i] / 32768.0f;
    return feed(buf);
}

void Decoder::advanceSilence(std::int64_t samples) {
    if (samples <= 0) return;
    samplePos_ += double(samples);
    peak_ = 0.0;
    armed_ = false;
    pendingHalf_ = false;
    lastCross_ = -1.0;  // next real crossing starts a fresh interval
    bits_.clear();
    bitStarts_.clear();
}

void Decoder::onCrossing(double t, std::vector<Frame>& out) {
    if (lastCross_ < 0.0) {
        // Stream starting near a bit boundary (generator/file start): the
        // time to the first transition tells us bit 0 (~T/2 => '1' mid-bit,
        // ~T => '0'), so the first frame is not lost. A mid-stream join
        // may guess wrong; sync search then simply re-locks a frame later.
        double T = bitPeriod_;
        if (t > 0.2 * T && t < 1.3 * T) {
            if (t < 0.72 * T) {
                pendingHalf_ = true;
                pendingStart_ = std::max(0.0, t - 0.5 * T);
                pendingDt_ = 0.5 * T;
            } else {
                pushBit(0, std::max(0.0, t - T), out);
            }
        }
        lastCross_ = t;
        return;
    }
    double dt = t - lastCross_;
    double T = bitPeriod_;
    if (dt < 0.28 * T) {  // noise spike near a transition: ignore it
        ++glitches_;
        return;
    }
    double start = lastCross_;
    lastCross_ = t;
    auto adapt = [&](double measured) {
        double lo = 0.55 * expectedBitPeriod();
        double hi = 1.6 * expectedBitPeriod();
        bitPeriod_ = std::clamp(0.97 * bitPeriod_ + 0.03 * measured, lo, hi);
    };
    if (dt < 0.72 * T) {  // half-bit interval
        if (pendingHalf_) {
            adapt(pendingDt_ + dt);
            pushBit(1, pendingStart_, out);
            pendingHalf_ = false;
        } else {
            pendingHalf_ = true;
            pendingStart_ = start;
            pendingDt_ = dt;
        }
    } else if (dt < 1.45 * T) {  // full-bit interval
        if (pendingHalf_) {
            // Half then full: the half was the tail of a '1' whose head we
            // joined mid-bit; emit that '1', then this '0'. Sync search
            // discards the possibly-shifted head.
            pushBit(1, pendingStart_, out);
            pendingHalf_ = false;
        }
        adapt(dt);
        pushBit(0, start, out);
    } else {  // gap / dropout: bit alignment is lost
        ++syncErrors_;
        pendingHalf_ = false;
        bits_.clear();
        bitStarts_.clear();
    }
}

void Decoder::pushBit(int bit, double start, std::vector<Frame>& out) {
    bits_.push_back(bit);
    bitStarts_.push_back(start);
    if (bits_.size() > 96) {
        bits_.erase(bits_.begin());
        bitStarts_.erase(bitStarts_.begin());
    }
    if (bits_.size() >= 80) trySync(out);
}

void Decoder::trySync(std::vector<Frame>& out) {
    std::size_t base = bits_.size() - 80;
    std::array<std::uint8_t, 80> b{};
    for (int i = 0; i < 80; ++i) b[i] = std::uint8_t(bits_[base + i]);
    bool fwd = true, rev = true;
    for (int i = 0; i < 16; ++i) {
        if (b[64 + i] != kSync[i]) fwd = false;
        if (b[i] != kSync[15 - i]) rev = false;  // reversed sync word
    }
    if (fwd) {
        emit(b, +1, out);
    } else if (rev) {
        std::array<std::uint8_t, 80> r{};
        for (int i = 0; i < 80; ++i) r[i] = b[79 - i];
        emit(r, -1, out);
    }
}

void Decoder::emit(const std::array<std::uint8_t, 80>& b, int dir,
                   std::vector<Frame>& out) {
    Frame fr;
    fr.dropFrame = b[10] != 0;
    fr.colorFrame = b[11] != 0;
    // Rate: DF flag is authoritative; otherwise snap the measured bit
    // period to 24/25/30 (29.97 non-DF is indistinguishable and labelled 30).
    double meas = measuredFps();
    Rate rate = cfg_.hint;
    if (fr.dropFrame) {
        rate = Rate::Fps2997Drop;
    } else {
        double best = 1e9;
        for (Rate r : {Rate::Fps24, Rate::Fps25, Rate::Fps30}) {
            double err = std::abs(meas - exactFps(r)) / exactFps(r);
            if (err < best) { best = err; rate = r; }
        }
        if (best > 0.06) rate = cfg_.hint;
    }
    fr.tc = Timecode{bcd(b, 48, 4) + 10 * bcd(b, 56, 2),
                     bcd(b, 32, 4) + 10 * bcd(b, 40, 3),
                     bcd(b, 16, 4) + 10 * bcd(b, 24, 3),
                     bcd(b, 0, 4) + 10 * bcd(b, 8, 2), rate};
    if (!fr.tc.valid()) {  // sync-shaped noise, not a frame
        ++syncErrors_;
        return;
    }
    for (int g = 0; g < 8; ++g)
        fr.userBits |= std::uint32_t(bcd(b, 4 + g * 8, 4)) << (g * 4);
    fr.measuredFps = meas;
    std::size_t base = bits_.size() - 80;
    fr.startSample = bitStarts_[base];
    fr.endSample = fr.startSample + 80.0 * bitPeriod_;
    if (last_) {
        std::int64_t delta =
            fr.tc.toFrameNumber() - last_->tc.toFrameNumber();
        std::int64_t day = framesPerDay(rate);
        if (delta > day / 2) delta -= day;
        if (delta < -day / 2) delta += day;
        fr.direction = delta > 0 ? 1 : delta < 0 ? -1 : dir;
    } else {
        fr.direction = dir;
    }
    // Frame-to-frame period is far less noisy than single intervals:
    // use it to refine the bit-period (hence measured-fps) estimate.
    if (last_ && fr.startSample > last_->startSample) {
        std::int64_t delta = fr.tc.toFrameNumber() - last_->tc.toFrameNumber();
        if (delta != 0 && std::abs(delta) <= 4) {
            double period = (fr.startSample - last_->startSample) /
                            (80.0 * double(std::abs(delta)));
            double lo = 0.55 * expectedBitPeriod();
            double hi = 1.6 * expectedBitPeriod();
            if (period > lo && period < hi)
                bitPeriod_ = 0.7 * bitPeriod_ + 0.3 * period;
            fr.measuredFps = measuredFps();
        }
    }
    direction_ = fr.direction;
    last_ = fr;
    ++decoded_;
    out.push_back(fr);
    bits_.clear();  // next frame starts fresh; rolling search re-locks on error
    bitStarts_.clear();
}

std::vector<Frame> Decoder::flush() {
    std::vector<Frame> out;
    if (pendingHalf_) {
        pushBit(1, pendingStart_, out);
        pendingHalf_ = false;
    }
    return out;
}

double Decoder::measuredFps() const {
    return cfg_.sampleRate / (80.0 * bitPeriod_);
}

LockState Decoder::state() const {
    if (!last_) return LockState::Unlocked;
    double ageFrames = (samplePos_ - last_->endSample) / (80.0 * bitPeriod_);
    if (ageFrames <= 2.5) return LockState::Locked;
    if (ageFrames <= cfg_.freewheelFrames) return LockState::Freewheel;
    return LockState::Unlocked;
}

std::optional<Timecode> Decoder::currentTc() const {
    if (!last_ || state() == LockState::Unlocked) return std::nullopt;
    double elapsed = (samplePos_ - last_->endSample) / (80.0 * bitPeriod_);
    std::int64_t whole = std::int64_t(std::floor(std::max(0.0, elapsed)));
    int dir = direction_ == 0 ? 1 : direction_;
    return last_->tc.addFrames(dir * whole);
}

// ---------------------------------------------------------------- encoder

std::vector<float> encode(const Timecode& start, int frameCount,
                          int sampleRate, float amplitude,
                          std::uint32_t userBits, int direction,
                          bool colorFrame) {
    if (frameCount <= 0 || sampleRate < 4000 || !start.valid()) return {};
    double T = sampleRate / (exactFps(start.rate) * 80.0);
    std::vector<std::uint8_t> bits;
    bits.reserve(std::size_t(frameCount) * 80);
    for (int f = 0; f < frameCount; ++f) {
        auto fb = bitsFor(start.addFrames(direction < 0 ? -f : f), userBits,
                          colorFrame);
        if (direction < 0) std::reverse(fb.begin(), fb.end());
        bits.insert(bits.end(), fb.begin(), fb.end());
    }
    // Transition times: every bit boundary, plus mid-bit for '1' bits.
    std::vector<double> trans;
    for (std::size_t k = 0; k < bits.size(); ++k) {
        if (k > 0) trans.push_back(double(k) * T);
        if (bits[k]) trans.push_back((double(k) + 0.5) * T);
    }
    std::size_t total = std::size_t(std::llround(double(bits.size()) * T));
    std::vector<float> out(total);
    float level = -amplitude;
    std::size_t ti = 0;
    for (std::size_t i = 0; i < total; ++i) {
        double t = double(i) + 0.5;  // sample centre
        while (ti < trans.size() && trans[ti] <= t) {
            level = -level;
            ++ti;
        }
        out[i] = level;
    }
    return out;
}

std::vector<std::int16_t> encodeInt16(const Timecode& start, int frameCount,
                                      int sampleRate, float amplitude,
                                      std::uint32_t userBits, int direction) {
    auto f = encode(start, frameCount, sampleRate, amplitude, userBits,
                    direction);
    std::vector<std::int16_t> out(f.size());
    for (std::size_t i = 0; i < f.size(); ++i)
        out[i] = std::int16_t(std::clamp(f[i], -1.0f, 1.0f) * 32767.0f);
    return out;
}

}  // namespace lumen::timecode
