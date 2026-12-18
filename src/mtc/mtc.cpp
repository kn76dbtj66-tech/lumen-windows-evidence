#include "lumen/mtc/mtc.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace lumen::mtc {
namespace {

int nominalFps(Rate rate) noexcept {
    switch (rate) {
    case Rate::Fps24: return 24;
    case Rate::Fps25: return 25;
    case Rate::Fps2997Drop:
    case Rate::Fps30: return 30;
    }
    return 0;
}

Rate rateFromCode(int code) noexcept {
    switch (code) {
    case 0: return Rate::Fps24;
    case 1: return Rate::Fps25;
    case 2: return Rate::Fps2997Drop;
    default: return Rate::Fps30;
    }
}

bool validDecoderConfig(const DecoderConfig& config) noexcept {
    return std::isfinite(config.dropoutTimeoutSec) &&
           config.dropoutTimeoutSec > 0.0;
}

bool validArbiterConfig(const ArbiterConfig& config) noexcept {
    return (config.preferred == Source::LTC ||
            config.preferred == Source::MTC) &&
           std::isfinite(config.staleTimeoutSec) &&
           config.staleTimeoutSec > 0.0;
}

bool roundedFrames(double seconds, Rate rate, std::int64_t& frames) noexcept {
    const double value = seconds * framesPerSecond(rate);
    constexpr double maxSafe =
        static_cast<double>(std::numeric_limits<std::int64_t>::max()) - 2048.0;
    if (!std::isfinite(value) || value < 0.0 || value >= maxSafe) {
        return false;
    }
    frames = static_cast<std::int64_t>(std::floor(value + 0.5));
    return true;
}

Error extrapolate(const Timecode& base, double timestamp, double nowSec,
                  Timecode& result) noexcept {
    if (!std::isfinite(nowSec)) {
        return Error::NonFinite;
    }
    if (nowSec < timestamp) {
        return Error::OutOfOrder;
    }

    const double elapsed = nowSec - timestamp;
    if (!std::isfinite(elapsed)) {
        return Error::NonFinite;
    }

    std::int64_t delta{};
    if (!roundedFrames(elapsed, base.rate, delta)) {
        return Error::NonFinite;
    }
    return addFrames(base, delta, result);
}

bool isDropFrameCode(Rate rate) noexcept {
    return rate == Rate::Fps2997Drop;
}

} // namespace

bool isValidRate(Rate rate) noexcept {
    return nominalFps(rate) != 0;
}

double framesPerSecond(Rate rate) noexcept {
    switch (rate) {
    case Rate::Fps24: return 24.0;
    case Rate::Fps25: return 25.0;
    case Rate::Fps2997Drop: return 30000.0 / 1001.0;
    case Rate::Fps30: return 30.0;
    }
    return 0.0;
}

std::int64_t framesPerDay(Rate rate) noexcept {
    const auto nominal = nominalFps(rate);
    if (nominal == 0) {
        return 0;
    }
    constexpr std::int64_t secondsPerDay = 24 * 60 * 60;
    const std::int64_t nominalFrames = secondsPerDay * nominal;
    if (isDropFrameCode(rate)) {
        return nominalFrames - 2 * (24 * 60 - 24 * 6);
    }
    return nominalFrames;
}

Error validate(const Timecode& timecode) noexcept {
    if (!isValidRate(timecode.rate)) {
        return Error::InvalidRate;
    }
    const int fps = nominalFps(timecode.rate);
    if (timecode.h < 0 || timecode.h > 23 ||
        timecode.m < 0 || timecode.m > 59 ||
        timecode.s < 0 || timecode.s > 59 ||
        timecode.f < 0 || timecode.f >= fps) {
        return Error::InvalidTimecode;
    }
    if (isDropFrameCode(timecode.rate) && timecode.s == 0 &&
        timecode.m % 10 != 0 && timecode.f < 2) {
        return Error::InvalidTimecode;
    }
    return Error::None;
}

