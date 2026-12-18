#include "lumen/latency/latency.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace lumen::latency {
namespace {

constexpr std::array<Stage, stage_count> stages{
    Stage::preprocess,
    Stage::infer,
    Stage::postprocess
};

std::size_t index_of(Stage stage)
{
    const auto index = static_cast<std::size_t>(stage);
    if (index >= stage_count) {
        throw std::invalid_argument("invalid latency stage");
    }
    return index;
}

void require_finite_nonnegative(double value, const char* message)
{
    if (!std::isfinite(value) || value < 0.0) {
        throw std::invalid_argument(message);
    }
}

double nearest_rank(const std::vector<double>& sorted, double fraction)
{
    if (sorted.empty()) {
        return 0.0;
    }

    const auto rank = static_cast<std::size_t>(
        std::ceil(fraction * static_cast<double>(sorted.size())));
    const auto bounded_rank = std::max<std::size_t>(
        1, std::min(rank, sorted.size()));
    return sorted[bounded_rank - 1];
}

Stage bottleneck_stage(const Recorder& recorder)
{
    Stage bottleneck = Stage::preprocess;
    double longest = -1.0;

    for (const Stage stage : stages) {
        const auto stage_stats = recorder.stats(stage);
        if (stage_stats.has_data && stage_stats.p95_ms > longest) {
            longest = stage_stats.p95_ms;
            bottleneck = stage;
        }
    }

    return bottleneck;
}

double p95_for(const Recorder& recorder, Stage stage, bool& has_data)
{
    const auto stage_stats = recorder.stats(stage);
    has_data = stage_stats.has_data;
    return stage_stats.p95_ms;
}

} // namespace

const char* stage_name(Stage stage) noexcept
{
    switch (stage) {
    case Stage::preprocess:
        return "preprocess";
    case Stage::infer:
        return "infer";
    case Stage::postprocess:
        return "postprocess";
    }
    return "unknown";
}

const char* hint_name(Hint hint) noexcept
{
    switch (hint) {
    case Hint::batch:
        return "batch";
    case Hint::quantization:
        return "quantization";
    case Hint::threads:
        return "threads";
    }
    return "unknown";
}

VirtualClock::VirtualClock(double initial_ms)
    : now_ms_(initial_ms)
{
    if (!std::isfinite(initial_ms)) {
        throw std::invalid_argument("virtual clock time must be finite");
    }
}

double VirtualClock::now_ms() const noexcept
{
    return now_ms_;
}

void VirtualClock::advance(double delta_ms)
{
    require_finite_nonnegative(delta_ms, "clock advance must be finite and nonnegative");
    const double next = now_ms_ + delta_ms;
    if (!std::isfinite(next)) {
        throw std::overflow_error("virtual clock time overflow");
    }
    now_ms_ = next;
}

double StageStats::value(Percentile percentile) const noexcept
{
    switch (percentile) {
    case Percentile::p50:
        return p50_ms;
    case Percentile::p95:
        return p95_ms;
    case Percentile::p99:
        return p99_ms;
    }
    return 0.0;
}

void Recorder::record(Stage stage, double duration_ms)
{
    require_finite_nonnegative(duration_ms, "latency must be finite and nonnegative");
    samples_[index_of(stage)].push_back(duration_ms);
}

void Recorder::record(Stage stage, double start_ms, double end_ms)
{
    if (!std::isfinite(start_ms) || !std::isfinite(end_ms) || end_ms < start_ms) {
        throw std::invalid_argument("latency interval must be finite and nondecreasing");
    }

    const double duration_ms = end_ms - start_ms;
    if (!std::isfinite(duration_ms)) {
        throw std::overflow_error("latency interval overflow");
    }
    record(stage, duration_ms);
}

const std::vector<double>& Recorder::samples(Stage stage) const
{
    return samples_[index_of(stage)];
}

StageStats Recorder::stats(Stage stage) const
{
    const auto& recorded = samples_[index_of(stage)];
    StageStats result{};
    if (recorded.empty()) {
        return result;
    }

    std::vector<double> sorted = recorded;
    std::sort(sorted.begin(), sorted.end());

    long double total = 0.0L;
    for (const double sample : sorted) {
        total += static_cast<long double>(sample);
    }

    const double total_ms = static_cast<double>(total);
    if (!std::isfinite(total_ms)) {
        throw std::overflow_error("latency total overflow");
    }

    result.has_data = true;
    result.count = sorted.size();
    result.total_ms = total_ms;
    result.mean_ms = total_ms / static_cast<double>(sorted.size());
    result.min_ms = sorted.front();
    result.max_ms = sorted.back();
    result.p50_ms = nearest_rank(sorted, 0.50);
    result.p95_ms = nearest_rank(sorted, 0.95);
    result.p99_ms = nearest_rank(sorted, 0.99);
    return result;
}

