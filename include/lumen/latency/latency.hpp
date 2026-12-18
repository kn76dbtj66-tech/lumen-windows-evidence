#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <vector>

namespace lumen::latency {

inline constexpr std::size_t stage_count = 3;

enum class Stage : std::size_t {
    preprocess = 0,
    infer = 1,
    postprocess = 2
};

enum class Percentile {
    p50,
    p95,
    p99
};

enum class Hint {
    batch,
    quantization,
    threads
};

const char* stage_name(Stage stage) noexcept;
const char* hint_name(Hint hint) noexcept;

class VirtualClock {
public:
    explicit VirtualClock(double initial_ms = 0.0);

    double now_ms() const noexcept;
    void advance(double delta_ms);

private:
    double now_ms_;
};

struct StageStats {
    bool has_data{};
    std::size_t count{};
    double total_ms{};
    double mean_ms{};
    double min_ms{};
    double max_ms{};
    double p50_ms{};
    double p95_ms{};
    double p99_ms{};

    double value(Percentile percentile) const noexcept;
};

class Recorder {
public:
    void record(Stage stage, double duration_ms);
    void record(Stage stage, double start_ms, double end_ms);

    const std::vector<double>& samples(Stage stage) const;
    StageStats stats(Stage stage) const;
    std::size_t sample_count() const noexcept;
    void clear() noexcept;

private:
    std::array<std::vector<double>, stage_count> samples_{};
};

struct Budget {
    std::array<double, stage_count> stage_ms{};
    double total_ms{};
};

struct BudgetCheck {
    Stage stage{};
    bool has_data{};
    double measured_ms{};
    double budget_ms{};
    bool within_budget{};
};

struct BudgetReport {
    std::array<BudgetCheck, stage_count> stages{};
    bool has_data{};
    double measured_total_ms{};
    double budget_total_ms{};
    bool total_within_budget{};
    bool within_budget{};
};

BudgetReport compare_budget(
    const Recorder& recorder,
    const Budget& budget,
    Percentile percentile = Percentile::p95);

struct Advice {
    Hint hint{};
    Stage stage{};
    bool supported_by_measurement{};
    double measured_p95_ms{};
    // Relative ranking key, not a prediction of time saved.
    double priority_score{};
    std::string rationale;
};

std::vector<Advice> advise(const Recorder& recorder);

struct Baseline {
    std::array<double, stage_count> p95_ms{};
    std::array<bool, stage_count> available{};
};

struct RegressionCheck {
    Stage stage{};
    bool has_data{};
    double baseline_p95_ms{};
    double current_p95_ms{};
    double change_percent{};
    bool regressed{};
};

Baseline capture_baseline(const Recorder& recorder);

std::array<RegressionCheck, stage_count> detect_regressions(
    const Recorder& current,
    const Baseline& baseline,
    double threshold_percent = 10.0);

} // namespace lumen::latency