Error toFrames(const Timecode& timecode, std::int64_t& frames) noexcept {
    const Error validation = validate(timecode);
    if (validation != Error::None) {
        return validation;
    }

    const std::int64_t nominal = nominalFps(timecode.rate);
    const std::int64_t totalSeconds =
        static_cast<std::int64_t>(timecode.h) * 3600 +
        static_cast<std::int64_t>(timecode.m) * 60 + timecode.s;
    frames = totalSeconds * nominal + timecode.f;
    if (isDropFrameCode(timecode.rate)) {
        const std::int64_t totalMinutes =
            static_cast<std::int64_t>(timecode.h) * 60 + timecode.m;
        frames -= 2 * (totalMinutes - totalMinutes / 10);
    }
    return Error::None;
}

Error fromFrames(std::int64_t frames, Rate rate, Timecode& timecode) noexcept {
    if (!isValidRate(rate)) {
        return Error::InvalidRate;
    }

    const std::int64_t day = framesPerDay(rate);
    frames %= day;
    if (frames < 0) {
        frames += day;
    }

    std::int64_t nominalFrame = frames;
    const std::int64_t fps = nominalFps(rate);
    if (isDropFrameCode(rate)) {
        constexpr std::int64_t framesPerTenMinutes = 17982;
        const std::int64_t block = frames / framesPerTenMinutes;
        const std::int64_t remainder = frames % framesPerTenMinutes;
        nominalFrame += 18 * block;
        if (remainder >= 2) {
            nominalFrame += 2 * ((remainder - 2) / 1798);
        }
    }

    const std::int64_t totalSeconds = nominalFrame / fps;
    timecode.h = static_cast<int>(totalSeconds / 3600);
    timecode.m = static_cast<int>((totalSeconds / 60) % 60);
    timecode.s = static_cast<int>(totalSeconds % 60);
    timecode.f = static_cast<int>(nominalFrame % fps);
    timecode.rate = rate;
    return Error::None;
}

Error addFrames(const Timecode& timecode, std::int64_t delta,
                Timecode& result) noexcept {
    std::int64_t currentFrame{};
    const Error conversion = toFrames(timecode, currentFrame);
    if (conversion != Error::None) {
        return conversion;
    }

    const std::int64_t day = framesPerDay(timecode.rate);
    const std::int64_t wrappedDelta = delta % day;
    std::int64_t target = (currentFrame + wrappedDelta) % day;
    if (target < 0) {
        target += day;
    }
    return fromFrames(target, timecode.rate, result);
}

MtcDecoder::MtcDecoder(DecoderConfig config) {
    if (setConfig(config) != Error::None) {
        config_ = DecoderConfig{};
    }
}

Error MtcDecoder::setConfig(const DecoderConfig& config) {
    if (!validDecoderConfig(config)) {
        return fail(Error::InvalidConfig);
    }
    config_ = config;
    lastError_ = Error::None;
    return Error::None;
}

Error MtcDecoder::fail(Error error) noexcept {
    lastError_ = error;
    ++stats_.errors;
    return error;
}

Error MtcDecoder::acceptFrame(const Timecode& timecode, double nowSec) {
    const Error validation = validate(timecode);
    if (validation != Error::None) {
        return fail(validation);
    }

    if (haveAnchor_ && nowSec < anchorTime_) {
        return fail(Error::OutOfOrder);
    }
    if (haveAnchor_) {
        const double interval = nowSec - anchorTime_;
        if (interval > 0.0 && std::isfinite(interval)) {
            const double expected = 1.0 / framesPerSecond(timecode.rate);
            const double deviation = std::abs(interval - expected);
            stats_.jitterEstimateSec =
                stats_.jitterEstimateSec * 0.9 + deviation * 0.1;
        }
    }

    anchor_ = timecode;
    anchorTime_ = nowSec;
    haveAnchor_ = true;
    ++stats_.framesReceived;
    lastError_ = Error::None;
    return Error::None;
}

