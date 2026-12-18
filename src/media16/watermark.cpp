// LUMEN media16 — watermarking / steganalysis implementation.
#include "lumen/media16/watermark.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <sstream>

namespace lumen::media16 {
namespace {
std::uint32_t hash32(std::uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15;
    x *= 0x846ca68bu; x ^= x >> 16;
    return x;
}
// Deterministic +/-1 spread sequence value for pixel i under a key.
double pn(std::size_t i, std::uint32_t key) {
    return (hash32(key ^ std::uint32_t(i * 2654435761u)) & 1u) ? 1.0 : -1.0;
}
std::uint8_t clampByte(double v) {
    return std::uint8_t(std::clamp(std::lround(v), 0L, 255L));
}
bool finite(double v) { return std::isfinite(v); }
constexpr std::size_t kHeaderBytes = 12;  // magic4 + len4 + crc4
constexpr char kMagic[4] = {'L', 'M', '1', '6'};

// Visit order over (pixel, channel) slots. Key 0 = sequential; otherwise a
// Fisher-Yates permutation seeded by the key (same order embed/extract).
std::vector<std::size_t> slotOrder(std::size_t slots, std::uint32_t key) {
    std::vector<std::size_t> order(slots);
    for (std::size_t i = 0; i < slots; ++i) order[i] = i;
    if (key == 0) return order;
    std::uint32_t s = key;
    for (std::size_t i = slots; i > 1; --i) {
        s = s * 1664525u + 1013904223u;
        std::swap(order[i - 1], order[(s >> 8) % i]);
    }
    return order;
}
}  // namespace

std::uint32_t watermarkCrc32(const std::uint8_t* data, std::size_t n) {
    static const std::array<std::uint32_t, 256> table = [] {
        std::array<std::uint32_t, 256> t{};
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k)
                c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            t[i] = c;
        }
        return t;
    }();
    std::uint32_t crc = 0xFFFFFFFFu;
    for (std::size_t i = 0; i < n; ++i)
        crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}
std::uint32_t watermarkCrc32(const std::vector<std::uint8_t>& data) {
    return watermarkCrc32(data.data(), data.size());
}

