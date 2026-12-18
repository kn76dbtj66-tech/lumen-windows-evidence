#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>

namespace lumen::mtc {

enum class Rate { Fps24, Fps25, Fps2997Drop, Fps30 };

struct Timecode {
    int h{};
    int m{};
    int s{};
    int f{};
    Rate rate{Rate::Fps24};

    friend bool operator==(const Timecode&, const Timecode&) = default;
};

enum class Error {
    None,
    InvalidRate,
    InvalidTimecode,
    InvalidQuarterFrame,
    InvalidSysEx,
    OutOfOrder,
    NonFinite,
    InvalidConfig
};

bool isValidRate(Rate rate) noexcept;
double framesPerSecond(Rate rate) noexcept;
std::int64_t framesPerDay(Rate rate) noexcept;
Error validate(const Timecode& timecode) noexcept;
Error toFrames(const Timecode& timecode, std::int64_t& frames) noexcept;
Error fromFrames(std::int64_t frames, Rate rate, Timecode& timecode) noexcept;
Error addFrames(const Timecode& timecode, std::int64_t delta,
                Timecode& result) noexcept;

struct DecoderConfig {
    double dropoutTimeoutSec{1.0};
    std::int64_t offsetFrames{};
};

struct DecoderStats {
    std::uint64_t framesReceived{};
    std::uint64_t errors{};
    double jitterEstimateSec{};
};

class MtcDecoder {
public:
    explicit MtcDecoder(DecoderConfig config = {});

    Error setConfig(const DecoderConfig& config);
    const DecoderConfig& config() const noexcept { return config_; }

    Error feedQuarterFrame(std::uint8_t dataByte, double nowSec);
    Error feedFullFrameSysEx(std::span<const std::uint8_t> message,
                             double nowSec);

    Error current(double nowSec, Timecode& result) const;
    bool locked(double nowSec) const noexcept;
    bool hasTimecode() const noexcept { return haveAnchor_; }

    const DecoderStats& stats() const noexcept { return stats_; }
    Error lastError() const noexcept { return lastError_; }

private:
    Error acceptFrame(const Timecode& timecode, double nowSec);
    Error fail(Error error) noexcept;

    DecoderConfig config_{};
    DecoderStats stats_{};
    Error lastError_{Error::None};

    std::array<std::uint8_t, 8> quarterFrames_{};
    int nextPiece_{};
    bool assembling_{};

    bool haveInputTime_{};
    double lastInputTime_{};
    bool haveAnchor_{};
    Timecode anchor_{};
    double anchorTime_{};
};

enum class Source { LTC, MTC };

struct ArbiterConfig {
    Source preferred{Source::LTC};
    double staleTimeoutSec{1.0};
    bool wrapMidnight{true};
};

struct ArbiterStats {
    std::uint64_t updates{};
    std::uint64_t errors{};
    std::uint64_t failovers{};
    std::uint64_t markTriggers{};
    double driftPpm{};
};

class TimecodeArbiter {
public:
    explicit TimecodeArbiter(ArbiterConfig config = {});

    Error setConfig(const ArbiterConfig& config);
    const ArbiterConfig& config() const noexcept { return config_; }

    Error update(Source source, const Timecode& timecode, double nowSec,
                 bool locked);

    std::optional<Source> activeSource(double nowSec);
    Error current(double nowSec, Source& source, Timecode& result);

    Error setMark(const Timecode& timecode);
    bool poll(double nowSec);

    const ArbiterStats& stats() const noexcept { return stats_; }
    Error lastError() const noexcept { return lastError_; }

private:
    struct Sample {
        bool present{};
        Timecode timecode{};
        double timestamp{};
        bool locked{};
    };

    static std::size_t indexOf(Source source) noexcept;
    std::optional<Source> resolveActive(double nowSec);
    Error fail(Error error) noexcept;
    void updateDrift(double nowSec) noexcept;

    ArbiterConfig config_{};
    std::array<Sample, 2> samples_{};
    ArbiterStats stats_{};
    Error lastError_{Error::None};

    std::optional<Source> observedActive_{};
    std::optional<Timecode> mark_{};
    bool markTriggered_{};
    bool havePollBaseline_{};
    Source previousPollSource_{Source::LTC};
    Rate previousPollRate_{Rate::Fps24};
    std::int64_t previousPollFrame_{};
    bool haveDriftBaseline_{};
    double driftBaselineOffset_{};
    double driftBaselineTime_{};
};

} // namespace lumen::mtc