Error MtcDecoder::feedQuarterFrame(std::uint8_t dataByte, double nowSec) {
    if (!std::isfinite(nowSec)) {
        return fail(Error::NonFinite);
    }
    if (haveInputTime_ && nowSec < lastInputTime_) {
        return fail(Error::OutOfOrder);
    }
    haveInputTime_ = true;
    lastInputTime_ = nowSec;

    const int piece = static_cast<int>(dataByte >> 4);
    const std::uint8_t value = static_cast<std::uint8_t>(dataByte & 0x0f);
    if (piece > 7) {
        assembling_ = false;
        nextPiece_ = 0;
        return fail(Error::InvalidQuarterFrame);
    }
    if ((piece == 1 || piece == 3 || piece == 5) && value > 1) {
        assembling_ = false;
        nextPiece_ = 0;
        return fail(Error::InvalidQuarterFrame);
    }

    if (!assembling_) {
        if (piece != 0) {
            return fail(Error::OutOfOrder);
        }
        assembling_ = true;
        nextPiece_ = 0;
    }
    if (piece != nextPiece_) {
        if (piece == 0) {
            quarterFrames_[0] = value;
            nextPiece_ = 1;
            assembling_ = true;
        } else {
            assembling_ = false;
            nextPiece_ = 0;
        }
        return fail(Error::OutOfOrder);
    }

    quarterFrames_[static_cast<std::size_t>(piece)] = value;
    ++nextPiece_;
    if (piece != 7) {
        lastError_ = Error::None;
        return Error::None;
    }

    assembling_ = false;
    nextPiece_ = 0;

    const std::uint8_t rateAndHour = quarterFrames_[7];
    Timecode timecode;
    timecode.f = static_cast<int>(quarterFrames_[0]) |
                 (static_cast<int>(quarterFrames_[1] & 1u) << 4);
    timecode.s = static_cast<int>(quarterFrames_[2]) |
                 (static_cast<int>(quarterFrames_[3] & 1u) << 4);
    timecode.m = static_cast<int>(quarterFrames_[4]) |
                 (static_cast<int>(quarterFrames_[5] & 1u) << 4);
    timecode.h = static_cast<int>(quarterFrames_[6]) |
                 (static_cast<int>(rateAndHour & 3u) << 4);
    timecode.rate = rateFromCode(static_cast<int>(rateAndHour >> 2));

    return acceptFrame(timecode, nowSec);
}

Error MtcDecoder::feedFullFrameSysEx(
    std::span<const std::uint8_t> message, double nowSec) {
    if (!std::isfinite(nowSec)) {
        return fail(Error::NonFinite);
    }
    if (haveInputTime_ && nowSec < lastInputTime_) {
        return fail(Error::OutOfOrder);
    }
    if (message.size() != 10 || message[0] != 0xf0 ||
        message[1] != 0x7f || message[2] != 0x7f ||
        message[3] != 0x01 || message[4] != 0x01 ||
        message[9] != 0xf7) {
        return fail(Error::InvalidSysEx);
    }

    const std::uint8_t hourAndRate = message[5];
    if ((hourAndRate & 0x80u) != 0) {
        return fail(Error::InvalidSysEx);
    }

    Timecode timecode;
    timecode.h = static_cast<int>(hourAndRate & 0x1fu);
    timecode.m = static_cast<int>(message[6]);
    timecode.s = static_cast<int>(message[7]);
    timecode.f = static_cast<int>(message[8]);
    timecode.rate = rateFromCode(static_cast<int>((hourAndRate >> 5) & 3u));

    const Error validation = validate(timecode);
    if (validation != Error::None) {
        return fail(validation);
    }

    haveInputTime_ = true;
    lastInputTime_ = nowSec;
    return acceptFrame(timecode, nowSec);
}

Error MtcDecoder::current(double nowSec, Timecode& result) const {
    if (!std::isfinite(nowSec)) {
        return Error::NonFinite;
    }
    if (!haveAnchor_) {
        return Error::InvalidTimecode;
    }
    if (nowSec < anchorTime_) {
        return Error::OutOfOrder;
    }

    const double age = nowSec - anchorTime_;
    if (!std::isfinite(age)) {
        return Error::NonFinite;
    }
    if (age > config_.dropoutTimeoutSec) {
        return Error::InvalidTimecode;
    }

    Timecode advanced;
    const Error extrapolation = extrapolate(anchor_, anchorTime_, nowSec,
                                            advanced);
    if (extrapolation != Error::None) {
        return extrapolation;
    }
    return addFrames(advanced, config_.offsetFrames, result);
}

bool MtcDecoder::locked(double nowSec) const noexcept {
    if (!haveAnchor_ || !std::isfinite(nowSec) || nowSec < anchorTime_) {
        return false;
    }
    const double age = nowSec - anchorTime_;
    return std::isfinite(age) && age <= config_.dropoutTimeoutSec;
}

