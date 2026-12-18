#include "lumen/mtc/mtc.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <span>

using namespace lumen::mtc;

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expr)                                                            \
    do {                                                                       \
        ++checks;                                                              \
        if (!(expr)) {                                                         \
            ++failures;                                                        \
            std::printf("FAIL line %d: %s\n", __LINE__, #expr);                \
        }                                                                      \
    } while (false)

Timecode makeTimecode(Rate rate, int h, int m, int s, int f) {
    return Timecode{h, m, s, f, rate};
}

int codeForRate(Rate rate) {
    switch (rate) {
    case Rate::Fps24: return 0;
    case Rate::Fps25: return 1;
    case Rate::Fps2997Drop: return 2;
    case Rate::Fps30: return 3;
    }
    return 0;
}

std::array<std::uint8_t, 8> quarterFrameBytes(const Timecode& tc) {
    const int code = codeForRate(tc.rate);
    return {
        static_cast<std::uint8_t>(tc.f & 0x0f),
        static_cast<std::uint8_t>(0x10 | ((tc.f >> 4) & 1)),
        static_cast<std::uint8_t>(0x20 | (tc.s & 0x0f)),
        static_cast<std::uint8_t>(0x30 | ((tc.s >> 4) & 1)),
        static_cast<std::uint8_t>(0x40 | (tc.m & 0x0f)),
        static_cast<std::uint8_t>(0x50 | ((tc.m >> 4) & 1)),
        static_cast<std::uint8_t>(0x60 | (tc.h & 0x0f)),
        static_cast<std::uint8_t>(0x70 | (((tc.h >> 4) & 3) | (code << 2)))
    };
}

std::array<std::uint8_t, 10> fullFrameBytes(const Timecode& tc) {
    const int hourAndRate = (codeForRate(tc.rate) << 5) | tc.h;
    return {0xf0, 0x7f, 0x7f, 0x01, 0x01,
            static_cast<std::uint8_t>(hourAndRate),
            static_cast<std::uint8_t>(tc.m),
            static_cast<std::uint8_t>(tc.s),
            static_cast<std::uint8_t>(tc.f), 0xf7};
}

} // namespace

