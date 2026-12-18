#include "lumen/core8/frame_codec.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>

namespace lumen::core8 {
namespace {
[[noreturn]] void fail(const std::string& msg) { throw std::invalid_argument(msg); }
constexpr std::array<std::uint8_t, 4> kMagic{'L', '8', 'F', '1'};
// RLE token: control < 128  -> literal run of control+1 bytes follows.
//            control >= 128 -> repeat next byte (control-128)+3 times.
constexpr std::size_t kMaxLiteral = 128;
constexpr std::size_t kMinRepeat = 3;
constexpr std::size_t kMaxRepeat = 130;

std::vector<std::uint8_t> rleEncode(std::span<const std::uint8_t> in) {
    std::vector<std::uint8_t> out;
    std::size_t i = 0;
    while (i < in.size()) {
        std::size_t run = 1;
        while (i + run < in.size() && in[i + run] == in[i] && run < kMaxRepeat) ++run;
        if (run >= kMinRepeat) {
            out.push_back(static_cast<std::uint8_t>(128 + (run - kMinRepeat)));
            out.push_back(in[i]);
            i += run;
            continue;
        }
        const std::size_t litStart = i;
        while (i < in.size() && i - litStart < kMaxLiteral) {
            std::size_t r = 1;
            while (i + r < in.size() && in[i + r] == in[i] && r < kMinRepeat) ++r;
            if (r >= kMinRepeat && i > litStart) break;
            if (i - litStart + r > kMaxLiteral) r = kMaxLiteral - (i - litStart);
            i += r;  // short run (1-2) rides inside the literal
            if (r >= kMinRepeat) break;  // at litStart: emit as repeat next loop
        }
        // The loop above may have consumed a >=kMinRepeat run at litStart;
        // back it out so it is emitted as a repeat token instead.
        if (i - litStart >= kMinRepeat) {
            bool same = true;
            for (std::size_t k = litStart + 1; k < i; ++k) same &= in[k] == in[litStart];
            if (same) i = litStart;
        }
        if (i == litStart) continue;  // repeat token handled next iteration
        out.push_back(static_cast<std::uint8_t>(i - litStart - 1));
        out.insert(out.end(), in.begin() + static_cast<std::ptrdiff_t>(litStart),
                   in.begin() + static_cast<std::ptrdiff_t>(i));
    }
    return out;
}

std::vector<std::uint8_t> rleDecode(std::span<const std::uint8_t> payload,
                                    std::size_t expectedSize) {
    std::vector<std::uint8_t> out;
    out.reserve(expectedSize);
    std::size_t i = 0;
    while (i < payload.size()) {
        const std::uint8_t ctrl = payload[i++];
        if (ctrl < 128) {
            const std::size_t len = static_cast<std::size_t>(ctrl) + 1;
            if (payload.size() - i < len) fail("frame_codec: truncated literal run");
            if (out.size() + len > expectedSize) fail("frame_codec: RLE overruns frame size");
            out.insert(out.end(), payload.begin() + static_cast<std::ptrdiff_t>(i),
                       payload.begin() + static_cast<std::ptrdiff_t>(i + len));
            i += len;
        } else {
            const std::size_t len = static_cast<std::size_t>(ctrl - 128) + kMinRepeat;
            if (i >= payload.size()) fail("frame_codec: truncated repeat run");
            if (out.size() + len > expectedSize) fail("frame_codec: RLE overruns frame size");
            out.insert(out.end(), len, payload[i++]);
        }
    }
    if (out.size() != expectedSize)
        fail("frame_codec: decoded size " + std::to_string(out.size()) + " != expected " +
             std::to_string(expectedSize));
    return out;
}

void putVarint(std::vector<std::uint8_t>& out, std::uint64_t v) {
    do {
        std::uint8_t b = static_cast<std::uint8_t>(v & 0x7f);
        v >>= 7;
        if (v) b |= 0x80;
        out.push_back(b);
    } while (v);
}
std::uint64_t getVarint(std::span<const std::uint8_t> in, std::size_t& pos,
                        const char* what) {
    std::uint64_t v = 0;
    unsigned shift = 0;
    const std::size_t start = pos;
    for (;;) {
        if (pos >= in.size()) fail(std::string("frame_codec: truncated ") + what);
        const std::uint8_t b = in[pos++];
        if (shift == 63 && (b & 0x7e)) fail(std::string("frame_codec: ") + what + " overflow");
        v |= static_cast<std::uint64_t>(b & 0x7f) << shift;
        if (!(b & 0x80)) break;
        shift += 7;
        if (shift >= 70) fail(std::string("frame_codec: ") + what + " overflow");
    }
    // Canonical form only: re-encoding must reproduce the same bytes.
    std::vector<std::uint8_t> re;
    putVarint(re, v);
    if (re.size() != pos - start)
        fail(std::string("frame_codec: non-canonical ") + what);
    return v;
}

EncodedFrame wrap(FrameKind kind, std::span<const std::uint8_t> original,
                  const std::vector<std::uint8_t>& payload) {
    EncodedFrame e;
    e.kind = kind;
    e.originalSize = original.size();
    e.bytes.assign(kMagic.begin(), kMagic.end());
    e.bytes.push_back(static_cast<std::uint8_t>(kind));
    putVarint(e.bytes, original.size());
    putVarint(e.bytes, payload.size());
    const std::uint32_t crc = crc32(original);
    for (int i = 0; i < 4; ++i)
        e.bytes.push_back(static_cast<std::uint8_t>((crc >> (8 * i)) & 0xff));
    e.bytes.insert(e.bytes.end(), payload.begin(), payload.end());
    return e;
}

// Smallest wins; candidate order encodes the deterministic tie-break.
EncodedFrame pickSmallest(std::vector<EncodedFrame> candidates) {
    return *std::min_element(candidates.begin(), candidates.end(),
                             [](const EncodedFrame& a, const EncodedFrame& b) {
                                 return a.bytes.size() < b.bytes.size();
                             });
}
}  // namespace

const char* frameKindName(FrameKind k) {
    switch (k) {
        case FrameKind::Raw: return "raw";
        case FrameKind::Rle: return "rle";
        case FrameKind::DeltaRle: return "delta-rle";
    }
    return "unknown";
}
double EncodedFrame::ratio() const {
    return originalSize == 0
               ? 0.0
               : static_cast<double>(bytes.size()) / static_cast<double>(originalSize);
}

std::uint32_t crc32(std::span<const std::uint8_t> data) {
    static const std::array<std::uint32_t, 256> table = [] {
        std::array<std::uint32_t, 256> t{};
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xedb88320u ^ (c >> 1)) : (c >> 1);
            t[i] = c;
        }
        return t;
    }();
    std::uint32_t crc = 0xffffffffu;
    for (std::uint8_t b : data) crc = table[(crc ^ b) & 0xff] ^ (crc >> 8);
    return crc ^ 0xffffffffu;
}

