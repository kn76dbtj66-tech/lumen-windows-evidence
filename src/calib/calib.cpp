#include "lumen/calib/calib.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace lumen::calib {
namespace {

constexpr double kEpsilon = 1e-12;
constexpr double kRegularization = 1e-6;

void validate_score(double score) {
    if (!std::isfinite(score) || score < 0.0 || score > 1.0) {
        throw Error(ErrorCode::invalid_score, "score must be finite and in [0, 1]");
    }
}

void validate_sample(const Sample& sample) {
    validate_score(sample.score);
    if (sample.margin != kUnspecifiedMargin &&
        (!std::isfinite(sample.margin) || sample.margin < 0.0 || sample.margin > 1.0)) {
        throw Error(ErrorCode::invalid_margin, "margin must be -1 or finite and in [0, 1]");
    }
}

void validate_samples(const std::vector<Sample>& samples) {
    if (samples.empty()) {
        throw Error(ErrorCode::empty_dataset, "dataset must not be empty");
    }
    for (const Sample& sample : samples) {
        validate_sample(sample);
    }
}

void validate_unit_interval(double value, const char* name) {
    if (!std::isfinite(value) || value < 0.0 || value > 1.0) {
        throw Error(ErrorCode::invalid_config, std::string(name) + " must be finite and in [0, 1]");
    }
}

double sigmoid(double value) {
    if (value >= 0.0) {
        return 1.0 / (1.0 + std::exp(-value));
    }
    const double exp_value = std::exp(value);
    return exp_value / (1.0 + exp_value);
}

double logit(double probability) {
    const double clipped = std::clamp(probability, kEpsilon, 1.0 - kEpsilon);
    return std::log(clipped / (1.0 - clipped));
}

double logistic_loss(double value, bool label) {
    const double target = label ? 1.0 : 0.0;
    return std::max(value, 0.0) - target * value +
           std::log1p(std::exp(-std::abs(value)));
}

double probability_loss(double probability, bool label) {
    const double clipped = std::clamp(probability, kEpsilon, 1.0 - kEpsilon);
    return label ? -std::log(clipped) : -std::log1p(-clipped);
}

double temperature_objective(const std::vector<Sample>& samples, double log_temperature) {
    const double temperature = std::exp(log_temperature);
    double loss = 0.0;
    for (const Sample& sample : samples) {
        const double scaled_logit = logit(sample.score) / temperature;
        loss += logistic_loss(scaled_logit, sample.label);
    }
    return loss / static_cast<double>(samples.size());
}

double fit_temperature(const std::vector<Sample>& samples) {
    double low = -4.6;
    double high = 4.6;
    constexpr double ratio = 0.6180339887498948482;
    double left = high - ratio * (high - low);
    double right = low + ratio * (high - low);
    double left_loss = temperature_objective(samples, left);
    double right_loss = temperature_objective(samples, right);

    for (int iteration = 0; iteration < 100; ++iteration) {
        if (left_loss <= right_loss) {
            high = right;
            right = left;
            right_loss = left_loss;
            left = high - ratio * (high - low);
            left_loss = temperature_objective(samples, left);
        } else {
            low = left;
            left = right;
            left_loss = right_loss;
            right = low + ratio * (high - low);
            right_loss = temperature_objective(samples, right);
        }
    }
    return std::exp((low + high) * 0.5);
}

double platt_objective(const std::vector<Sample>& samples, double slope, double intercept) {
    double loss = 0.0;
    for (const Sample& sample : samples) {
        loss += logistic_loss(slope * logit(sample.score) + intercept, sample.label);
    }
    loss /= static_cast<double>(samples.size());
    return loss + 0.5 * kRegularization * (slope * slope + intercept * intercept);
}

std::pair<double, double> fit_platt(const std::vector<Sample>& samples) {
    double slope = 1.0;
    double intercept = 0.0;

    for (int iteration = 0; iteration < 100; ++iteration) {
        double gradient_slope = kRegularization * slope;
        double gradient_intercept = kRegularization * intercept;
        double hessian_ss = kRegularization;
        double hessian_si = 0.0;
        double hessian_ii = kRegularization;
        const double count = static_cast<double>(samples.size());

        for (const Sample& sample : samples) {
            const double feature = logit(sample.score);
            const double probability = sigmoid(slope * feature + intercept);
            const double residual = probability - (sample.label ? 1.0 : 0.0);
            const double weight = probability * (1.0 - probability);
            gradient_slope += residual * feature / count;
            gradient_intercept += residual / count;
            hessian_ss += weight * feature * feature / count;
            hessian_si += weight * feature / count;
            hessian_ii += weight / count;
        }

        const double determinant = hessian_ss * hessian_ii - hessian_si * hessian_si;
        if (!std::isfinite(determinant) || determinant <= 1e-18) {
            break;
        }

        const double delta_slope =
            (hessian_ii * gradient_slope - hessian_si * gradient_intercept) / determinant;
        const double delta_intercept =
            (hessian_ss * gradient_intercept - hessian_si * gradient_slope) / determinant;
        if (!std::isfinite(delta_slope) || !std::isfinite(delta_intercept)) {
            break;
        }

        const double current_loss = platt_objective(samples, slope, intercept);
        double step = 1.0;
        bool improved = false;
        for (int line_search = 0; line_search < 30; ++line_search) {
            const double candidate_slope =
                std::clamp(slope - step * delta_slope, -20.0, 20.0);
            const double candidate_intercept =
                std::clamp(intercept - step * delta_intercept, -20.0, 20.0);
            if (platt_objective(samples, candidate_slope, candidate_intercept) <= current_loss) {
                slope = candidate_slope;
                intercept = candidate_intercept;
                improved = true;
                break;
            }
            step *= 0.5;
        }

        if (!improved || (std::abs(step * delta_slope) < 1e-9 &&
                          std::abs(step * delta_intercept) < 1e-9)) {
            break;
        }
    }
    return {slope, intercept};
}

std::vector<double> fit_isotonic(
    const std::vector<Sample>& samples,
    std::size_t bins) {
    struct Pool {
        std::size_t first_bin;
        std::size_t last_bin;
        std::size_t count;
        double positives;

        [[nodiscard]] double rate() const {
            return positives / static_cast<double>(count);
        }
    };

    std::vector<std::size_t> counts(bins, 0);
    std::vector<double> positives(bins, 0.0);
    for (const Sample& sample : samples) {
        const std::size_t index =
            std::min(static_cast<std::size_t>(sample.score * static_cast<double>(bins)), bins - 1);
        ++counts[index];
        positives[index] += sample.label ? 1.0 : 0.0;
    }

    std::vector<Pool> pools;
    for (std::size_t index = 0; index < bins; ++index) {
        if (counts[index] == 0) {
            continue;
        }
        pools.push_back(Pool{index, index, counts[index], positives[index]});
        while (pools.size() >= 2 &&
               pools[pools.size() - 2].rate() > pools.back().rate()) {
            const Pool right = pools.back();
            pools.pop_back();
            Pool& left = pools.back();
            left.last_bin = right.last_bin;
            left.count += right.count;
            left.positives += right.positives;
        }
    }

    std::vector<double> values(bins, std::numeric_limits<double>::quiet_NaN());
    for (const Pool& pool : pools) {
        for (std::size_t index = pool.first_bin; index <= pool.last_bin; ++index) {
            values[index] = pool.rate();
        }
    }

    std::size_t first_filled = 0;
    while (first_filled < bins && !std::isfinite(values[first_filled])) {
        ++first_filled;
    }
    if (first_filled == bins) {
        return std::vector<double>(bins, 0.5);
    }
    for (std::size_t index = 0; index < first_filled; ++index) {
        values[index] = values[first_filled];
    }
    for (std::size_t index = first_filled + 1; index < bins; ++index) {
        if (!std::isfinite(values[index])) {
            values[index] = values[index - 1];
        }
    }
    return values;
}

std::size_t bin_index(double probability, std::size_t bins) {
    return std::min(
        static_cast<std::size_t>(probability * static_cast<double>(bins)),
        bins - 1);
}

double effective_margin(const Sample& sample, double calibrated_confidence) {
    if (sample.margin != kUnspecifiedMargin) {
        return sample.margin;
    }
    return std::abs(2.0 * calibrated_confidence - 1.0);
}

} // namespace

