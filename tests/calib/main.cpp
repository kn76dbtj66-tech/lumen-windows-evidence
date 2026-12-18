#include "lumen/calib/calib.hpp"

#include <cmath>
#include <cstddef>
#include <iostream>
#include <vector>

using lumen::calib::AbstentionPolicy;
using lumen::calib::Calibrator;
using lumen::calib::DriftConfig;
using lumen::calib::Error;
using lumen::calib::ErrorCode;
using lumen::calib::Method;
using lumen::calib::Sample;

namespace {

int checks = 0;
int passed = 0;

#define CHECK(expression)                                                          \
    do {                                                                           \
        ++checks;                                                                  \
        if (expression) {                                                          \
            ++passed;                                                              \
        } else {                                                                   \
            std::cerr << "FAIL line " << __LINE__ << ": " #expression << '\n';    \
        }                                                                          \
    } while (false)

template <typename Function>
bool throws_code(Function function, ErrorCode expected) {
    try {
        function();
    } catch (const Error& error) {
        return error.code() == expected;
    } catch (...) {
        return false;
    }
    return false;
}

double sigmoid(double value) {
    if (value >= 0.0) {
        return 1.0 / (1.0 + std::exp(-value));
    }
    const double exp_value = std::exp(value);
    return exp_value / (1.0 + exp_value);
}

std::vector<Sample> overconfident_samples() {
    std::vector<Sample> samples;
    const std::vector<double> scores{0.65, 0.75, 0.85, 0.95};
    constexpr std::size_t per_score = 1000;
    for (double score : scores) {
        const double target_rate = sigmoid(std::log(score / (1.0 - score)) / 2.0);
        const std::size_t positive_count =
            static_cast<std::size_t>(std::lround(target_rate * static_cast<double>(per_score)));
        for (std::size_t index = 0; index < per_score; ++index) {
            samples.push_back(Sample{score, index < positive_count, 0});
        }
    }
    return samples;
}

} // namespace

int main() {
    const std::vector<Sample> synthetic = overconfident_samples();

    Calibrator identity;
    identity.fit(synthetic, Method::identity);
    const auto identity_metrics = identity.evaluate(synthetic);

    Calibrator temperature;
    temperature.fit(synthetic, Method::temperature);
    const auto temperature_metrics = temperature.evaluate(synthetic);
    CHECK(temperature_metrics.ece < identity_metrics.ece);
    CHECK(temperature.stats().temperature > 1.5 &&
          temperature.stats().temperature < 2.5);

    const auto diagram = temperature.reliability_diagram(synthetic);
    std::size_t binned_count = 0;
    bool bins_sane = diagram.size() == 10;
    for (const auto& bin : diagram) {
        binned_count += bin.count;
        bins_sane = bins_sane && bin.lower >= 0.0 && bin.upper <= 1.0 &&
                    bin.lower < bin.upper && std::isfinite(bin.mean_confidence) &&
                    std::isfinite(bin.accuracy) && bin.accuracy >= 0.0 &&
                    bin.accuracy <= 1.0;
    }
    CHECK(bins_sane);
    CHECK(binned_count == synthetic.size());
    CHECK(temperature_metrics.count == synthetic.size());
    CHECK(temperature_metrics.brier >= 0.0 && temperature_metrics.log_loss >= 0.0);

    std::vector<Sample> abstention_samples;
    for (std::size_t index = 0; index < 100; ++index) {
        abstention_samples.push_back(Sample{0.55, index < 55, 1});
        abstention_samples.push_back(Sample{0.90, index < 95, 2});
    }
    Calibrator abstention_calibrator;
    abstention_calibrator.fit(abstention_samples, Method::identity);
    const auto curve =
        abstention_calibrator.tradeoff_curve(abstention_samples, {0.5, 0.8});
    CHECK(curve.size() == 2);
    CHECK(curve[1].coverage < curve[0].coverage);
    CHECK(curve[1].accuracy > curve[0].accuracy);

    AbstentionPolicy per_class_policy;
    per_class_policy.min_confidence = 0.5;
    per_class_policy.per_class_min_confidence[1] = 0.9;
    CHECK(!abstention_calibrator.decide(abstention_samples.front(), per_class_policy).accepted);
    CHECK(abstention_calibrator.decide(abstention_samples[1], per_class_policy).accepted);

    AbstentionPolicy margin_policy;
    margin_policy.min_confidence = 0.5;
    margin_policy.min_margin = 0.1;
    Sample narrow_margin{0.95, true, 0, 0.05};
    CHECK(!abstention_calibrator.decide(narrow_margin, margin_policy).accepted);

    std::vector<Sample> baseline;
    std::vector<Sample> recent;
    for (std::size_t index = 0; index < 20; ++index) {
        baseline.push_back(Sample{0.9, true, 0});
        recent.push_back(Sample{0.3, false, 0});
    }
    const auto drift = identity.detect_drift(baseline, recent, DriftConfig{10, 0.2, 0.2});
    CHECK(drift.drift);
    CHECK(drift.confidence_shift < -0.2);
    CHECK(drift.accuracy_shift < -0.2);

    CHECK(throws_code(
        [] {
            Calibrator unfit;
            (void)unfit.calibrate(0.5);
        },
        ErrorCode::not_fitted));
    CHECK(throws_code(
        [] {
            Calibrator calibrator;
            calibrator.fit({}, Method::identity);
        },
        ErrorCode::empty_dataset));
    CHECK(throws_code(
        [] {
            Calibrator calibrator;
            calibrator.fit({Sample{-0.1, true, 0}}, Method::identity);
        },
        ErrorCode::invalid_score));
    CHECK(throws_code(
        [] {
            Calibrator calibrator(0);
            (void)calibrator;
        },
        ErrorCode::invalid_config));
    CHECK(throws_code(
        [&abstention_calibrator] {
            AbstentionPolicy policy;
            policy.min_confidence = 1.1;
            (void)abstention_calibrator.decide(Sample{0.9, true, 0}, policy);
        },
        ErrorCode::invalid_config));
    CHECK(throws_code(
        [&identity, &baseline] {
            (void)identity.detect_drift(baseline, baseline, DriftConfig{21, 0.2, 0.2});
        },
        ErrorCode::insufficient_data));

    std::cout << "CHECK PASS " << passed << "/" << checks << '\n';
    return passed == checks ? 0 : 1;
}