std::string toString(WatermarkMethod m) {
    return m == WatermarkMethod::Lsb ? "lsb" : "spread-spectrum";
}
std::optional<WatermarkMethod> watermarkMethodFromString(const std::string& s) {
    if (s == "lsb") return WatermarkMethod::Lsb;
    if (s == "spread-spectrum" || s == "spread") return WatermarkMethod::SpreadSpectrum;
    return std::nullopt;
}
std::vector<std::string> LsbOptions::validate() const {
    std::vector<std::string> e;
    if (bitsPerChannel < 1 || bitsPerChannel > 3)
        e.push_back("bitsPerChannel 1..3");
    return e;
}
std::size_t lsbCapacityBytes(const ledvideo::Frame& f, const LsbOptions& o) {
    if (!f.valid() || !o.validate().empty()) return 0;
    std::size_t bits = f.pixelCount() * 3 * std::size_t(o.bitsPerChannel);
    std::size_t bytes = bits / 8;
    return bytes > kHeaderBytes ? bytes - kHeaderBytes : 0;
}
std::optional<ledvideo::Frame> embedLsb(
    const ledvideo::Frame& f, const std::vector<std::uint8_t>& payload,
    const LsbOptions& o) {
    if (payload.size() > lsbCapacityBytes(f, o)) return std::nullopt;
    std::vector<std::uint8_t> stream;
    stream.insert(stream.end(), kMagic, kMagic + 4);
    std::uint32_t len = std::uint32_t(payload.size());
    std::uint32_t crc = watermarkCrc32(payload);
    for (int i = 0; i < 4; ++i) stream.push_back(std::uint8_t(len >> (8 * i)));
    for (int i = 0; i < 4; ++i) stream.push_back(std::uint8_t(crc >> (8 * i)));
    stream.insert(stream.end(), payload.begin(), payload.end());

    ledvideo::Frame out = f;
    std::size_t slots = f.pixelCount() * 3;
    auto order = slotOrder(slots, o.key);
    std::size_t totalBits = stream.size() * 8;
    std::size_t bitPos = 0;
    std::uint8_t mask = std::uint8_t((1 << o.bitsPerChannel) - 1);
    for (std::size_t slot : order) {
        if (bitPos >= totalBits) break;
        std::uint8_t chunk = 0;
        for (int b = 0; b < o.bitsPerChannel && bitPos < totalBits; ++b, ++bitPos)
            if ((stream[bitPos / 8] >> (bitPos % 8)) & 1)
                chunk |= std::uint8_t(1 << b);
        auto& px = out.pixels()[slot / 3];
        std::uint8_t* ch = slot % 3 == 0 ? &px.r : slot % 3 == 1 ? &px.g : &px.b;
        *ch = std::uint8_t((*ch & ~mask) | chunk);
    }
    return out;
}
std::optional<std::vector<std::uint8_t>> extractLsb(const ledvideo::Frame& f,
                                                    const LsbOptions& o) {
    if (!f.valid() || !o.validate().empty()) return std::nullopt;
    std::size_t slots = f.pixelCount() * 3;
    auto order = slotOrder(slots, o.key);
    std::size_t capacity = slots * std::size_t(o.bitsPerChannel) / 8;
    if (capacity < kHeaderBytes) return std::nullopt;
    std::vector<std::uint8_t> stream(capacity, 0);
    std::size_t bitPos = 0, totalBits = capacity * 8;
    std::uint8_t mask = std::uint8_t((1 << o.bitsPerChannel) - 1);
    for (std::size_t slot : order) {
        if (bitPos >= totalBits) break;
        const auto& px = f.pixels()[slot / 3];
        std::uint8_t ch = slot % 3 == 0 ? px.r : slot % 3 == 1 ? px.g : px.b;
        std::uint8_t chunk = ch & mask;
        for (int b = 0; b < o.bitsPerChannel && bitPos < totalBits; ++b, ++bitPos)
            if ((chunk >> b) & 1)
                stream[bitPos / 8] |= std::uint8_t(1 << (bitPos % 8));
    }
    if (!std::equal(kMagic, kMagic + 4, stream.begin())) return std::nullopt;
    std::uint32_t len = 0, crc = 0;
    for (int i = 0; i < 4; ++i) len |= std::uint32_t(stream[4 + i]) << (8 * i);
    for (int i = 0; i < 4; ++i) crc |= std::uint32_t(stream[8 + i]) << (8 * i);
    if (len > capacity - kHeaderBytes) return std::nullopt;
    std::vector<std::uint8_t> payload(stream.begin() + kHeaderBytes,
                                      stream.begin() + kHeaderBytes + len);
    if (watermarkCrc32(payload) != crc) return std::nullopt;
    return payload;
}

double framePsnrDb(const ledvideo::Frame& a, const ledvideo::Frame& b) {
    if (!a.valid() || !b.valid() || a.width() != b.width() ||
        a.height() != b.height())
        return 0;
    double mse = 0;
    for (std::size_t i = 0; i < a.pixelCount(); ++i) {
        for (int c = 0; c < 3; ++c) {
            double d = double(c == 0 ? a.pixels()[i].r
                                : c == 1 ? a.pixels()[i].g
                                         : a.pixels()[i].b) -
                       double(c == 0 ? b.pixels()[i].r
                                : c == 1 ? b.pixels()[i].g
                                         : b.pixels()[i].b);
            mse += d * d;
        }
    }
    mse /= double(a.pixelCount() * 3);
    if (mse <= 0) return 1e9;
    return 10.0 * std::log10(255.0 * 255.0 / mse);
}
int frameMaxDelta(const ledvideo::Frame& a, const ledvideo::Frame& b) {
    if (!a.valid() || !b.valid() || a.pixelCount() != b.pixelCount()) return -1;
    int m = 0;
    for (std::size_t i = 0; i < a.pixelCount(); ++i) {
        m = std::max(m, std::abs(int(a.pixels()[i].r) - b.pixels()[i].r));
        m = std::max(m, std::abs(int(a.pixels()[i].g) - b.pixels()[i].g));
        m = std::max(m, std::abs(int(a.pixels()[i].b) - b.pixels()[i].b));
    }
    return m;
}
double frameMeanAbsDelta(const ledvideo::Frame& a, const ledvideo::Frame& b) {
    if (!a.valid() || !b.valid() || a.pixelCount() != b.pixelCount() ||
        a.pixelCount() == 0)
        return -1;
    double s = 0;
    for (std::size_t i = 0; i < a.pixelCount(); ++i) {
        s += std::abs(int(a.pixels()[i].r) - b.pixels()[i].r);
        s += std::abs(int(a.pixels()[i].g) - b.pixels()[i].g);
        s += std::abs(int(a.pixels()[i].b) - b.pixels()[i].b);
    }
    return s / double(a.pixelCount() * 3);
}

