#pragma once

#include <cstddef>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace lumen::calib {

enum class ErrorCode {
    empty_dataset,
    invalid_score,
    invalid_margin,
    invalid_config,
    not_fitted,
    insufficient_data
};

class Error final : public std::runtime_error {
public:
    Error(ErrorCode code, const std::string& message);
    [[nodiscard]] ErrorCode code() const noexcept;

private:
    ErrorCode code_;
};

enum class Method {
    identity,
    temperature,
    platt,
    isotonic_lite
};

inline constexpr double kUnspecifiedMargin = -1.0;

struct Sample {
    double score = 0.0;                 // Classifier confidence in [0, 1].
    bool label = false;                 // Whether the classifier was correct.
    std::size_t class_id = 0;
    double margin = kUnspecifiedMargin; // Optional top-one minus top-two margin in [0, 1].
};

struct Bin {
    double lower = 0.0;
    double upper = 0.0;
    std::size_t count = 0;
    double mean_confidence = 0.0;
    double accuracy = 0.0;
};

struct Metrics {
    std::size_t count = 0;
    double ece = 0.0;
    double brier = 0.0;
    double log_loss = 0.0;
};

struct CalibrationStats {
    bool fitted = false;
    Method method = Method::identity;
    std::size_t sample_count = 0;
    double temperature = 1.0;
    double platt_slope = 1.0;
    double platt_intercept = 0.0;
};

struct AbstentionPolicy {
    double min_confidence = 0.0;
    double min_margin = 0.0;
    std::map<std::size_t, double> per_class_min_confidence;
};

struct Decision {
    bool accepted = false;
    double calibrated_confidence = 0.0;
    double effective_margin = 0.0;
};

struct TradeoffPoint {
    double threshold = 0.0;
    std::size_t accepted = 0;
    std::size_t total = 0;
    double coverage = 0.0;
    double accuracy = 0.0;
};

struct DriftConfig {
    std::size_t min_window = 20;
    double confidence_delta_threshold = 0.15;
    double accuracy_delta_threshold = 0.15;
};

struct DriftReport {
    bool drift = false;
    double confidence_shift = 0.0;
    double accuracy_shift = 0.0;
    std::size_t baseline_count = 0;
    std::size_t recent_count = 0;
};

class Calibrator final {
public:
    explicit Calibrator(std::size_t reliability_bins = 10);

    void fit(const std::vector<Sample>& samples, Method method);
    [[nodiscard]] double calibrate(double score) const;
    [[nodiscard]] Metrics evaluate(const std::vector<Sample>& samples) const;
    [[nodiscard]] std::vector<Bin> reliability_diagram(
        const std::vector<Sample>& samples,
        std::size_t bins = 0) const;
    [[nodiscard]] Decision decide(
        const Sample& sample,
        const AbstentionPolicy& policy) const;
    [[nodiscard]] std::vector<TradeoffPoint> tradeoff_curve(
        const std::vector<Sample>& samples,
        const std::vector<double>& confidence_thresholds,
        double min_margin = 0.0) const;
    [[nodiscard]] DriftReport detect_drift(
        const std::vector<Sample>& baseline,
        const std::vector<Sample>& recent,
        const DriftConfig& config = {}) const;
    [[nodiscard]] CalibrationStats stats() const noexcept;

private:
    void require_fitted() const;

    std::size_t reliability_bins_;
    bool fitted_ = false;
    Method method_ = Method::identity;
    std::size_t sample_count_ = 0;
    double temperature_ = 1.0;
    double platt_slope_ = 1.0;
    double platt_intercept_ = 0.0;
    std::vector<double> isotonic_values_;
};

} // namespace lumen::calib
