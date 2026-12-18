#include "lumen/cond/cond.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <utility>

using lumen::cond::AudioFeatureFrame;
using lumen::cond::Config;
using lumen::cond::ErrorCode;
using lumen::cond::Pipeline;
using lumen::cond::QualityFlag;
using lumen::cond::has_flag;

namespace {

int checks = 0;

#define CHECK(condition)                                                        \
    do {                                                                        \
        ++checks;                                                               \
        if (!(condition)) {                                                     \
            std::cerr << "CHECK FAIL " << #condition << '\n';                   \
            return 1;                                                           \
        }                                                                       \
    } while (false)

AudioFeatureFrame frame_at(
    std::uint64_t timestamp_ms,
    double level,
    int section = 1) {
    AudioFeatureFrame frame;
    frame.timestamp_ms = timestamp_ms;
    frame.energy = level;
    frame.bass = level;
    frame.mid = level;
    frame.high = level;
    frame.onset_strength = level;
    frame.bpm = 120.0;
    frame.bpm_confidence = 0.9;
    frame.beat_phase = 0.9;
    frame.section_id = section;
    frame.section_confidence = 0.9;
    return frame;
}

Config test_config() {
    Config config;
    config.stale_after_ms = 10000;
    config.section_debounce_ms = 100;
    return config;
}

}  // namespace

int main() {
    Config smoothing_config = test_config();
    smoothing_config.attack_ms = 100.0;
    smoothing_config.release_ms = 100.0;
    auto smoothing_result = Pipeline::create(smoothing_config);
    CHECK(smoothing_result);
    Pipeline smoothing = std::move(smoothing_result).value();

    auto initial = smoothing.process(frame_at(0, 0.0), 0);
    CHECK(initial);
    auto attack = smoothing.process(frame_at(100, 1.0), 100);
    CHECK(attack);
    CHECK(attack.value().energy > 0.62 && attack.value().energy < 0.65);
    CHECK(attack.value().energy_normalized >= 0.0);
    CHECK(attack.value().energy_normalized <= 1.0);

    auto release = smoothing.process(frame_at(200, 0.0), 200);
    CHECK(release);
    CHECK(release.value().energy > 0.22 && release.value().energy < 0.25);
    CHECK(release.value().energy_normalized >= 0.0);
    CHECK(release.value().energy_normalized <= 1.0);

    Config normalization_config = test_config();
    auto normalization_result = Pipeline::create(normalization_config);
    CHECK(normalization_result);
    Pipeline normalization = std::move(normalization_result).value();
    for (std::uint64_t timestamp = 0; timestamp <= 1000; timestamp += 100) {
        const double level = (timestamp / 100) % 2 == 0 ? 0.1 : 0.95;
        auto normalized = normalization.process(frame_at(timestamp, level), timestamp);
        CHECK(normalized);
        CHECK(normalized.value().energy_normalized >= 0.0);
        CHECK(normalized.value().energy_normalized <= 1.0);
        CHECK(normalized.value().bass_normalized >= 0.0);
        CHECK(normalized.value().bass_normalized <= 1.0);
    }

    Config phase_config = test_config();
    phase_config.stale_after_ms = 1000;
    auto phase_result = Pipeline::create(phase_config);
    CHECK(phase_result);
    Pipeline phase_pipeline = std::move(phase_result).value();
    auto phase = phase_pipeline.process(frame_at(0, 0.5), 750);
    CHECK(phase);
    CHECK(phase.value().predicted_beat_phase.has_value());
    CHECK(std::abs(*phase.value().predicted_beat_phase - 0.4) < 1e-9);

    auto section_result = Pipeline::create(test_config());
    CHECK(section_result);
    Pipeline sections = std::move(section_result).value();
    auto section_start = sections.process(frame_at(0, 0.2, 7), 0);
    CHECK(section_start);
    CHECK(!section_start.value().section_id.has_value());

    auto section_ready = sections.process(frame_at(100, 0.2, 7), 100);
    CHECK(section_ready);
    CHECK(section_ready.value().section_id.has_value());
    CHECK(*section_ready.value().section_id == 7);

    auto candidate_start = sections.process(frame_at(200, 0.2, 9), 200);
    CHECK(candidate_start);
    CHECK(*candidate_start.value().section_id == 7);
    auto before_debounce = sections.process(frame_at(299, 0.2, 9), 299);
    CHECK(before_debounce);
    CHECK(*before_debounce.value().section_id == 7);
    auto after_debounce = sections.process(frame_at(300, 0.2, 9), 300);
    CHECK(after_debounce);
    CHECK(*after_debounce.value().section_id == 9);

    Config stale_config = test_config();
    stale_config.stale_after_ms = 100;
    auto stale_result = Pipeline::create(stale_config);
    CHECK(stale_result);
    Pipeline stale_pipeline = std::move(stale_result).value();
    auto stale = stale_pipeline.process(frame_at(0, 0.4), 101);
    CHECK(stale);
    CHECK(has_flag(stale.value().quality_flags, QualityFlag::stale_input));
    CHECK(!stale.value().predicted_beat_phase.has_value());

    Config invalid_config = test_config();
    invalid_config.attack_ms = -1.0;
    auto invalid_pipeline = Pipeline::create(invalid_config);
    CHECK(!invalid_pipeline);
    CHECK(invalid_pipeline.error().code == ErrorCode::invalid_config);

    auto error_result = Pipeline::create(test_config());
    CHECK(error_result);
    Pipeline errors = std::move(error_result).value();

    AudioFeatureFrame invalid_level = frame_at(0, 2.0);
    auto range_error = errors.process(invalid_level, 0);
    CHECK(!range_error);
    CHECK(range_error.error().code == ErrorCode::out_of_range);

    AudioFeatureFrame invalid_number = frame_at(0, 0.5);
    invalid_number.energy = std::numeric_limits<double>::quiet_NaN();
    auto number_error = errors.process(invalid_number, 0);
    CHECK(!number_error);
    CHECK(number_error.error().code == ErrorCode::non_finite);

    auto future_error = errors.process(frame_at(10, 0.5), 9);
    CHECK(!future_error);
    CHECK(future_error.error().code == ErrorCode::future_timestamp);

    auto valid = errors.process(frame_at(10, 0.5), 10);
    CHECK(valid);
    auto order_error = errors.process(frame_at(9, 0.5), 10);
    CHECK(!order_error);
    CHECK(order_error.error().code == ErrorCode::out_of_order);

    const auto stats = errors.statistics();
    CHECK(stats.accepted == 1);
    CHECK(stats.rejected == 4);

    std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
    return 0;
}
