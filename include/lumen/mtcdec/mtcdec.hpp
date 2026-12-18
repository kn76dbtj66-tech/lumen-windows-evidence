#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>

namespace lumen::mtcdec {

enum class FrameRate : std::uint8_t {
    fps24 = 0,
    fps25 = 1,
    fps29_97_drop = 2,
    fps30 = 3
};

enum class Direction : std::uint8_t {
    unknown,
    forward,
    reverse
};

struct Timecode {
    std::uint8_t hours = 0;
    std::uint8_t minutes = 0;
    std::uint8_t seconds = 0;
    std::uint8_t frames = 0;
    FrameRate rate = FrameRate::fps24;

    friend bool operator==(const Timecode&, const Timecode&) = default;
};

struct DecodeResult {
    bool accepted = false;
    bool updated = false;
    bool resynchronized = false;
    Direction direction = Direction::unknown;
    std::optional<Timecode> timecode;
};

class Decoder {
public:
    DecodeResult feed_quarter_frame(std::uint8_t status, std::uint8_t data);
    DecodeResult feed_sysex(std::span<const std::uint8_t> bytes);

    void notify_dropout();
    void reset();

    Direction direction() const noexcept;
    const std::optional<Timecode>& current_timecode() const noexcept;

    static bool valid_timecode(const Timecode& timecode) noexcept;
    static std::uint8_t nominal_fps(FrameRate rate) noexcept;

    static std::optional<Timecode> decode_full_frame(
        std::span<const std::uint8_t> bytes);
    static std::optional<std::array<std::uint8_t, 10>> encode_full_frame(
        const Timecode& timecode);
    static std::optional<std::array<std::uint8_t, 2>> encode_quarter_frame(
        const Timecode& timecode, std::uint8_t type);

private:
    void begin_sequence(std::uint8_t type, std::uint8_t nibble);
    void append_nibble(std::uint8_t type, std::uint8_t nibble);

    std::array<std::uint8_t, 8> nibbles_{};
    std::uint8_t seen_mask_ = 0;
    std::uint8_t collected_count_ = 0;
    std::uint8_t last_type_ = 0;
    bool sequence_active_ = false;
    Direction direction_ = Direction::unknown;
    std::optional<Timecode> current_timecode_;
};

}  // namespace lumen::mtcdec
