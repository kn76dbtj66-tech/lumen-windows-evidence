#pragma once
// LUMEN core8 — lossless byte-frame codec: raw / RLE / delta-RLE with CRC-32
// integrity, for virtual DMX frames (recording, netsync payloads, undo
// snapshots). Pure logic, in-memory only — no network or hardware output.
//
// The encoder tries every applicable strategy and emits the smallest;
// ties break deterministically (DeltaRle, then Rle, then Raw). Decoding is
// strict: bad magic, non-canonical varints, truncated/trailing bytes, RLE
// overruns and CRC mismatches all throw naming the cause — a corrupt frame
// is never half-decoded or silently repaired.
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace lumen::core8 {

enum class FrameKind { Raw, Rle, DeltaRle };
[[nodiscard]] const char* frameKindName(FrameKind k);

struct EncodedFrame {
    std::vector<std::uint8_t> bytes;  // complete wire form (header + payload)
    FrameKind kind = FrameKind::Raw;
    std::size_t originalSize = 0;
    [[nodiscard]] double ratio() const;  // bytes/original, 0 for empty input
};

// Standard IEEE CRC-32 (same polynomial as zip/png), exposed for callers
// that fingerprint frames without encoding them.
[[nodiscard]] std::uint32_t crc32(std::span<const std::uint8_t> data);

// Encode one frame standalone (Raw vs Rle, smallest wins).
[[nodiscard]] EncodedFrame encodeFrame(std::span<const std::uint8_t> frame);
// Encode against the previous frame (adds DeltaRle = RLE of the XOR).
// Sizes must match exactly; a size change is the caller's cue to send a
// standalone frame (FrameStreamEncoder does that automatically).
[[nodiscard]] EncodedFrame encodeDeltaFrame(std::span<const std::uint8_t> previous,
                                            std::span<const std::uint8_t> frame);

// Decode. `previous` is required iff the frame is DeltaRle and must have
// exactly the original size. Throws std::invalid_argument on any defect.
[[nodiscard]] std::vector<std::uint8_t> decodeFrame(
    std::span<const std::uint8_t> bytes,
    std::span<const std::uint8_t> previous = {});

struct FrameCodecStats {
    std::uint64_t frames = 0, raw = 0, rle = 0, deltaRle = 0;
    std::uint64_t inputBytes = 0, outputBytes = 0;
    [[nodiscard]] double savedFraction() const;  // 1 - out/in, 0 when in==0
    [[nodiscard]] std::string explain() const;
};

// Stateful stream pair: the encoder remembers the last frame and delta-
// encodes when the size is unchanged (first frame / size change = standalone).
// The decoder mirrors it. Both sides must reset() together on a resync.
class FrameStreamEncoder {
public:
    [[nodiscard]] EncodedFrame encodeNext(std::span<const std::uint8_t> frame);
    void reset();
    [[nodiscard]] const FrameCodecStats& stats() const { return stats_; }
    [[nodiscard]] bool hasPrevious() const { return hasPrevious_; }

private:
    std::vector<std::uint8_t> previous_;
    bool hasPrevious_ = false;
    FrameCodecStats stats_;
};

class FrameStreamDecoder {
public:
    // Throws on corrupt input; state is unchanged when it throws, so the
    // caller can resync explicitly instead of drifting silently.
    [[nodiscard]] std::vector<std::uint8_t> decodeNext(std::span<const std::uint8_t> bytes);
    void reset();
    [[nodiscard]] const FrameCodecStats& stats() const { return stats_; }
    [[nodiscard]] bool hasPrevious() const { return hasPrevious_; }

private:
    std::vector<std::uint8_t> previous_;
    bool hasPrevious_ = false;
    FrameCodecStats stats_;
};

}  // namespace lumen::core8
