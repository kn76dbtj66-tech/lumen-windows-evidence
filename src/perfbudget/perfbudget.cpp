#include "lumen/perfbudget/perfbudget.hpp"

#include <cmath>
#include <limits>

namespace lumen::perfbudget {

BudgetProfile low_power_laptop() noexcept {
    return {
        ProfileId::LowPowerLaptop,
        "low-power laptop",
        35.0,
        2048.0,
        8.0,
        2500.0,
        12000.0,
        {{{60.0, 0.90, 0.80, 1.15},
          {70.0, 0.78, 0.65, 1.35},
          {80.0, 0.60, 0.45, 1.60}}}
    };
}

BudgetProfile balanced() noexcept {
    return {
        ProfileId::Balanced,
        "balanced",
        65.0,
        4096.0,
        20.0,
        1200.0,
        8000.0,
        {{{70.0, 0.88, 0.82, 1.15},
          {80.0, 0.75, 0.62, 1.35},
          {90.0, 0.55, 0.40, 1.60}}}
    };
}

BudgetProfile performance() noexcept {
    return {
        ProfileId::Performance,
        "performance",
        90.0,
        8192.0,
        45.0,
        500.0,
        4000.0,
        {{{75.0, 0.90, 0.85, 1.12},
          {85.0, 0.76, 0.65, 1.35},
          {95.0, 0.55, 0.40, 1.65}}}
    };
}

BudgetProfile profile(ProfileId id) noexcept {
    switch (id) {
    case ProfileId::LowPowerLaptop:
        return low_power_laptop();
    case ProfileId::Balanced:
        return balanced();
    case ProfileId::Performance:
        return performance();
    }
    return balanced();
}

EffectiveBudget effective_budget(const BudgetProfile& selected,
                                 double temperature_c) noexcept {
    EffectiveBudget result{
        selected.max_cpu_percent,
        selected.max_ram_mb,
        selected.min_tokens_per_second,
        selected.max_first_token_latency_ms,
        selected.max_response_latency_ms,
        0
    };

    const ThermalStep* active_step = nullptr;
    for (std::size_t index = 0; index < selected.thermal_steps.size(); ++index) {
        const auto& step = selected.thermal_steps[index];
        if (temperature_c >= step.threshold_c) {
            result.thermal_level = static_cast<std::uint8_t>(index + 1U);
            active_step = &step;
        }
    }

    if (active_step != nullptr) {
        result.max_cpu_percent *= active_step->cpu_cap_multiplier;
        result.min_tokens_per_second *=
            active_step->throughput_floor_multiplier;
        result.max_first_token_latency_ms *=
            active_step->latency_ceiling_multiplier;
        result.max_response_latency_ms *=
            active_step->latency_ceiling_multiplier;
    }

    return result;
}

const char* to_string(ViolationCode code) noexcept {
    switch (code) {
    case ViolationCode::CpuCap:
        return "cpu-cap";
    case ViolationCode::RamCap:
        return "ram-cap";
    case ViolationCode::TokensPerSecondFloor:
        return "tokens-per-second-floor";
    case ViolationCode::FirstTokenLatency:
        return "first-token-latency";
    case ViolationCode::ResponseLatency:
        return "response-latency";
    case ViolationCode::ThermalDerating:
        return "thermal-derating";
    case ViolationCode::InvalidMeasurement:
        return "invalid-measurement";
    case ViolationCode::ClockRegression:
        return "clock-regression";
    }
    return "unknown";
}

const char* to_string(DegradationLevel level) noexcept {
    switch (level) {
    case DegradationLevel::Normal:
        return "normal";
    case DegradationLevel::TrimContext:
        return "trim-context";
    case DegradationLevel::ReduceConcurrency:
        return "reduce-concurrency";
    case DegradationLevel::StreamOnly:
        return "stream-only";
    case DegradationLevel::PauseAI:
        return "pause-ai";
    }
    return "unknown";
}

const char* degradation_guidance(DegradationLevel level) noexcept {
    switch (level) {
    case DegradationLevel::Normal:
        return "Use the selected profile at full quality.";
    case DegradationLevel::TrimContext:
        return "Shorten AI context and remove optional prompt work.";
    case DegradationLevel::ReduceConcurrency:
        return "Run fewer AI requests at the same time.";
    case DegradationLevel::StreamOnly:
        return "Use streaming responses and defer nonessential AI work.";
    case DegradationLevel::PauseAI:
        return "Pause new AI work until the budget recovers.";
    }
    return "Pause new AI work until the budget recovers.";
}

VirtualClock::VirtualClock(std::uint64_t start_ms) noexcept
    : now_ms_(start_ms) {}

std::uint64_t VirtualClock::now_ms() const noexcept {
    return now_ms_;
}

void VirtualClock::set_ms(std::uint64_t value) noexcept {
    now_ms_ = value;
}

void VirtualClock::advance_ms(std::uint64_t delta) noexcept {
    const auto maximum = std::numeric_limits<std::uint64_t>::max();
    if (delta > maximum - now_ms_) {
        now_ms_ = maximum;
        return;
    }
    now_ms_ += delta;
}

AdmissionResult AdmissionController::try_submit(JobId job,
                                                ThreadRole caller) noexcept {
    if (caller == ThreadRole::DmxFrame) {
        return AdmissionResult::RejectedRealtimeThread;
    }

    if (!accepting_.load(std::memory_order_acquire)) {
        rejected_disabled_.fetch_add(1, std::memory_order_relaxed);
        return AdmissionResult::RejectedDisabled;
    }

    const auto generation = generation_.load(std::memory_order_acquire);
    if (!accepting_.load(std::memory_order_acquire) ||
        generation != generation_.load(std::memory_order_acquire)) {
        rejected_disabled_.fetch_add(1, std::memory_order_relaxed);
        return AdmissionResult::RejectedDisabled;
    }

    const auto write = write_index_.load(std::memory_order_relaxed);
    const auto read = read_index_.load(std::memory_order_acquire);
    if (write - read >= kQueueCapacity) {
        shed_.fetch_add(1, std::memory_order_relaxed);
        return AdmissionResult::QueueFull;
    }

    queue_[static_cast<std::size_t>(write % kQueueCapacity)] =
        QueuedJob{job, generation};
    write_index_.store(write + 1U, std::memory_order_release);
    accepted_.fetch_add(1, std::memory_order_relaxed);
    return AdmissionResult::Accepted;
}

bool AdmissionController::try_take(JobId& job) noexcept {
    auto read = read_index_.load(std::memory_order_relaxed);

    for (std::size_t attempts = 0; attempts < kQueueCapacity; ++attempts) {
        const auto write = write_index_.load(std::memory_order_acquire);
        if (read == write) {
            return false;
        }

        const auto entry =
            queue_[static_cast<std::size_t>(read % kQueueCapacity)];
        ++read;
        read_index_.store(read, std::memory_order_release);

        const bool enabled = accepting_.load(std::memory_order_acquire);
        const auto current_generation =
            generation_.load(std::memory_order_acquire);
        if (enabled && entry.generation == current_generation) {
            job = entry.id;
            return true;
        }

        shed_.fetch_add(1, std::memory_order_relaxed);
    }

    return false;
}

void AdmissionController::set_accepting(bool accepting) noexcept {
    if (!accepting) {
        if (accepting_.exchange(false, std::memory_order_acq_rel)) {
            generation_.fetch_add(1, std::memory_order_acq_rel);
        }
        return;
    }
    accepting_.store(true, std::memory_order_release);
}

bool AdmissionController::can_run_ai() const noexcept {
    return accepting_.load(std::memory_order_acquire);
}

AdmissionStats AdmissionController::stats() const noexcept {
    const auto written = write_index_.load(std::memory_order_acquire);
    const auto read = read_index_.load(std::memory_order_acquire);
    const auto depth = written >= read ? written - read : 0U;

    return {
        accepted_.load(std::memory_order_relaxed),
        shed_.load(std::memory_order_relaxed),
        rejected_disabled_.load(std::memory_order_relaxed),
        static_cast<std::size_t>(
            depth > kQueueCapacity ? kQueueCapacity : depth)
    };
}

RuntimeMonitor::RuntimeMonitor(BudgetProfile selected,
                               const VirtualClock& clock)
    : profile_(selected),
      clock_(clock),
      effective_(effective_budget(profile_, 25.0)) {}

void RuntimeMonitor::bind_admission(
    AdmissionController& admission) noexcept {
    admission_ = &admission;
    update_admission();
}

void RuntimeMonitor::record(const Measurement& measurement) {
    ++sample_count_;
    const auto now = clock_.now_ms();

    if (has_sample_time_ && now < last_sample_ms_) {
        append_violation(ViolationCode::ClockRegression, now,
                         static_cast<double>(now),
                         static_cast<double>(last_sample_ms_));
        ++bad_streak_;
        clean_streak_ = 0;
        raise_degradation(DegradationLevel::PauseAI);
        update_admission();
        return;
    }

    const bool valid =
        std::isfinite(measurement.cpu_percent) &&
        std::isfinite(measurement.ram_mb) &&
        std::isfinite(measurement.tokens_per_second) &&
        std::isfinite(measurement.first_token_latency_ms) &&
        std::isfinite(measurement.response_latency_ms) &&
        std::isfinite(measurement.temperature_c) &&
        measurement.cpu_percent >= 0.0 &&
        measurement.ram_mb >= 0.0 &&
        measurement.tokens_per_second >= 0.0 &&
        measurement.first_token_latency_ms >= 0.0 &&
        measurement.response_latency_ms >= 0.0;

    if (!valid) {
        append_violation(ViolationCode::InvalidMeasurement, now, 0.0, 0.0);
        ++bad_streak_;
        clean_streak_ = 0;
        raise_degradation(DegradationLevel::PauseAI);
        update_admission();
        return;
    }

    has_sample_time_ = true;
    last_sample_ms_ = now;
    effective_ = effective_budget(profile_, measurement.temperature_c);

    std::size_t sample_violations = 0;
    const auto add = [this, now, &sample_violations](
                         ViolationCode code, double observed, double limit) {
        append_violation(code, now, observed, limit);
        ++sample_violations;
    };

    if (measurement.cpu_percent > effective_.max_cpu_percent) {
        add(ViolationCode::CpuCap, measurement.cpu_percent,
            effective_.max_cpu_percent);
    }
    if (measurement.ram_mb > effective_.max_ram_mb) {
        add(ViolationCode::RamCap, measurement.ram_mb,
            effective_.max_ram_mb);
    }
    if (measurement.tokens_per_second <
        effective_.min_tokens_per_second) {
        add(ViolationCode::TokensPerSecondFloor,
            measurement.tokens_per_second,
            effective_.min_tokens_per_second);
    }
    if (measurement.first_token_latency_ms >
        effective_.max_first_token_latency_ms) {
        add(ViolationCode::FirstTokenLatency,
            measurement.first_token_latency_ms,
            effective_.max_first_token_latency_ms);
    }
    if (measurement.response_latency_ms >
        effective_.max_response_latency_ms) {
        add(ViolationCode::ResponseLatency,
            measurement.response_latency_ms,
            effective_.max_response_latency_ms);
    }
    if (effective_.thermal_level > 0U) {
        const auto step_index =
            static_cast<std::size_t>(effective_.thermal_level - 1U);
        add(ViolationCode::ThermalDerating, measurement.temperature_c,
            profile_.thermal_steps[step_index].threshold_c);
    }

    if (sample_violations == 0U) {
        bad_streak_ = 0;
        ++clean_streak_;
        if (clean_streak_ >= 3U) {
            const auto current = static_cast<unsigned>(degradation_);
            if (current > static_cast<unsigned>(DegradationLevel::Normal)) {
                degradation_ = static_cast<DegradationLevel>(current - 1U);
            }
            clean_streak_ = 0;
        }
        update_admission();
        return;
    }

    ++bad_streak_;
    clean_streak_ = 0;

    auto target = DegradationLevel::TrimContext;
    if (effective_.thermal_level >= 2U || sample_violations >= 2U ||
        bad_streak_ >= 3U) {
        target = DegradationLevel::ReduceConcurrency;
    }
    if (effective_.thermal_level >= 3U || bad_streak_ >= 5U) {
        target = DegradationLevel::StreamOnly;
    }

    const auto& hottest_step = profile_.thermal_steps.back();
    const bool thermal_emergency =
        measurement.temperature_c >= hottest_step.threshold_c + 5.0;
    const bool resource_emergency =
        measurement.cpu_percent > effective_.max_cpu_percent * 1.75 ||
        measurement.ram_mb > effective_.max_ram_mb * 1.5;
    const bool latency_emergency =
        measurement.first_token_latency_ms >
            effective_.max_first_token_latency_ms * 2.0 ||
        measurement.response_latency_ms >
            effective_.max_response_latency_ms * 2.0;

    if (thermal_emergency || resource_emergency) {
        target = DegradationLevel::PauseAI;
    } else if (latency_emergency &&
               static_cast<unsigned>(target) <
                   static_cast<unsigned>(DegradationLevel::StreamOnly)) {
        target = DegradationLevel::StreamOnly;
    }

    raise_degradation(target);
    update_admission();
}

DegradationLevel RuntimeMonitor::degradation() const noexcept {
    return degradation_;
}

EffectiveBudget RuntimeMonitor::current_budget() const noexcept {
    return effective_;
}

BudgetReport RuntimeMonitor::report() const {
    BudgetReport result;
    result.profile_id = profile_.id;
    result.profile_name = std::string(profile_.name);
    result.sample_count = sample_count_;
    result.effective = effective_;
    result.degradation = degradation_;
    result.within_budget = violations_.empty();
    result.violations = violations_;
    return result;
}

void RuntimeMonitor::append_violation(ViolationCode code,
                                      std::uint64_t timestamp_ms,
                                      double observed, double limit) {
    violations_.push_back({code, timestamp_ms, observed, limit});
}

void RuntimeMonitor::raise_degradation(DegradationLevel target) noexcept {
    if (static_cast<unsigned>(target) >
        static_cast<unsigned>(degradation_)) {
        degradation_ = target;
    }
}

void RuntimeMonitor::update_admission() noexcept {
    if (admission_ != nullptr) {
        admission_->set_accepting(degradation_ != DegradationLevel::PauseAI);
    }
}

} // namespace lumen::perfbudget
