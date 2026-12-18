#include "lumen/mtcdec/mtcdec.hpp"

#include <array>
#include <cstdio>
#include <optional>

namespace {

int checks = 0;
int failures = 0;

void check(bool condition, const char* name) {
    ++checks;
    if (!condition) {
        ++failures;
        std::printf("FAIL %s\n", name);
    }
}

lumen::mtcdec::DecodeResult feed_cycle(
    lumen::mtcdec::Decoder& decoder,
    const lumen::mtcdec::Timecode& timecode,
    lumen::mtcdec::Direction direction) {
    using lumen::mtcdec::Decoder;

    lumen::mtcdec::DecodeResult result{};
    for (int index = 0; index < 8; ++index) {
        const auto type = direction == lumen::mtcdec::Direction::forward
            ? static_cast<std::uint8_t>(index)
            : static_cast<std::uint8_t>(7 - index);
        const auto packet = Decoder::encode_quarter_frame(timecode, type);
        if (!packet) {
            return result;
        }
        result = decoder.feed_quarter_frame((*packet)[0], (*packet)[1]);
    }
    return result;
}

void test_full_frame_round_trips() {
    using namespace lumen::mtcdec;

    const std::array<FrameRate, 4> rates{
        FrameRate::fps24, FrameRate::fps25,
        FrameRate::fps29_97_drop, FrameRate::fps30
    };

    for (const auto rate : rates) {
        const Timecode value{12, 34, 56, 17, rate};
        const auto encoded = Decoder::encode_full_frame(value);
        check(encoded.has_value(), "full-frame encode");
        if (encoded) {
            const auto decoded = Decoder::decode_full_frame(*encoded);
            check(decoded.has_value(), "full-frame decode");
            check(decoded && *decoded == value, "full-frame round trip");

            Decoder decoder;
            const auto result = decoder.feed_sysex(*encoded);
            check(result.accepted && result.updated, "full-frame feed");
            check(result.timecode && *result.timecode == value,
                  "full-frame feed value");
        }
    }

    const Timecode dropped{0, 1, 0, 0, FrameRate::fps29_97_drop};
    check(!Decoder::valid_timecode(dropped), "drop-frame skipped number");
    check(!Decoder::encode_full_frame(dropped), "reject invalid full frame");

    const Timecode too_many_frames{0, 0, 0, 24, FrameRate::fps24};
    check(!Decoder::valid_timecode(too_many_frames), "reject frame overflow");
}

void test_quarter_frame_directions() {
    using namespace lumen::mtcdec;

    const Timecode expected{12, 34, 56, 17, FrameRate::fps25};
    Decoder forward_decoder;
    const auto forward = feed_cycle(forward_decoder, expected, Direction::forward);
    check(forward.updated, "forward quarter-frame update");
    check(forward.direction == Direction::forward, "forward direction detected");
    check(forward.timecode && *forward.timecode == expected,
          "forward quarter-frame value");

    Decoder reverse_decoder;
    const auto reverse = feed_cycle(reverse_decoder, expected, Direction::reverse);
    check(reverse.updated, "reverse quarter-frame update");
    check(reverse.direction == Direction::reverse, "reverse direction detected");
    check(reverse.timecode && *reverse.timecode == expected,
          "reverse quarter-frame value");
}

void test_dropout_and_resynchronization() {
    using namespace lumen::mtcdec;

    const Timecode expected{8, 9, 10, 11, FrameRate::fps30};
    Decoder decoder;

    for (const auto type : {std::uint8_t{0}, std::uint8_t{1}}) {
        const auto packet = Decoder::encode_quarter_frame(expected, type);
        check(packet.has_value(), "encode before dropout");
        if (packet) {
            decoder.feed_quarter_frame((*packet)[0], (*packet)[1]);
        }
    }

    const auto skipped = Decoder::encode_quarter_frame(expected, 3);
    check(skipped.has_value(), "encode discontinuity");
    if (skipped) {
        const auto result = decoder.feed_quarter_frame((*skipped)[0], (*skipped)[1]);
        check(result.resynchronized, "sequence discontinuity resync");
        check(result.direction == Direction::unknown, "direction reset on dropout");
    }

    bool updated = false;
    for (int index = 4; index <= 10; ++index) { // coordinator fix: type2 nibble too
        const auto type = static_cast<std::uint8_t>(index & 0x07);
        const auto packet = Decoder::encode_quarter_frame(expected, type);
        if (packet) {
            const auto result = decoder.feed_quarter_frame((*packet)[0], (*packet)[1]);
            updated = updated || result.updated;
        }
    }
    check(updated, "quarter-frame recovery after discontinuity");
    check(decoder.current_timecode() &&
          *decoder.current_timecode() == expected,
          "recovered quarter-frame value");

    decoder.notify_dropout();
    check(decoder.direction() == Direction::unknown, "explicit dropout reset");
    check(decoder.current_timecode() &&
          *decoder.current_timecode() == expected,
          "dropout retains last decoded timecode");

    const auto invalid = decoder.feed_quarter_frame(0xF1, 0x80);
    check(!invalid.accepted && invalid.resynchronized, "invalid QF data resync");
}

void test_sysex_validation_and_reset() {
    using namespace lumen::mtcdec;

    const Timecode expected{3, 4, 5, 6, FrameRate::fps24};
    const auto encoded = Decoder::encode_full_frame(expected);
    check(encoded.has_value(), "encode SysEx validation input");
    if (!encoded) {
        return;
    }

    Decoder decoder;
    const auto partial = Decoder::encode_quarter_frame(expected, 0);
    check(partial.has_value(), "encode partial quarter frame");
    if (partial) {
        decoder.feed_quarter_frame((*partial)[0], (*partial)[1]);
    }

    const auto result = decoder.feed_sysex(*encoded);
    check(result.updated && result.timecode && *result.timecode == expected,
          "SysEx resets partial QF assembly");

    auto malformed = *encoded;
    malformed[3] = 0x02;
    const auto rejected = decoder.feed_sysex(malformed);
    check(!rejected.accepted && rejected.resynchronized, "reject malformed SysEx");
}

}  // namespace

int main() {
    test_full_frame_round_trips();
    test_quarter_frame_directions();
    test_dropout_and_resynchronization();
    test_sysex_validation_and_reset();

    if (failures == 0) {
        std::printf("CHECK PASS %d/%d\n", checks, checks);
        return 0;
    }
    std::printf("CHECK FAIL %d/%d\n", failures, checks);
    return 1;
}
