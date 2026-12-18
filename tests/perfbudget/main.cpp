#include "lumen/perfbudget/perfbudget.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>

namespace {

int checks = 0;
int failures = 0;

#define CHECK(condition)                                                       \
    do {                                                                       \
        ++checks;                                                              \
        if (!(condition)) {                                                    \
            ++failures;                                                        \
            std::cerr << "CHECK FAIL " << __FILE__ << ':' << __LINE__          \
                      << ": " << #condition << '\n';                           \
        }                                                                      \
    } while (false)

using namespace lumen::perfbudget;

void test_profiles_and_thermal_derating() {
    const auto low_power = profile(ProfileId::LowPowerLaptop);
    const auto balanced_profile = profile(ProfileId::Balanced);
    const auto fast = profile(ProfileId::Performance);

    CHECK(low_power.id == ProfileId::LowPowerLaptop);
    CHECK(balanced_profile.id == ProfileId::Balanced);
    CHECK(fast.id == ProfileId::Performance);
    CHECK(low_power.max_cpu_percent < balanced_profile.max_cpu_percent);
    CHECK(balanced_profile.max_cpu_percent < fast.max_cpu_percent);

    const auto baseline = effective_budget(low_power, 25.0);
    const auto warm = effective_budget(low_power, 75.0);
    CHECK(baseline.thermal_level == 0U);
    CHECK(warm.thermal_level == 2U);
    CHECK(warm.max_cpu_percent < baseline.max_cpu_percent);
    CHECK(warm.min_tokens_per_second < baseline.min_tokens_per_second);
    CHECK(warm.max_response_latency_ms > baseline.max_response_latency_ms);
}

void test_admission_queue() {
    AdmissionController admission;
    JobId job = 0;

    CHECK(admission.try_submit(7, ThreadRole::DmxFrame) ==
          AdmissionResult::RejectedRealtimeThread);
    CHECK(admission.try_submit(8, ThreadRole::AiDispatcher) ==
          AdmissionResult::Accepted);

    for (JobId id = 1; id < AdmissionController::kQueueCapacity; ++id) {
        CHECK(admission.try_submit(id, ThreadRole::AiDispatcher) ==
              AdmissionResult::Accepted);
    }

    CHECK(admission.try_submit(100, ThreadRole::AiDispatcher) ==
          AdmissionResult::QueueFull);
    CHECK(admission.stats().queued == AdmissionController::kQueueCapacity);
    CHECK(admission.stats().shed == 1U);
    CHECK(admission.try_take(job));
    CHECK(job == 8U);

    admission.set_accepting(false);
    CHECK(!admission.can_run_ai());
    CHECK(admission.try_submit(101, ThreadRole::AiDispatcher) ==
          AdmissionResult::RejectedDisabled);
    CHECK(!admission.try_take(job));

    admission.set_accepting(true);
    CHECK(admission.can_run_ai());
    CHECK(admission.try_submit(102, ThreadRole::AiDispatcher) ==
          AdmissionResult::Accepted);
    CHECK(admission.try_take(job));
    CHECK(job == 102U);
}

void test_monitor_degradation_and_recovery() {
    VirtualClock clock;
    AdmissionController admission;
    RuntimeMonitor monitor(balanced(), clock);
    monitor.bind_admission(admission);

    const Measurement good{20.0, 512.0, 25.0, 500.0, 1000.0, 25.0};
    const Measurement slow{20.0, 512.0, 0.0, 500.0, 1000.0, 25.0};

    clock.advance_ms(10);
    monitor.record(slow);
    CHECK(monitor.degradation() == DegradationLevel::TrimContext);
    CHECK(admission.can_run_ai());

    clock.advance_ms(10);
    monitor.record(slow);
    clock.advance_ms(10);
    monitor.record(slow);
    CHECK(monitor.degradation() == DegradationLevel::ReduceConcurrency);

    clock.advance_ms(10);
    monitor.record(slow);
    clock.advance_ms(10);
    monitor.record(slow);
    CHECK(monitor.degradation() == DegradationLevel::StreamOnly);

    auto invalid = good;
    invalid.cpu_percent = std::numeric_limits<double>::quiet_NaN();
    clock.advance_ms(10);
    monitor.record(invalid);
    CHECK(monitor.degradation() == DegradationLevel::PauseAI);
    CHECK(!admission.can_run_ai());
    CHECK(admission.try_submit(1, ThreadRole::AiDispatcher) ==
          AdmissionResult::RejectedDisabled);

    clock.advance_ms(10);
    monitor.record(good);
    clock.advance_ms(10);
    monitor.record(good);
    clock.advance_ms(10);
    monitor.record(good);
    CHECK(monitor.degradation() == DegradationLevel::StreamOnly);
    CHECK(admission.can_run_ai());

    const auto result = monitor.report();
    CHECK(result.profile_name == "balanced");
    CHECK(result.sample_count == 9U);
    CHECK(!result.within_budget);
    CHECK(!result.violations.empty());
    CHECK(result.effective.thermal_level == 0U);
}

void test_virtual_clock_and_report_details() {
    VirtualClock clock(100U);
    RuntimeMonitor monitor(low_power_laptop(), clock);

    clock.advance_ms(25U);
    monitor.record({20.0, 500.0, 7.0, 3000.0, 15000.0, 25.0});
    const auto report = monitor.report();

    CHECK(report.sample_count == 1U);
    CHECK(report.violations.size() == 3U);
    CHECK(report.violations[0].timestamp_ms == 125U);
    CHECK(report.violations[0].code ==
          ViolationCode::TokensPerSecondFloor);
    CHECK(!report.within_budget);

    clock.set_ms(1U);
    monitor.record({20.0, 500.0, 10.0, 1000.0, 2000.0, 25.0});
    const auto regressed = monitor.report();
    CHECK(regressed.violations.back().code == ViolationCode::ClockRegression);
    CHECK(regressed.degradation == DegradationLevel::PauseAI);
}

} // namespace

int main() {
    test_profiles_and_thermal_derating();
    test_admission_queue();
    test_monitor_degradation_and_recovery();
    test_virtual_clock_and_report_details();

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << '/' << checks << '\n';
        return 0;
    }

    std::cout << "CHECK FAIL " << (checks - failures) << '/' << checks << '\n';
    return 1;
}
