#include "lumen/mtcdec/mtcdec.hpp"

namespace lumen::mtcdec {
namespace {

bool valid_nibble(std::uint8_t type, std::uint8_t nibble) noexcept {
    if (type == 1) {
        return nibble <= 0x03;
    }
    if (type == 3 || type == 5 || type == 7) {
        return nibble <= 0x07;
    }
    return true;
}

std::optional<FrameRate> rate_from_code(std::uint8_t code) noexcept {
    switch (code) {
        case 0:
            return FrameRate::fps24;
        case 1:
            return FrameRate::fps25;
        case 2:
            return FrameRate::fps29_97_drop;
        case 3:
            return FrameRate::fps30;
        default:
            return std::nullopt;
    }
}

std::optional<Timecode> timecode_from_nibbles(
    const std::array<std::uint8_t, 8>& nibbles) noexcept {
    const auto rate = rate_from_code(
        static_cast<std::uint8_t>((nibbles[7] >> 1U) & 0x03U));
    if (!rate) {
        return std::nullopt;
    }

    Timecode result{
        static_cast<std::uint8_t>(nibbles[6] | ((nibbles[7] & 0x01U) << 4U)),
        static_cast<std::uint8_t>(nibbles[4] | ((nibbles[5] & 0x07U) << 4U)),
        static_cast<std::uint8_t>(nibbles[2] | ((nibbles[3] & 0x07U) << 4U)),
        static_cast<std::uint8_t>(nibbles[0] | ((nibbles[1] & 0x03U) << 4U)),
        *rate
    };
    if (!Decoder::valid_timecode(result)) {
        return std::nullopt;
    }
    return result;
}

}  // namespace

std::uint8_t Decoder::nominal_fps(FrameRate rate) noexcept {
    switch (rate) {
        case FrameRate::fps24:
            return 24;
        case FrameRate::fps25:
            return 25;
        case FrameRate::fps29_97_drop:
        case FrameRate::fps30:
            return 30;
    }
    return 0;
}

bool Decoder::valid_timecode(const Timecode& timecode) noexcept {
    const std::uint8_t fps = nominal_fps(timecode.rate);
    if (fps == 0 || timecode.hours >= 24 || timecode.minutes >= 60 ||
        timecode.seconds >= 60 || timecode.frames >= fps) {
        return false;
    }

    if (timecode.rate == FrameRate::fps29_97_drop &&
        timecode.seconds == 0 && timecode.minutes % 10 != 0 &&
        timecode.frames < 2) {
        return false;
    }
    return true;
}

std::optional<Timecode> Decoder::decode_full_frame(
    std::span<const std::uint8_t> bytes) {
    if (bytes.size() != 10 || bytes[0] != 0xF0 || bytes[1] != 0x7F ||
        bytes[2] != 0x7F || bytes[3] != 0x01 || bytes[4] != 0x01 ||
        bytes[9] != 0xF7) {
        return std::nullopt;
    }
    for (std::size_t i = 5; i <= 8; ++i) {
        if (bytes[i] >= 0x80) {
            return std::nullopt;
        }
    }

    const std::uint8_t hour_byte = bytes[5];
    const auto rate = rate_from_code(
        static_cast<std::uint8_t>((hour_byte >> 5U) & 0x03U));
    if (!rate) {
        return std::nullopt;
    }

    Timecode result{
        static_cast<std::uint8_t>(hour_byte & 0x1FU),
        bytes[6],
        bytes[7],
        bytes[8],
        *rate
    };
    if (!valid_timecode(result)) {
        return std::nullopt;
    }
    return result;
}

std::optional<std::array<std::uint8_t, 10>> Decoder::encode_full_frame(
    const Timecode& timecode) {
    if (!valid_timecode(timecode)) {
        return std::nullopt;
    }

    const auto rate_code = static_cast<std::uint8_t>(timecode.rate);
    const auto hour_byte = static_cast<std::uint8_t>(
        (static_cast<unsigned>(rate_code) << 5U) | timecode.hours);

    return std::array<std::uint8_t, 10>{
        0xF0, 0x7F, 0x7F, 0x01, 0x01, hour_byte,
        timecode.minutes, timecode.seconds, timecode.frames, 0xF7
    };
}

std::optional<std::array<std::uint8_t, 2>> Decoder::encode_quarter_frame(
    const Timecode& timecode, std::uint8_t type) {
    if (!valid_timecode(timecode) || type > 7) {
        return std::nullopt;
    }

    std::uint8_t nibble = 0;
    switch (type) {
        case 0:
            nibble = static_cast<std::uint8_t>(timecode.frames & 0x0FU);
            break;
        case 1:
            nibble = static_cast<std::uint8_t>((timecode.frames >> 4U) & 0x03U);
            break;
        case 2:
            nibble = static_cast<std::uint8_t>(timecode.seconds & 0x0FU);
            break;
        case 3:
            nibble = static_cast<std::uint8_t>((timecode.seconds >> 4U) & 0x07U);
            break;
        case 4:
            nibble = static_cast<std::uint8_t>(timecode.minutes & 0x0FU);
            break;
        case 5:
            nibble = static_cast<std::uint8_t>((timecode.minutes >> 4U) & 0x07U);
            break;
        case 6:
            nibble = static_cast<std::uint8_t>(timecode.hours & 0x0FU);
            break;
        case 7:
            nibble = static_cast<std::uint8_t>(
                ((timecode.hours >> 4U) & 0x01U) |
                (static_cast<unsigned>(timecode.rate) << 1U));
            break;
        default:
            return std::nullopt;
    }

    return std::array<std::uint8_t, 2>{
        0xF1, static_cast<std::uint8_t>((type << 4U) | nibble)
    };
}

DecodeResult Decoder::feed_quarter_frame(std::uint8_t status,
                                         std::uint8_t data) {
    DecodeResult result{};
    result.direction = direction_;

    if (status != 0xF1) {
        return result;
    }
    if (data >= 0x80) {
        notify_dropout();
        result.resynchronized = true;
        result.direction = direction_;
        return result;
    }

    const auto type = static_cast<std::uint8_t>(data >> 4U);
    const auto nibble = static_cast<std::uint8_t>(data & 0x0FU);
    if (!valid_nibble(type, nibble)) {
        notify_dropout();
        result.resynchronized = true;
        result.direction = direction_;
        return result;
    }
    result.accepted = true;

    if (!sequence_active_) {
        begin_sequence(type, nibble);
        result.direction = direction_;
        return result;
    }

    if (direction_ == Direction::unknown) {
        const auto forward = static_cast<std::uint8_t>((last_type_ + 1U) & 0x07U);
        const auto reverse = static_cast<std::uint8_t>((last_type_ + 7U) & 0x07U);
        if (type == forward) {
            direction_ = Direction::forward;
        } else if (type == reverse) {
            direction_ = Direction::reverse;
        } else {
            begin_sequence(type, nibble);
            result.resynchronized = true;
            result.direction = direction_;
            return result;
        }
    } else {
        const auto step = direction_ == Direction::forward ? 1U : 7U;
        const auto expected = static_cast<std::uint8_t>((last_type_ + step) & 0x07U);
        if (type != expected) {
            begin_sequence(type, nibble);
            result.resynchronized = true;
            result.direction = direction_;
            return result;
        }
    }

    append_nibble(type, nibble);
    result.direction = direction_;

    if (collected_count_ == 8) {
        const auto decoded = timecode_from_nibbles(nibbles_);
        collected_count_ = 0;
        seen_mask_ = 0;
        if (decoded) {
            current_timecode_ = *decoded;
            result.updated = true;
            result.timecode = decoded;
        } else {
            result.resynchronized = true;
        }
    }
    return result;
}

DecodeResult Decoder::feed_sysex(std::span<const std::uint8_t> bytes) {
    DecodeResult result{};
    const auto decoded = decode_full_frame(bytes);
    if (!decoded) {
        notify_dropout();
        result.resynchronized = true;
        result.direction = direction_;
        return result;
    }

    sequence_active_ = false;
    collected_count_ = 0;
    seen_mask_ = 0;
    current_timecode_ = *decoded;

    result.accepted = true;
    result.updated = true;
    result.direction = direction_;
    result.timecode = decoded;
    return result;
}

void Decoder::notify_dropout() {
    nibbles_.fill(0);
    seen_mask_ = 0;
    collected_count_ = 0;
    sequence_active_ = false;
    direction_ = Direction::unknown;
}

void Decoder::reset() {
    notify_dropout();
    current_timecode_.reset();
}

Direction Decoder::direction() const noexcept {
    return direction_;
}

const std::optional<Timecode>& Decoder::current_timecode() const noexcept {
    return current_timecode_;
}

void Decoder::begin_sequence(std::uint8_t type, std::uint8_t nibble) {
    nibbles_.fill(0);
    seen_mask_ = 0;
    collected_count_ = 0;
    direction_ = Direction::unknown;
    sequence_active_ = true;
    append_nibble(type, nibble);
}

void Decoder::append_nibble(std::uint8_t type, std::uint8_t nibble) {
    nibbles_[type] = nibble;
    seen_mask_ = static_cast<std::uint8_t>(seen_mask_ | (1U << type));
    ++collected_count_;
    last_type_ = type;
}

}  // namespace lumen::mtcdec