int main() {
    const Timecode drop = makeTimecode(Rate::Fps2997Drop, 0, 1, 0, 2);
    std::int64_t frame{};
    CHECK(toFrames(drop, frame) == Error::None);
    CHECK(frame == 1800);

    Timecode roundTrip;
    CHECK(fromFrames(frame, Rate::Fps2997Drop, roundTrip) == Error::None);
    CHECK(roundTrip == drop);
    CHECK(validate(makeTimecode(Rate::Fps2997Drop, 0, 1, 0, 0)) ==
          Error::InvalidTimecode);

    Timecode wrapped;
    CHECK(addFrames(makeTimecode(Rate::Fps30, 23, 59, 59, 29), 1,
                    wrapped) == Error::None);
    CHECK(wrapped == makeTimecode(Rate::Fps30, 0, 0, 0, 0));

    const std::array<Rate, 4> rates{
        Rate::Fps24, Rate::Fps25, Rate::Fps2997Drop, Rate::Fps30};
    for (const Rate rate : rates) {
        const Timecode input = makeTimecode(rate, 1, 2, 3, 17);
        MtcDecoder decoder;
        const auto bytes = quarterFrameBytes(input);
        Error result = Error::None;
        for (std::size_t i = 0; i < bytes.size(); ++i) {
            result = decoder.feedQuarterFrame(
                bytes[i], static_cast<double>(i) * 0.01);
        }
        CHECK(result == Error::None);
        CHECK(decoder.stats().framesReceived == 1);
        Timecode output;
        CHECK(decoder.current(0.07, output) == Error::None);
        CHECK(output == input);
    }

    const Timecode sysExTc =
        makeTimecode(Rate::Fps2997Drop, 12, 34, 56, 17);
    const auto sysex = fullFrameBytes(sysExTc);
    MtcDecoder sysexDecoder;
    CHECK(sysexDecoder.feedFullFrameSysEx(
              std::span<const std::uint8_t>(sysex), 2.0) == Error::None);
    Timecode sysexOutput;
    CHECK(sysexDecoder.current(2.0, sysexOutput) == Error::None);
    CHECK(sysexOutput == sysExTc);

    auto invalidSysex = sysex;
    invalidSysex[0] = 0x00;
    CHECK(sysexDecoder.feedFullFrameSysEx(
              std::span<const std::uint8_t>(invalidSysex), 2.1) ==
          Error::InvalidSysEx);

    DecoderConfig freewheelConfig;
    freewheelConfig.dropoutTimeoutSec = 0.5;
    MtcDecoder freewheel(freewheelConfig);
    const Timecode freewheelTc = makeTimecode(Rate::Fps24, 0, 0, 0, 10);
    const auto freewheelMsg = fullFrameBytes(freewheelTc);
    CHECK(freewheel.feedFullFrameSysEx(
              std::span<const std::uint8_t>(freewheelMsg), 2.0) ==
          Error::None);
    CHECK(freewheel.locked(2.25));
    Timecode freewheelOutput;
    CHECK(freewheel.current(2.25, freewheelOutput) == Error::None);
    CHECK(freewheelOutput ==
          makeTimecode(Rate::Fps24, 0, 0, 0, 16));
    CHECK(!freewheel.locked(2.75));
    CHECK(freewheel.current(2.75, freewheelOutput) ==
          Error::InvalidTimecode);

    DecoderConfig offsetConfig;
    offsetConfig.offsetFrames = 3;
    MtcDecoder offsetDecoder(offsetConfig);
    const Timecode offsetInput = makeTimecode(Rate::Fps30, 0, 0, 0, 10);
    const auto offsetMsg = fullFrameBytes(offsetInput);
    CHECK(offsetDecoder.feedFullFrameSysEx(
              std::span<const std::uint8_t>(offsetMsg), 5.0) ==
          Error::None);
    Timecode offsetOutput;
    CHECK(offsetDecoder.current(5.0, offsetOutput) == Error::None);
    CHECK(offsetOutput == makeTimecode(Rate::Fps30, 0, 0, 0, 13));

    ArbiterConfig failoverConfig;
    failoverConfig.preferred = Source::MTC;
    failoverConfig.staleTimeoutSec = 0.5;
    TimecodeArbiter failover(failoverConfig);
    CHECK(failover.update(Source::LTC,
                          makeTimecode(Rate::Fps30, 0, 0, 0, 0),
                          0.0, true) == Error::None);
    CHECK(failover.update(Source::MTC,
                          makeTimecode(Rate::Fps30, 0, 0, 0, 0),
                          0.0, true) == Error::None);
    CHECK(failover.activeSource(0.0) == Source::MTC);
    CHECK(failover.update(Source::LTC,
                          makeTimecode(Rate::Fps30, 0, 0, 1, 0),
                          1.0, true) == Error::None);
    Source active = Source::MTC;
    Timecode activeTc;
    CHECK(failover.current(1.0, active, activeTc) == Error::None);
    CHECK(active == Source::LTC);
    CHECK(failover.stats().failovers == 1);

    TimecodeArbiter drift;
    CHECK(drift.update(Source::LTC,
                       makeTimecode(Rate::Fps30, 0, 0, 0, 0),
                       0.0, true) == Error::None);
    CHECK(drift.update(Source::MTC,
                       makeTimecode(Rate::Fps30, 0, 0, 0, 0),
                       0.0, true) == Error::None);
    CHECK(drift.update(Source::LTC,
                       makeTimecode(Rate::Fps30, 0, 0, 1, 0),
                       1.0, true) == Error::None);
    CHECK(drift.update(Source::MTC,
                       makeTimecode(Rate::Fps30, 0, 0, 2, 1),
                       2.0, true) == Error::None);
    CHECK(std::abs(drift.stats().driftPpm) > 1.0);

    ArbiterConfig markConfig;
    markConfig.preferred = Source::LTC;
    markConfig.staleTimeoutSec = 2.0;
    markConfig.wrapMidnight = true;
    TimecodeArbiter marks(markConfig);
    CHECK(marks.update(Source::LTC,
                       makeTimecode(Rate::Fps30, 23, 59, 59, 29),
                       0.0, true) == Error::None);
    CHECK(marks.setMark(makeTimecode(Rate::Fps30, 0, 0, 0, 1)) ==
          Error::None);
    CHECK(!marks.poll(0.0));
    CHECK(marks.poll(0.1));
    CHECK(!marks.poll(0.11));
    CHECK(marks.stats().markTriggers == 1);

    CHECK(validate(makeTimecode(static_cast<Rate>(99), 0, 0, 0, 0)) ==
          Error::InvalidRate);
    MtcDecoder errors;
    CHECK(errors.feedQuarterFrame(0x10, 0.0) == Error::OutOfOrder);
    CHECK(errors.feedQuarterFrame(0x80, 0.1) ==
          Error::InvalidQuarterFrame);
    CHECK(errors.feedQuarterFrame(
              0x00, std::numeric_limits<double>::quiet_NaN()) ==
          Error::NonFinite);

    DecoderConfig invalidDecoderConfig;
    invalidDecoderConfig.dropoutTimeoutSec = 0.0;
    CHECK(errors.setConfig(invalidDecoderConfig) == Error::InvalidConfig);

    TimecodeArbiter ordering;
    CHECK(ordering.update(Source::LTC,
                          makeTimecode(Rate::Fps24, 0, 0, 0, 0),
                          1.0, true) == Error::None);
    CHECK(ordering.update(Source::LTC,
                          makeTimecode(Rate::Fps24, 0, 0, 0, 1),
                          0.5, true) == Error::OutOfOrder);

    std::printf("PASS %d/%d\n", checks - failures, checks);
    return failures == 0 ? 0 : 1;
}