// ---- spread spectrum ----------------------------------------------------------
std::vector<std::string> SpreadOptions::validate() const {
    std::vector<std::string> e;
    if (!finite(strength) || strength < 0.5 || strength > 32)
        e.push_back("strength 0.5..32");
    return e;
}
namespace {
ledvideo::Frame addSpread(const ledvideo::Frame& f, const SpreadOptions& o,
                          const std::array<double, 32>* bitSigns) {
    ledvideo::Frame out = f;
    for (std::size_t i = 0; i < out.pixelCount(); ++i) {
        double sign = 1.0;
        if (bitSigns) {
            std::size_t group = hash32(o.key ^ 0x9E3779B9u ^
                                       std::uint32_t(i * 40503u)) % 32;
            sign = (*bitSigns)[group];
        }
        double d = sign * o.strength * pn(i, o.key);
        auto& p = out.pixels()[i];
        p.r = clampByte(p.r + d);
        p.g = clampByte(p.g + d);
        p.b = clampByte(p.b + d);
    }
    return out;
}
// Correlation of luminance (mean-removed) with the keyed PN sequence,
// optionally restricted to one bit group.
double spreadCorr(const ledvideo::Frame& f, const SpreadOptions& o,
                  int group, std::size_t* countOut) {
    double mean = 0;
    std::size_t n = 0;
    auto inGroup = [&](std::size_t i) {
        return group < 0 ||
               int(hash32(o.key ^ 0x9E3779B9u ^ std::uint32_t(i * 40503u)) % 32) == group;
    };
    for (std::size_t i = 0; i < f.pixelCount(); ++i)
        if (inGroup(i)) { mean += f.pixels()[i].luminance() * 255.0; ++n; }
    if (countOut) *countOut = n;
    if (n == 0) return 0;
    mean /= double(n);
    double acc = 0;
    for (std::size_t i = 0; i < f.pixelCount(); ++i)
        if (inGroup(i))
            acc += (f.pixels()[i].luminance() * 255.0 - mean) * pn(i, o.key);
    return acc / double(n);  // ~= strength when the mark is present
}
double scoreFromCorr(double corr, double strength) {
    // corr ~= strength for a clean mark, ~0 for no/wrong key. Map with a
    // soft knee at half strength.
    double half = std::max(0.25, strength * 0.5);
    return std::clamp(0.5 + 0.5 * (corr - half) / half, 0.0, 1.0);
}
}  // namespace
std::optional<ledvideo::Frame> embedSpreadMark(const ledvideo::Frame& f,
                                               const SpreadOptions& o) {
    if (!f.valid() || f.pixelCount() < 256 || !o.validate().empty())
        return std::nullopt;
    return addSpread(f, o, nullptr);
}
SpreadDetection detectSpreadMark(const ledvideo::Frame& f,
                                 const SpreadOptions& o) {
    SpreadDetection d;
    if (!f.valid() || !o.validate().empty()) return d;
    d.correlation = spreadCorr(f, o, -1, nullptr);
    d.score = scoreFromCorr(d.correlation, o.strength);
    d.present = d.score >= 0.5;
    return d;
}
std::optional<ledvideo::Frame> embedSpreadMessage(const ledvideo::Frame& f,
                                                  std::uint32_t message,
                                                  const SpreadOptions& o) {
    if (!f.valid() || f.pixelCount() < kSpreadMessageMinPixels ||
        !o.validate().empty())
        return std::nullopt;
    std::array<double, 32> signs{};
    for (int b = 0; b < 32; ++b)
        signs[std::size_t(b)] = ((message >> b) & 1u) ? 1.0 : -1.0;
    return addSpread(f, o, &signs);
}
std::optional<SpreadMessage> extractSpreadMessage(const ledvideo::Frame& f,
                                                  const SpreadOptions& o) {
    if (!f.valid() || f.pixelCount() < kSpreadMessageMinPixels ||
        !o.validate().empty())
        return std::nullopt;
    SpreadMessage m;
    double confSum = 0, weakest = 2;
    for (int b = 0; b < 32; ++b) {
        double corr = spreadCorr(f, o, b, nullptr);
        if (corr > 0) m.message |= (1u << b);
        double conf = std::clamp(std::abs(corr) / std::max(0.5, o.strength),
                                 0.0, 1.0);
        confSum += conf;
        if (conf < weakest) { weakest = conf; m.weakestBit = b; }
    }
    m.meanConfidence = confSum / 32.0;
    return m;
}