EncodedFrame encodeFrame(std::span<const std::uint8_t> frame) {
    std::vector<EncodedFrame> c;
    c.push_back(wrap(FrameKind::Rle, frame, rleEncode(frame)));
    c.push_back(wrap(FrameKind::Raw, frame,
                     std::vector<std::uint8_t>(frame.begin(), frame.end())));
    return pickSmallest(std::move(c));
}

EncodedFrame encodeDeltaFrame(std::span<const std::uint8_t> previous,
                              std::span<const std::uint8_t> frame) {
    if (previous.size() != frame.size())
        fail("frame_codec: delta size mismatch (" + std::to_string(previous.size()) +
             " vs " + std::to_string(frame.size()) + ")");
    std::vector<std::uint8_t> xored(frame.size());
    for (std::size_t i = 0; i < frame.size(); ++i)
        xored[i] = static_cast<std::uint8_t>(previous[i] ^ frame[i]);
    std::vector<EncodedFrame> c;
    c.push_back(wrap(FrameKind::DeltaRle, frame, rleEncode(xored)));
    c.push_back(wrap(FrameKind::Rle, frame, rleEncode(frame)));
    c.push_back(wrap(FrameKind::Raw, frame,
                     std::vector<std::uint8_t>(frame.begin(), frame.end())));
    return pickSmallest(std::move(c));
}