std::size_t Recorder::sample_count() const noexcept
{
    std::size_t count = 0;
    for (const auto& stage_samples : samples_) {
        count += stage_samples.size();
    }
    return count;
}

void Recorder::clear() noexcept
{
    for (auto& stage_samples : samples_) {
        stage_samples.clear();
    }
}

BudgetReport compare_budget(
    const Recorder& recorder,
    const Budget& budget,
    Percentile percentile)
{
    require_finite_nonnegative(budget.total_ms, "total budget must be finite and nonnegative");
    for (const double stage_budget : budget.stage_ms) {
        require_finite_nonnegative(stage_budget, "stage budget must be finite and nonnegative");
    }

    BudgetReport report{};
    report.budget_total_ms = budget.total_ms;
    report.has_data = true;
    report.within_budget = true;

    for (std::size_t i = 0; i < stage_count; ++i) {
        const Stage stage = stages[i];
        const auto stage_stats = recorder.stats(stage);
        auto& check = report.stages[i];
        check.stage = stage;
        check.has_data = stage_stats.has_data;
        check.measured_ms = stage_stats.value(percentile);
        check.budget_ms = budget.stage_ms[i];
        check.within_budget = check.has_data && check.measured_ms <= check.budget_ms;

        report.has_data = report.has_data && check.has_data;
        report.measured_total_ms += check.measured_ms;
        report.within_budget = report.within_budget && check.within_budget;
    }

    report.total_within_budget =
        report.has_data && report.measured_total_ms <= report.budget_total_ms;
    report.within_budget = report.within_budget && report.total_within_budget;
    return report;
}

std::vector<Advice> advise(const Recorder& recorder)
{
    if (recorder.sample_count() == 0) {
        return {};
    }

    const Stage bottleneck = bottleneck_stage(recorder);
    bool bottleneck_has_data = false;
    const double bottleneck_p95 = p95_for(recorder, bottleneck, bottleneck_has_data);

    bool inference_has_data = false;
    const double inference_p95 =
        p95_for(recorder, Stage::infer, inference_has_data);

    std::vector<Advice> advice;
    advice.reserve(3);

    advice.push_back(Advice{
        Hint::batch,
        bottleneck,
        bottleneck_has_data,
        bottleneck_p95,
        bottleneck_p95,
        std::string("Investigate batching around the measured ") +
            stage_name(bottleneck) + " p95 bottleneck."
    });

    advice.push_back(Advice{
        Hint::quantization,
        Stage::infer,
        inference_has_data,
        inference_p95,
        inference_p95 * 1.10,
        inference_has_data
            ? "Investigate quantization against the measured inference p95."
            : "Inference has no samples yet; measure it before assessing quantization."
    });

    advice.push_back(Advice{
        Hint::threads,
        bottleneck,
        bottleneck_has_data,
        bottleneck_p95,
        bottleneck_p95 * 0.90,
        std::string("Investigate thread settings for the measured ") +
            stage_name(bottleneck) + " p95 bottleneck."
    });

    std::stable_sort(
        advice.begin(),
        advice.end(),
        [](const Advice& left, const Advice& right) {
            return left.priority_score > right.priority_score;
        });
    return advice;
}

Baseline capture_baseline(const Recorder& recorder)
{
    Baseline baseline{};
    for (std::size_t i = 0; i < stage_count; ++i) {
        const auto stage_stats = recorder.stats(stages[i]);
        baseline.available[i] = stage_stats.has_data;
        baseline.p95_ms[i] = stage_stats.p95_ms;
    }
    return baseline;
}

std::array<RegressionCheck, stage_count> detect_regressions(
    const Recorder& current,
    const Baseline& baseline,
    double threshold_percent)
{
    require_finite_nonnegative(
        threshold_percent,
        "regression threshold must be finite and nonnegative");

    std::array<RegressionCheck, stage_count> checks{};
    for (std::size_t i = 0; i < stage_count; ++i) {
        const auto current_stats = current.stats(stages[i]);
        auto& check = checks[i];
        check.stage = stages[i];
        check.has_data = baseline.available[i] && current_stats.has_data;
        check.baseline_p95_ms = baseline.p95_ms[i];
        check.current_p95_ms = current_stats.p95_ms;

        if (!check.has_data) {
            continue;
        }

        if (check.baseline_p95_ms == 0.0) {
            check.change_percent =
                check.current_p95_ms == 0.0
                    ? 0.0
                    : std::numeric_limits<double>::infinity();
        } else {
            check.change_percent =
                ((check.current_p95_ms - check.baseline_p95_ms) /
                 check.baseline_p95_ms) * 100.0;
        }
        check.regressed = check.change_percent > threshold_percent;
    }
    return checks;
}

} // namespace lumen::latency
