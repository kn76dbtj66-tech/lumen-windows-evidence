#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::perfbudget {

enum class ProfileId : std::uint8_t {
    LowPowerLaptop,
    Balanced,
    Performance
};

struct ThermalStep {
    double threshold_c{};
    double cpu_cap_multiplier{1.0};
    double throughput_floor_multiplier{1.0};
    double latency_ceiling_multiplier{1.0};
};

struct BudgetProfile {
    ProfileId id{ProfileId::Balanced};
    std::string_view name{"balanced"};
    double max_cpu_percent{65.0};
    double max_ram_mb{4096.0};
    double min_tokens_per_second{20.0};
    double max_first_token_latency_ms{1200.0};
    double max_response_latency_ms{8000.0};
    std::array<ThermalStep, 3> thermal_steps{};
};

struct EffectiveBudget {
    double max_cpu_percent{};
    double max_ram_mb{};
    double min_tokens_per_second{};
    double max_first_token_latency_ms{};
    double max_response_latency_ms{};
    std::uint8_t thermal_level{};
};

BudgetProfile low_power_laptop() noexcept;
BudgetProfile balanced() noexcept;
BudgetProfile performance() noexcept;
BudgetProfile profile(ProfileId id) noexcept;
EffectiveBudget effective_budget(const BudgetProfile& profile,
                                 double temperature_c) noexcept;

enum class ViolationCode : std::uint8_t {
    CpuCap,
    RamCap,
    TokensPerSecondFloor,
    FirstTokenLatency,
    ResponseLatency,
    ThermalDerating,
    InvalidMeasurement,
    ClockRegression
};

const char* to_string(ViolationCode code) noexcept;

enum class DegradationLevel : std::uint8_t {
    Normal,
    TrimContext,
    ReduceConcurrency,
    StreamOnly,
    PauseAI
};

const char* to_string(DegradationLevel level) noexcept;
const char* degradation_guidance(DegradationLevel level) noexcept;

class VirtualClock {
public:
    explicit VirtualClock(std::uint64_t start_ms = 0) noexcept;

    std::uint64_t now_ms() const noexcept;
    void set_ms(std::uint64_t value) noexcept;
    void advance_ms(std::uint64_t delta) noexcept;

private:
    std::uint64_t now_ms_{};
};

struct Measurement {
    double cpu_percent{};
    double ram_mb{};
    double tokens_per_second{};
    double first_token_latency_ms{};
    double response_latency_ms{};
    double temperature_c{};
};

struct BudgetViolation {
    ViolationCode code{ViolationCode::InvalidMeasurement};
    std::uint64_t timestamp_ms{};
    double observed{};
    double limit{};
};

struct BudgetReport {
    ProfileId profile_id{ProfileId::Balanced};
    std::string profile_name;
    std::uint64_t sample_count{};
    EffectiveBudget effective{};
    DegradationLevel degradation{DegradationLevel::Normal};
    bool within_budget{true};
    std::vector<BudgetViolation> violations;
};

using JobId = std::uint64_t;

enum class ThreadRole : std::uint8_t {
    AiDispatcher,
    DmxFrame,
    Other
};

enum class AdmissionResult : std::uint8_t {
    Accepted,
    RejectedRealtimeThread,
    RejectedDisabled,
    QueueFull
};

struct AdmissionStats {
    std::uint64_t accepted{};
    std::uint64_t shed{};
    std::uint64_t rejected_disabled{};
    std::size_t queued{};
};

// Single-producer/single-consumer bounded queue. The DMX frame caller is
// rejected before any atomics or queue state are touched.
class AdmissionController {
public:
    static constexpr std::size_t kQueueCapacity = 64;

    AdmissionController() noexcept = default;
    AdmissionController(const AdmissionController&) = delete;
    AdmissionController& operator=(const AdmissionController&) = delete;

    AdmissionResult try_submit(JobId job, ThreadRole caller) noexcept;
    bool try_take(JobId& job) noexcept;

    void set_accepting(bool accepting) noexcept;
    bool can_run_ai() const noexcept;
    AdmissionStats stats() const noexcept;

private:
    struct QueuedJob {
        JobId id{};
        std::uint64_t generation{};
    };

    std::array<QueuedJob, kQueueCapacity> queue_{};
    std::atomic<std::uint64_t> write_index_{0};
    std::atomic<std::uint64_t> read_index_{0};
    std::atomic<std::uint64_t> generation_{0};
    std::atomic<std::uint64_t> accepted_{0};
    std::atomic<std::uint64_t> shed_{0};
    std::atomic<std::uint64_t> rejected_disabled_{0};
    std::atomic<bool> accepting_{true};
};

class RuntimeMonitor {
public:
    RuntimeMonitor(BudgetProfile profile, const VirtualClock& clock);

    void bind_admission(AdmissionController& admission) noexcept;
    void record(const Measurement& measurement);

    DegradationLevel degradation() const noexcept;
    EffectiveBudget current_budget() const noexcept;
    BudgetReport report() const;

private:
    BudgetProfile profile_;
    const VirtualClock& clock_;
    EffectiveBudget effective_;
    AdmissionController* admission_{};
    std::vector<BudgetViolation> violations_;
    std::uint64_t sample_count_{};
    std::uint64_t bad_streak_{};
    std::uint64_t clean_streak_{};
    std::uint64_t last_sample_ms_{};
    bool has_sample_time_{};
    DegradationLevel degradation_{DegradationLevel::Normal};

    void append_violation(ViolationCode code, std::uint64_t timestamp_ms,
                          double observed, double limit);
    void raise_degradation(DegradationLevel target) noexcept;
    void update_admission() noexcept;
};

} // namespace lumen::perfbudget