// ---- attacks ------------------------------------------------------------------
ledvideo::Frame simulateBrightness(const ledvideo::Frame& f, double delta) {
    if (!f.valid() || !finite(delta)) return {};
    ledvideo::Frame out = f;
    for (auto& p : out.pixels()) {
        p.r = clampByte(p.r + delta);
        p.g = clampByte(p.g + delta);
        p.b = clampByte(p.b + delta);
    }
    return out;
}
ledvideo::Frame simulateNoise(const ledvideo::Frame& f, double sigma,
                              std::uint32_t seed) {
    if (!f.valid() || !finite(sigma) || sigma < 0) return {};
    ledvideo::Frame out = f;
    std::uint32_t s = seed ? seed : 1;
    auto gauss = [&] {  // Box-Muller
        auto uni = [&] {
            s = s * 1664525u + 1013904223u;
            return (double(s >> 8) + 1.0) / 16777217.0;
        };
        return std::sqrt(-2.0 * std::log(uni())) *
               std::cos(6.283185307179586 * uni());
    };
    for (auto& p : out.pixels()) {
        double d = gauss() * sigma;
        p.r = clampByte(p.r + d);
        p.g = clampByte(p.g + d);
        p.b = clampByte(p.b + d);
    }
    return out;
}
ledvideo::Frame simulateQuantize(const ledvideo::Frame& f, int levels) {
    if (!f.valid() || levels < 2 || levels > 256) return {};
    ledvideo::Frame out = f;
    double step = 255.0 / (levels - 1);
    auto q = [&](std::uint8_t v) { return clampByte(std::lround(v / step) * step); };
    for (auto& p : out.pixels()) { p.r = q(p.r); p.g = q(p.g); p.b = q(p.b); }
    return out;
}
ledvideo::Frame simulateBlur3(const ledvideo::Frame& f) {
    if (!f.valid()) return {};
    ledvideo::Frame out = f;
    int w = f.width(), h = f.height();
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double r = 0, g = 0, b = 0;
            int n = 0;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    int xx = std::clamp(x + dx, 0, w - 1);
                    int yy = std::clamp(y + dy, 0, h - 1);
                    auto p = f.pixels()[std::size_t(yy * w + xx)];
                    r += p.r; g += p.g; b += p.b; ++n;
                }
            auto& p = out.pixels()[std::size_t(y * w + x)];
            p.r = clampByte(r / n); p.g = clampByte(g / n); p.b = clampByte(b / n);
        }
    return out;
}
RobustnessReport spreadRobustness(const ledvideo::Frame& watermarked,
                                  const SpreadOptions& o) {
    RobustnessReport r;
    if (!watermarked.valid()) return r;
    r.cleanScore = detectSpreadMark(watermarked, o).score;
    r.brightnessScore =
        detectSpreadMark(simulateBrightness(watermarked, 18), o).score;
    r.noiseScore = detectSpreadMark(simulateNoise(watermarked, 8, 7), o).score;
    r.quantizeScore = detectSpreadMark(simulateQuantize(watermarked, 32), o).score;
    r.blurScore = detectSpreadMark(simulateBlur3(watermarked), o).score;
    r.survivesAll = r.cleanScore >= 0.5 && r.brightnessScore >= 0.5 &&
                    r.noiseScore >= 0.5 && r.quantizeScore >= 0.5 &&
                    r.blurScore >= 0.5;
    return r;
}

