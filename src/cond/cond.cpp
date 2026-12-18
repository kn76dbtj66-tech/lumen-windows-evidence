#include "lumen/cond/cond.hpp"

#include <algorithm>
#include <cmath>

namespace lumen::cond {
namespace {

bool is_unit_interval(double value) noexcept {
    return std::isfinite(value) && value >= 0.0 && value <= 1.0;
}

bool valid_config(const Config& config) noexcept {
    return std::isfinite(config.attack_ms) && config.attack_ms >= 0.0 &&
           std::isfinite(config.release_ms) && config.release_ms >= 0.0 &&
           std::isfinite(config.normalization_decay_per_second) &&
           config.normalization_decay_per_second >= 0.0 &&
           std::isfinite(config.minimum_normalization_span) &&
           config.minimum_normalization_span > 0.0 &&
           config.minimum_normalization_span <= 1.0 &&
           is_unit_interval(config.minimum_beat_confidence) &&
           is_unit_interval(config.minimum_section_confidence) &&
           std::isfinite(config.maximum_bpm) && config.maximum_bpm > 0.0 &&
           config.stale_after_ms > 0;
}

}  // namespace

Pipeline::Pipeline(Config config) : config_(config) {}

Result<Pipeline> Pipeline::create(const Config& config) {
    if (!valid_config(config)) {
        return Result<Pipeline>::failure(
            {ErrorCode::invalid_config, "conditioning configuration is invalid"});
    }
    return Result<Pipeline>::success(Pipeline(config));
}

double Pipeline::update_channel(
    ChannelState& state,
    double target,
    double dt_ms) noexcept {
    if (!state.initialized) {
        state.initialized = true;
        state.smoothed = target;
        state.minimum = target;
        state.maximum = target;
        return target;
    }

    const double tau_ms =
        target > state.smoothed ? config_.attack_ms : config_.release_ms;
    if (tau_ms <= 0.0) {
        state.smoothed = target;
    } else {
        const double alpha = 1.0 - std::exp(-dt_ms / tau_ms);
        state.smoothed += alpha * (target - state.smoothed);
    }

    const double decay =
        config_.normalization_decay_per_second * (dt_ms / 1000.0);
    state.minimum = std::min(state.smoothed, state.minimum + decay);
    state.maximum = std::max(state.smoothed, state.maximum - decay);
    return state.smoothed;
}

double Pipeline::normalize(const ChannelState& state) const noexcept {
    const double span = state.maximum - state.minimum;
    if (span < config_.minimum_normalization_span) {
        return 0.5;
    }
    const double value = (state.smoothed - state.minimum) / span;
    return std::clamp(value, 0.0, 1.0);
}

Result<ConditionedFeatures> Pipeline::process(
    const AudioFeatureFrame& frame,
    std::uint64_t now_ms) {
    ++statistics_.submitted;

    const auto fail = [this](ErrorCode code, const char* message) {
        ++statistics_.rejected;
        return Result<ConditionedFeatures>::failure({code, message});
    };

    const double values[] = {
        frame.energy,
        frame.bass,
        frame.mid,
        frame.high,
        frame.onset_strength,
        frame.bpm,
        frame.bpm_confidence,
        frame.beat_phase,
        frame.section_confidence
    };
    for (double value : values) {
        if (!std::isfinite(value)) {
            return fail(ErrorCode::non_finite, "frame contains a non-finite value");
        }
    }

    if (frame.energy < 0.0 || frame.energy > 1.0 ||
        frame.bass < 0.0 || frame.bass > 1.0 ||
        frame.mid < 0.0 || frame.mid > 1.0 ||
        frame.high < 0.0 || frame.high > 1.0 ||
        frame.onset_strength < 0.0 || frame.onset_strength > 1.0 ||
        frame.bpm < 0.0 || frame.bpm > config_.maximum_bpm ||
        !is_unit_interval(frame.bpm_confidence) ||
        frame.beat_phase < 0.0 || frame.beat_phase >= 1.0 ||
        !is_unit_interval(frame.section_confidence)) {
        return fail(ErrorCode::out_of_range, "frame value is outside its supported range");
    }

    if (frame.timestamp_ms > now_ms) {
        return fail(ErrorCode::future_timestamp, "frame timestamp is later than the virtual clock");
    }
    if (has_timestamp_ &&
        (frame.timestamp_ms <= last_frame_timestamp_ms_ || now_ms < last_now_ms_)) {
        return fail(ErrorCode::out_of_order, "frame or virtual clock moved backwards");
    }

    const double dt_ms = has_timestamp_
        ? static_cast<double>(frame.timestamp_ms - last_frame_timestamp_ms_)
        : 0.0;

    ConditionedFeatures output;
    output.source_timestamp_ms = frame.timestamp_ms;
    output.evaluated_at_ms = now_ms;
    output.bpm_confidence = frame.bpm_confidence;
    output.section_confidence = frame.section_confidence;

    output.energy = update_channel(channels_[0], frame.energy, dt_ms);
    output.bass = update_channel(channels_[1], frame.bass, dt_ms);
    output.mid = update_channel(channels_[2], frame.mid, dt_ms);
    output.high = update_channel(channels_[3], frame.high, dt_ms);
    output.onset_strength = update_channel(channels_[4], frame.onset_strength, dt_ms);

    output.energy_normalized = normalize(channels_[0]);
    output.bass_normalized = normalize(channels_[1]);
    output.mid_normalized = normalize(channels_[2]);
    output.high_normalized = normalize(channels_[3]);
    output.onset_normalized = normalize(channels_[4]);

    if (has_timestamp_ && dt_ms > 0.0) {
        const double dt_seconds = dt_ms / 1000.0;
        output.energy_trend_per_second =
            (output.energy - last_energy_) / dt_seconds;
    }

    const std::uint64_t age_ms = now_ms - frame.timestamp_ms;
    const bool stale = age_ms > config_.stale_after_ms;
    if (stale) {
        output.quality_flags |= QualityFlag::stale_input;
        ++statistics_.stale_frames;
        has_section_candidate_ = false;
    }

    const bool beat_confident =
        frame.bpm > 0.0 &&
        frame.bpm_confidence >= config_.minimum_beat_confidence;
    if (!beat_confident) {
        output.quality_flags |= QualityFlag::low_beat_confidence;
    } else if (!stale) {
        const double elapsed_ms = static_cast<double>(age_ms);
        const double beat_advance = elapsed_ms * frame.bpm / 60000.0;
        double phase = std::fmod(frame.beat_phase + beat_advance, 1.0);
        if (phase < 0.0) {
            phase += 1.0;
        }
        output.predicted_beat_phase = phase;
        ++statistics_.beat_predictions;
    }

    const bool section_confident =
        frame.section_confidence >= config_.minimum_section_confidence;
    if (!section_confident) {
        output.quality_flags |= QualityFlag::low_section_confidence;
        has_section_candidate_ = false;
    } else if (!stale) {
        if (has_stable_section_ && frame.section_id == stable_section_id_) {
            has_section_candidate_ = false;
        } else if (!has_section_candidate_ ||
                   frame.section_id != section_candidate_id_) {
            has_section_candidate_ = true;
            section_candidate_id_ = frame.section_id;
            section_candidate_since_ms_ = now_ms;
        }

        if (has_section_candidate_ &&
            now_ms - section_candidate_since_ms_ >= config_.section_debounce_ms) {
            const bool changed =
                !has_stable_section_ || stable_section_id_ != section_candidate_id_;
            stable_section_id_ = section_candidate_id_;
            has_stable_section_ = true;
            has_section_candidate_ = false;
            if (changed) {
                ++statistics_.section_transitions;
            }
        }
    }

    if (has_stable_section_) {
        output.section_id = stable_section_id_;
    }

    last_energy_ = output.energy;
    last_frame_timestamp_ms_ = frame.timestamp_ms;
    last_now_ms_ = now_ms;
    has_timestamp_ = true;
    ++statistics_.accepted;
    return Result<ConditionedFeatures>::success(output);
}

void Pipeline::reset() noexcept {
    channels_ = {};
    statistics_ = {};
    has_timestamp_ = false;
    last_frame_timestamp_ms_ = 0;
    last_now_ms_ = 0;
    last_energy_ = 0.0;
    has_stable_section_ = false;
    stable_section_id_ = 0;
    has_section_candidate_ = false;
    section_candidate_id_ = 0;
    section_candidate_since_ms_ = 0;
}

Statistics Pipeline::statistics() const noexcept {
    return statistics_;
}

}  // namespace lumen::cond
