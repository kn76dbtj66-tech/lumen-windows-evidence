#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <variant>

namespace lumen::cond {

enum class ErrorCode {
    invalid_config,
    non_finite,
    out_of_range,
    future_timestamp,
    out_of_order
};

struct Error {
    ErrorCode code;
    std::string message;
};

template <class T>
class Result final {
public:
    static Result success(T value) {
        return Result(std::move(value));
    }

    static Result failure(Error error) {
        return Result(std::move(error));
    }

    explicit operator bool() const noexcept {
        return std::holds_alternative<T>(data_);
    }

    T& value() & {
        return std::get<T>(data_);
    }

    const T& value() const& {
        return std::get<T>(data_);
    }

    T&& value() && {
        return std::move(std::get<T>(data_));
    }

    const Error& error() const {
        return std::get<Error>(data_);
    }

private:
    explicit Result(T value) : data_(std::move(value)) {}
    explicit Result(Error error) : data_(std::move(error)) {}

    std::variant<T, Error> data_;
};

struct AudioFeatureFrame {
    std::uint64_t timestamp_ms = 0;
    double energy = 0.0;
    double bass = 0.0;
    double mid = 0.0;
    double high = 0.0;
    double onset_strength = 0.0;
    double bpm = 0.0;
    double bpm_confidence = 0.0;
    double beat_phase = 0.0;
    int section_id = 0;
    double section_confidence = 0.0;
};

struct Config {
    double attack_ms = 60.0;
    double release_ms = 180.0;
    double normalization_decay_per_second = 0.08;
    double minimum_normalization_span = 0.02;
    double minimum_beat_confidence = 0.45;
    double minimum_section_confidence = 0.50;
    double maximum_bpm = 300.0;
    std::uint64_t stale_after_ms = 500;
    std::uint64_t section_debounce_ms = 150;
};

enum class QualityFlag : std::uint32_t {
    none = 0,
    stale_input = 1U << 0U,
    low_beat_confidence = 1U << 1U,
    low_section_confidence = 1U << 2U
};

constexpr QualityFlag operator|(QualityFlag left, QualityFlag right) noexcept {
    return static_cast<QualityFlag>(
        static_cast<std::uint32_t>(left) | static_cast<std::uint32_t>(right));
}

constexpr QualityFlag& operator|=(QualityFlag& left, QualityFlag right) noexcept {
    left = left | right;
    return left;
}

constexpr bool has_flag(QualityFlag flags, QualityFlag flag) noexcept {
    return (static_cast<std::uint32_t>(flags) &
            static_cast<std::uint32_t>(flag)) != 0U;
}

struct ConditionedFeatures {
    std::uint64_t source_timestamp_ms = 0;
    std::uint64_t evaluated_at_ms = 0;

    double energy = 0.0;
    double bass = 0.0;
    double mid = 0.0;
    double high = 0.0;
    double onset_strength = 0.0;

    double energy_normalized = 0.5;
    double bass_normalized = 0.5;
    double mid_normalized = 0.5;
    double high_normalized = 0.5;
    double onset_normalized = 0.5;

    double energy_trend_per_second = 0.0;
    double bpm_confidence = 0.0;
    double section_confidence = 0.0;

    std::optional<double> predicted_beat_phase;
    std::optional<int> section_id;

    QualityFlag quality_flags = QualityFlag::none;
};

struct Statistics {
    std::uint64_t submitted = 0;
    std::uint64_t accepted = 0;
    std::uint64_t rejected = 0;
    std::uint64_t stale_frames = 0;
    std::uint64_t beat_predictions = 0;
    std::uint64_t section_transitions = 0;
};

class Pipeline final {
public:
    static Result<Pipeline> create(const Config& config = Config{});

    Result<ConditionedFeatures> process(
        const AudioFeatureFrame& frame,
        std::uint64_t now_ms);

    void reset() noexcept;
    Statistics statistics() const noexcept;

private:
    struct ChannelState {
        bool initialized = false;
        double smoothed = 0.0;
        double minimum = 0.0;
        double maximum = 0.0;
    };

    explicit Pipeline(Config config);

    double update_channel(
        ChannelState& state,
        double target,
        double dt_ms) noexcept;
    double normalize(const ChannelState& state) const noexcept;

    Config config_;
    std::array<ChannelState, 5> channels_{};
    Statistics statistics_{};

    bool has_timestamp_ = false;
    std::uint64_t last_frame_timestamp_ms_ = 0;
    std::uint64_t last_now_ms_ = 0;
    double last_energy_ = 0.0;

    bool has_stable_section_ = false;
    int stable_section_id_ = 0;
    bool has_section_candidate_ = false;
    int section_candidate_id_ = 0;
    std::uint64_t section_candidate_since_ms_ = 0;
};

}  // namespace lumen::cond