Error::Error(ErrorCode code, const std::string& message)
    : std::runtime_error(message), code_(code) {}

ErrorCode Error::code() const noexcept {
    return code_;
}

Calibrator::Calibrator(std::size_t reliability_bins)
    : reliability_bins_(reliability_bins) {
    if (reliability_bins_ == 0) {
        throw Error(ErrorCode::invalid_config, "reliability bin count must be positive");
    }
}

void Calibrator::fit(const std::vector<Sample>& samples, Method method) {
    validate_samples(samples);

    switch (method) {
    case Method::identity:
    case Method::temperature:
    case Method::platt:
    case Method::isotonic_lite:
        break;
    default:
        throw Error(ErrorCode::invalid_config, "unknown calibration method");
    }

    double new_temperature = 1.0;
    double new_slope = 1.0;
    double new_intercept = 0.0;
    std::vector<double> new_isotonic_values;

    if (method == Method::temperature) {
        new_temperature = fit_temperature(samples);
    } else if (method == Method::platt) {
        const auto parameters = fit_platt(samples);
        new_slope = parameters.first;
        new_intercept = parameters.second;
    } else if (method == Method::isotonic_lite) {
        new_isotonic_values = fit_isotonic(samples, reliability_bins_);
    }

    method_ = method;
    sample_count_ = samples.size();
    temperature_ = new_temperature;
    platt_slope_ = new_slope;
    platt_intercept_ = new_intercept;
    isotonic_values_ = std::move(new_isotonic_values);
    fitted_ = true;
}