TimecodeArbiter::TimecodeArbiter(ArbiterConfig config) {
    if (setConfig(config) != Error::None) {
        config_ = ArbiterConfig{};
    }
}

Error TimecodeArbiter::setConfig(const ArbiterConfig& config) {
    if (!validArbiterConfig(config)) {
        return fail(Error::InvalidConfig);
    }
    config_ = config;
    lastError_ = Error::None;
    return Error::None;
}

std::size_t TimecodeArbiter::indexOf(Source source) noexcept {
    return source == Source::LTC ? 0u : 1u;
}

Error TimecodeArbiter::fail(Error error) noexcept {
    lastError_ = error;
    ++stats_.errors;
    return error;
}

Error TimecodeArbiter::update(Source source, const Timecode& timecode,
                              double nowSec, bool lockedValue) {
    if (source != Source::LTC && source != Source::MTC) {
        return fail(Error::InvalidConfig);
    }
    if (!std::isfinite(nowSec)) {
        return fail(Error::NonFinite);
    }
    const Error validation = validate(timecode);
    if (validation != Error::None) {
        return fail(validation);
    }

    Sample& sample = samples_[indexOf(source)];
    if (sample.present && nowSec < sample.timestamp) {
        return fail(Error::OutOfOrder);
    }

    sample.present = true;
    sample.timecode = timecode;
    sample.timestamp = nowSec;
    sample.locked = lockedValue;
    ++stats_.updates;
    updateDrift(nowSec);
    lastError_ = Error::None;
    return Error::None;
}

void TimecodeArbiter::updateDrift(double nowSec) noexcept {
    if (!samples_[0].present || !samples_[1].present ||
        !samples_[0].locked || !samples_[1].locked) {
        return;
    }

    std::int64_t framesLtc{};
    std::int64_t framesMtc{};
    if (toFrames(samples_[0].timecode, framesLtc) != Error::None ||
        toFrames(samples_[1].timecode, framesMtc) != Error::None) {
        return;
    }

    const double phaseLtc =
        static_cast<double>(framesLtc) /
            framesPerSecond(samples_[0].timecode.rate) -
        samples_[0].timestamp;
    const double phaseMtc =
        static_cast<double>(framesMtc) /
            framesPerSecond(samples_[1].timecode.rate) -
        samples_[1].timestamp;
    const double offset = std::remainder(phaseLtc - phaseMtc, 86400.0);
    if (!std::isfinite(offset)) {
        return;
    }

    // Coordinator fix (review): Codex stub never set driftPpm.
    // Phase offset change over elapsed virtual time -> ppm.
    if (haveDriftBaseline_ && nowSec > driftBaselineTime_) {
        double delta = std::remainder(offset - driftBaselineOffset_, 86400.0);
        double elapsed = nowSec - driftBaselineTime_;
        if (std::isfinite(delta) && elapsed > 0.0) {
            stats_.driftPpm = (delta / elapsed) * 1e6;
        }
    }
    if (!haveDriftBaseline_ || nowSec > driftBaselineTime_) {
        driftBaselineOffset_ = offset;
        driftBaselineTime_ = nowSec;
        haveDriftBaseline_ = true;
    }
}

std::optional<Source> TimecodeArbiter::resolveActive(double nowSec) {
    if (!std::isfinite(nowSec)) {
        fail(Error::NonFinite);
        return std::nullopt;
    }

    const auto fresh = [this, nowSec](Source source) {
        const Sample& sample = samples_[indexOf(source)];
        if (!sample.present || !sample.locked || nowSec < sample.timestamp) {
            return false;
        }
        const double age = nowSec - sample.timestamp;
        return std::isfinite(age) && age <= config_.staleTimeoutSec;
    };

    const Source fallback =
        config_.preferred == Source::LTC ? Source::MTC : Source::LTC;
    std::optional<Source> selected;
    if (fresh(config_.preferred)) {
        selected = config_.preferred;
    } else if (fresh(fallback)) {
        selected = fallback;
    }

    if (selected != observedActive_) {
        if (observedActive_.has_value() && selected.has_value()) {
            ++stats_.failovers;
        }
        observedActive_ = selected;
    }
    return selected;
}