// ---- steganalysis ---------------------------------------------------------------
StegStats analyzeLsb(const ledvideo::Frame& f) {
    StegStats st;
    if (!f.valid() || f.pixelCount() == 0) return st;
    std::array<std::uint64_t, 256> hist{};
    std::uint64_t ones = 0, total = 0;
    for (auto p : f.pixels())
        for (std::uint8_t v : {p.r, p.g, p.b}) {
            ++hist[v];
            ones += v & 1;
            ++total;
        }
    st.lsbOnesRatio = double(ones) / double(total);
    double p1 = st.lsbOnesRatio, p0 = 1 - p1;
    auto h = [](double p) { return p > 0 ? -p * std::log2(p) : 0; };
    st.lsbEntropy = h(p0) + h(p1);
    // Pairs of values (2k, 2k+1): embedding equalizes them. Chi-square of
    // the observed split vs the equalized expectation; suspicion rises as
    // the statistic per degree of freedom falls toward the embedded regime.
    double chi = 0;
    int dof = 0;
    for (int k = 0; k < 128; ++k) {
        double a = double(hist[std::size_t(2 * k)]);
        double b = double(hist[std::size_t(2 * k + 1)]);
        double expect = (a + b) / 2.0;
        if (expect >= 4) {
            chi += (a - expect) * (a - expect) / expect +
                   (b - expect) * (b - expect) / expect;
            ++dof;
        }
    }
    st.chiSquare = chi;
    double ratio = dof ? chi / dof : 0;
    // Natural images: ratio >> 1. Fully embedded: ratio ~ 1.
    st.suspicion = std::clamp(1.5 - 0.5 * ratio, 0.0, 1.0);
    if (st.lsbEntropy < 0.5) st.suspicion *= 0.5;
    return st;
}

// ---- plan ---------------------------------------------------------------------
std::vector<std::string> WatermarkPlan::validate() const {
    std::vector<std::string> e;
    if (!finite(strength) || strength < 0.5 || strength > 32)
        e.push_back("strength 0.5..32");
    if (bitsPerChannel < 1 || bitsPerChannel > 3)
        e.push_back("bitsPerChannel 1..3");
    if (method == WatermarkMethod::SpreadSpectrum && payloadBytes > 4)
        e.push_back("spread-spectrum carries at most a 4-byte message");
    return e;
}
std::string WatermarkPlan::serialize() const {
    std::ostringstream os;
    os << "media16-watermark-plan/1 method=" << toString(method)
       << " payload=" << payloadBytes << " strength=" << strength
       << " bpc=" << bitsPerChannel << " psnr=" << expectedPsnrDb;
    return os.str();
}
std::optional<WatermarkPlan> WatermarkPlan::parse(const std::string& text) {
    if (text.rfind("media16-watermark-plan/1", 0) != 0) return std::nullopt;
    WatermarkPlan p;
    std::istringstream is(text);
    std::string tok;
    is >> tok;
    try {
        while (is >> tok) {
            auto eq = tok.find('=');
            if (eq == std::string::npos) return std::nullopt;
            std::string k = tok.substr(0, eq), v = tok.substr(eq + 1);
            if (k == "method") {
                auto m = watermarkMethodFromString(v);
                if (!m) return std::nullopt;
                p.method = *m;
            } else if (k == "payload") p.payloadBytes = std::stoull(v);
            else if (k == "strength") p.strength = std::stod(v);
            else if (k == "bpc") p.bitsPerChannel = std::stoi(v);
            else if (k == "psnr") p.expectedPsnrDb = std::stod(v);
            else return std::nullopt;
        }
    } catch (...) {
        return std::nullopt;
    }
    if (!p.validate().empty()) return std::nullopt;
    return p;
}
WatermarkPlan suggestWatermarkPlan(const ledvideo::Frame& f,
                                   std::size_t payloadBytes,
                                   bool robustnessNeeded) {
    WatermarkPlan p;
    p.payloadBytes = payloadBytes;
    LsbOptions lsb;
    std::size_t cap = lsbCapacityBytes(f, lsb);
    if (!robustnessNeeded && payloadBytes > 4 && payloadBytes <= cap) {
        p.method = WatermarkMethod::Lsb;
        p.bitsPerChannel = 1;
        p.expectedPsnrDb = 51.0;  // ~1 LSB on half the channels
        p.rationale = "payload fits LSB capacity; fragile but invisible";
    } else if (payloadBytes <= 4) {
        p.method = WatermarkMethod::SpreadSpectrum;
        p.strength = robustnessNeeded ? 8.0 : 5.0;
        p.expectedPsnrDb = 10.0 * std::log10(255.0 * 255.0 /
                                             (p.strength * p.strength));
        p.rationale = "32-bit ID via spread spectrum; survives noise/quantize";
    } else {
        p.method = WatermarkMethod::Lsb;
        p.bitsPerChannel = payloadBytes <= cap ? 1 : 3;
        p.expectedPsnrDb = p.bitsPerChannel == 1 ? 51.0 : 42.0;
        p.rationale = payloadBytes <= cap
            ? "large payload: LSB (robustness not achievable at this size)"
            : "payload exceeds 1-bit capacity; 3 bits/channel required";
    }
    return p;
}

}  // namespace lumen::media16