void Calibrator::require_fitted() const {
    if (!fitted_) {
        throw Error(ErrorCode::not_fitted, "calibrator must be fitted before use");
    }
}

double Calibrator::calibrate(double score) const {
    require_fitted();
    validate_score(score);

    switch (method_) {
    case Method::identity:
        return score;
    case Method::temperature:
        return sigmoid(logit(score) / temperature_);
    case Method::platt:
        return sigmoid(platt_slope_ * logit(score) + platt_intercept_);
    case Method::isotonic_lite:
        return isotonic_values_[bin_index(score, isotonic_values_.size())];
    }
    throw Error(ErrorCode::invalid_config, "unknown fitted calibration method");
}

Metrics Calibrator::evaluate(const std::vector<Sample>& samples) const {
    require_fitted();
    validate_samples(samples);

    Metrics result;
    result.count = samples.size();
    double brier_sum = 0.0;
    double loss_sum = 0.0;
    for (const Sample& sample : samples) {
        const double probability = calibrate(sample.score);
        const double target = sample.label ? 1.0 : 0.0;
        const double error = probability - target;
        brier_sum += error * error;
        loss_sum += probability_loss(probability, sample.label);
    }
    result.brier = brier_sum / static_cast<double>(samples.size());
    result.log_loss = loss_sum / static_cast<double>(samples.size());

    const std::vector<Bin> diagram = reliability_diagram(samples);
    for (const Bin& bin : diagram) {
        result.ece += static_cast<double>(bin.count) / static_cast<double>(samples.size()) *
                      std::abs(bin.mean_confidence - bin.accuracy);
    }
    return result;
}

std::vector<Bin> Calibrator::reliability_diagram(
    const std::vector<Sample>& samples,
    std::size_t bins) const {
    require_fitted();
    validate_samples(samples);
    if (bins == 0) {
        bins = reliability_bins_;
    }
    if (bins == 0) {
        throw Error(ErrorCode::invalid_config, "reliability bin count must be positive");
    }

    std::vector<Bin> result(bins);
    for (std::size_t index = 0; index < bins; ++index) {
        result[index].lower = static_cast<double>(index) / static_cast<double>(bins);
        result[index].upper = static_cast<double>(index + 1) / static_cast<double>(bins);
    }

    for (const Sample& sample : samples) {
        const double probability = calibrate(sample.score);
        Bin& bin = result[bin_index(probability, bins)];
        ++bin.count;
        bin.mean_confidence += probability;
        bin.accuracy += sample.label ? 1.0 : 0.0;
    }

    for (Bin& bin : result) {
        if (bin.count != 0) {
            const double count = static_cast<double>(bin.count);
            bin.mean_confidence /= count;
            bin.accuracy /= count;
        }
    }
    return result;
}