std::vector<std::uint8_t> decodeFrame(std::span<const std::uint8_t> bytes,
                                      std::span<const std::uint8_t> previous) {
    if (bytes.size() < kMagic.size() + 1) fail("frame_codec: frame too short");
    if (!std::equal(kMagic.begin(), kMagic.end(), bytes.begin()))
        fail("frame_codec: bad magic");
    std::size_t pos = kMagic.size();
    const auto kindByte = bytes[pos++];
    if (kindByte > static_cast<std::uint8_t>(FrameKind::DeltaRle))
        fail("frame_codec: unknown kind " + std::to_string(kindByte));
    const auto kind = static_cast<FrameKind>(kindByte);
    const std::uint64_t origSize = getVarint(bytes, pos, "original size");
    const std::uint64_t payloadLen = getVarint(bytes, pos, "payload length");
    if (bytes.size() - pos < 4) fail("frame_codec: truncated CRC");
    std::uint32_t wantCrc = 0;
    for (int i = 0; i < 4; ++i)
        wantCrc |= static_cast<std::uint32_t>(bytes[pos + static_cast<std::size_t>(i)])
                   << (8 * i);
    pos += 4;
    if (payloadLen != bytes.size() - pos)
        fail("frame_codec: payload length mismatch (trailing or truncated bytes)");
    const auto payload = bytes.subspan(pos);
    std::vector<std::uint8_t> out;
    switch (kind) {
        case FrameKind::Raw:
            if (payload.size() != origSize)
                fail("frame_codec: raw payload size != original size");
            out.assign(payload.begin(), payload.end());
            break;
        case FrameKind::Rle:
            out = rleDecode(payload, static_cast<std::size_t>(origSize));
            break;
        case FrameKind::DeltaRle: {
            if (previous.empty() && origSize != 0)
                fail("frame_codec: delta frame without previous frame");
            if (previous.size() != origSize)
                fail("frame_codec: previous frame size mismatch");
            out = rleDecode(payload, static_cast<std::size_t>(origSize));
            for (std::size_t i = 0; i < out.size(); ++i)
                out[i] = static_cast<std::uint8_t>(out[i] ^ previous[i]);
            break;
        }
    }
    if (crc32(out) != wantCrc) fail("frame_codec: CRC mismatch (corrupt frame)");
    return out;
}

double FrameCodecStats::savedFraction() const {
    return inputBytes == 0
               ? 0.0
               : 1.0 - static_cast<double>(outputBytes) / static_cast<double>(inputBytes);
}
std::string FrameCodecStats::explain() const {
    return std::to_string(frames) + " frames (raw " + std::to_string(raw) + ", rle " +
           std::to_string(rle) + ", delta-rle " + std::to_string(deltaRle) + "), " +
           std::to_string(inputBytes) + " -> " + std::to_string(outputBytes) + " bytes";
}
namespace {
void recordStats(FrameCodecStats& s, FrameKind kind, std::size_t in, std::size_t out) {
    ++s.frames;
    s.inputBytes += in;
    s.outputBytes += out;
    switch (kind) {
        case FrameKind::Raw: ++s.raw; break;
        case FrameKind::Rle: ++s.rle; break;
        case FrameKind::DeltaRle: ++s.deltaRle; break;
    }
}
}  // namespace

EncodedFrame FrameStreamEncoder::encodeNext(std::span<const std::uint8_t> frame) {
    EncodedFrame e = (hasPrevious_ && previous_.size() == frame.size())
                         ? encodeDeltaFrame(previous_, frame)
                         : encodeFrame(frame);
    recordStats(stats_, e.kind, frame.size(), e.bytes.size());
    previous_.assign(frame.begin(), frame.end());
    hasPrevious_ = true;
    return e;
}
void FrameStreamEncoder::reset() {
    previous_.clear();
    hasPrevious_ = false;
    stats_ = FrameCodecStats{};
}

std::vector<std::uint8_t> FrameStreamDecoder::decodeNext(
    std::span<const std::uint8_t> bytes) {
    // Peek the kind byte only to record stats after a successful decode;
    // decodeFrame remains the authority on validity.
    std::vector<std::uint8_t> out =
        hasPrevious_ ? decodeFrame(bytes, previous_) : decodeFrame(bytes);
    const auto kind = static_cast<FrameKind>(bytes[kMagic.size()]);
    recordStats(stats_, kind, out.size(), bytes.size());
    previous_ = out;
    hasPrevious_ = true;
    return out;
}
void FrameStreamDecoder::reset() {
    previous_.clear();
    hasPrevious_ = false;
    stats_ = FrameCodecStats{};
}

}  // namespace lumen::core8