std::optional<Source> TimecodeArbiter::activeSource(double nowSec) {
    const auto selected = resolveActive(nowSec);
    if (selected.has_value()) {
        lastError_ = Error::None;
    }
    return selected;
}

Error TimecodeArbiter::current(double nowSec, Source& source,
                               Timecode& result) {
    if (!std::isfinite(nowSec)) {
        return fail(Error::NonFinite);
    }
    const auto selected = resolveActive(nowSec);
    if (!selected.has_value()) {
        return fail(Error::InvalidTimecode);
    }

    const Sample& sample = samples_[indexOf(*selected)];
    Timecode advanced;
    const Error error =
        extrapolate(sample.timecode, sample.timestamp, nowSec, advanced);
    if (error != Error::None) {
        return fail(error);
    }

    source = *selected;
    result = advanced;
    lastError_ = Error::None;
    return Error::None;
}

Error TimecodeArbiter::setMark(const Timecode& timecode) {
    const Error validation = validate(timecode);
    if (validation != Error::None) {
        return fail(validation);
    }
    mark_ = timecode;
    markTriggered_ = false;
    havePollBaseline_ = false;
    lastError_ = Error::None;
    return Error::None;
}

bool TimecodeArbiter::poll(double nowSec) {
    if (!std::isfinite(nowSec)) {
        fail(Error::NonFinite);
        return false;
    }
    if (!mark_.has_value()) {
        havePollBaseline_ = false;
        lastError_ = Error::None;
        return false;
    }

    const auto selected = resolveActive(nowSec);
    if (!selected.has_value()) {
        havePollBaseline_ = false;
        lastError_ = Error::None;
        return false;
    }

    const Sample& sample = samples_[indexOf(*selected)];
    Timecode currentTimecode;
    const Error extrapolation =
        extrapolate(sample.timecode, sample.timestamp, nowSec,
                    currentTimecode);
    if (extrapolation != Error::None) {
        fail(extrapolation);
        havePollBaseline_ = false;
        return false;
    }

    std::int64_t currentFrame{};
    if (toFrames(currentTimecode, currentFrame) != Error::None) {
        fail(Error::InvalidTimecode);
        havePollBaseline_ = false;
        return false;
    }

    std::int64_t markFrame{};
    if (toFrames(*mark_, markFrame) != Error::None) {
        fail(Error::InvalidTimecode);
        havePollBaseline_ = false;
        return false;
    }

    if (mark_->rate != currentTimecode.rate) {
        const double markSeconds =
            static_cast<double>(markFrame) / framesPerSecond(mark_->rate);
        const double converted =
            markSeconds * framesPerSecond(currentTimecode.rate);
        if (!std::isfinite(converted) ||
            converted >= static_cast<double>(
                             std::numeric_limits<std::int64_t>::max()) -
                             2048.0) {
            fail(Error::NonFinite);
            havePollBaseline_ = false;
            return false;
        }
        markFrame = static_cast<std::int64_t>(std::floor(converted + 0.5));
        markFrame %= framesPerDay(currentTimecode.rate);
    }

    bool crossed = false;
    const bool sameTimeline =
        havePollBaseline_ && previousPollSource_ == *selected &&
        previousPollRate_ == currentTimecode.rate;
    if (sameTimeline && !markTriggered_) {
        if (config_.wrapMidnight) {
            const std::int64_t day = framesPerDay(currentTimecode.rate);
            std::int64_t distance = (markFrame - previousPollFrame_) % day;
            if (distance < 0) {
                distance += day;
            }
            if (distance == 0) {
                distance = day;
            }
            std::int64_t advance = currentFrame - previousPollFrame_;
            if (advance < 0) {
                advance += day;
            }
            crossed = advance > 0 && distance <= advance;
        } else if (currentFrame >= previousPollFrame_) {
            crossed = markFrame > previousPollFrame_ &&
                      markFrame <= currentFrame;
        }
    }

    previousPollFrame_ = currentFrame;
    previousPollSource_ = *selected;
    previousPollRate_ = currentTimecode.rate;
    havePollBaseline_ = true;
    lastError_ = Error::None;

    if (crossed) {
        markTriggered_ = true;
        ++stats_.markTriggers;
        return true;
    }
    return false;
}

} // namespace lumen::mtc