Decision Calibrator::decide(
    const Sample& sample,
    const AbstentionPolicy& policy) const {
    require_fitted();
    validate_sample(sample);
    validate_unit_interval(policy.min_confidence, "minimum confidence");
    validate_unit_interval(policy.min_margin, "minimum margin");
    for (const auto& entry : policy.per_class_min_confidence) {
        validate_unit_interval(entry.second, "per-class minimum confidence");
    }

    Decision result;
    result.calibrated_confidence = calibrate(sample.score);
    result.effective_margin = effective_margin(sample, result.calibrated_confidence);
    double threshold = policy.min_confidence;
    const auto class_threshold = policy.per_class_min_confidence.find(sample.class_id);
    if (class_threshold != policy.per_class_min_confidence.end()) {
        threshold = class_threshold->second;
    }
    result.accepted = result.calibrated_confidence >= threshold &&
                      result.effective_margin >= policy.min_margin;
    return result;
}

std::vector<TradeoffPoint> Calibrator::tradeoff_curve(
    const std::vector<Sample>& samples,
    const std::vector<double>& confidence_thresholds,
    double min_margin) const {
    require_fitted();
    validate_samples(samples);
    validate_unit_interval(min_margin, "minimum margin");

    std::vector<TradeoffPoint> result;
    result.reserve(confidence_thresholds.size());
    for (double threshold : confidence_thresholds) {
        validate_unit_interval(threshold, "confidence threshold");
        TradeoffPoint point;
        point.threshold = threshold;
        point.total = samples.size();

        for (const Sample& sample : samples) {
            const double probability = calibrate(sample.score);
            if (probability >= threshold && effective_margin(sample, probability) >= min_margin) {
                ++point.accepted;
                point.accuracy += sample.label ? 1.0 : 0.0;
            }
        }

        point.coverage = static_cast<double>(point.accepted) /
                         static_cast<double>(point.total);
        if (point.accepted != 0) {
            point.accuracy /= static_cast<double>(point.accepted);
        }
        result.push_back(point);
    }
    return result;
}

DriftReport Calibrator::detect_drift(
    const std::vector<Sample>& baseline,
    const std::vector<Sample>& recent,
    const DriftConfig& config) const {
    validate_samples(baseline);
    validate_samples(recent);
    if (config.min_window == 0 ||
        !std::isfinite(config.confidence_delta_threshold) ||
        config.confidence_delta_threshold < 0.0 ||
        config.confidence_delta_threshold > 1.0 ||
        !std::isfinite(config.accuracy_delta_threshold) ||
        config.accuracy_delta_threshold < 0.0 ||
        config.accuracy_delta_threshold > 1.0) {
        throw Error(ErrorCode::invalid_config, "invalid drift detection configuration");
    }
    if (baseline.size() < config.min_window || recent.size() < config.min_window) {
        throw Error(ErrorCode::insufficient_data, "drift windows are smaller than min_window");
    }

    const auto means = [](const std::vector<Sample>& samples) {
        double confidence = 0.0;
        double accuracy = 0.0;
        for (const Sample& sample : samples) {
            confidence += sample.score;
            accuracy += sample.label ? 1.0 : 0.0;
        }
        const double count = static_cast<double>(samples.size());
        return std::pair<double, double>{confidence / count, accuracy / count};
    };

    const auto baseline_means = means(baseline);
    const auto recent_means = means(recent);
    DriftReport report;
    report.baseline_count = baseline.size();
    report.recent_count = recent.size();
    report.confidence_shift = recent_means.first - baseline_means.first;
    report.accuracy_shift = recent_means.second - baseline_means.second;
    report.drift =
        std::abs(report.confidence_shift) > config.confidence_delta_threshold ||
        std::abs(report.accuracy_shift) > config.accuracy_delta_threshold;
    return report;
}

CalibrationStats Calibrator::stats() const noexcept {
    return CalibrationStats{
        fitted_,
        method_,
        sample_count_,
        temperature_,
        platt_slope_,
        platt_intercept_};
}

} // namespace lumen::calib
