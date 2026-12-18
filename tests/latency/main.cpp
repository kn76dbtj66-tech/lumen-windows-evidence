#include "lumen/latency/latency.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {

int checks = 0;
int passed = 0;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (expression) {                                                     \
            ++passed;                                                         \
        } else {                                                              \
            std::cerr << "CHECK FAIL: " << #expression << '\n';               \
        }                                                                     \
    } while (false)

bool near(double left, double right, double epsilon = 1e-9)
{
    return std::fabs(left - right) <= epsilon;
}

} // namespace

int main()
{
    using namespace lumen::latency;

    VirtualClock clock;
    const double start_ms = clock.now_ms();
    clock.advance(2.0);
    CHECK(near(clock.now_ms(), 2.0));

    Recorder recorder;
    recorder.record(Stage::preprocess, start_ms, clock.now_ms());
    recorder.record(Stage::preprocess, 1.0);
    recorder.record(Stage::preprocess, 1.0);
    recorder.record(Stage::infer, 10.0);
    recorder.record(Stage::infer, 20.0);
    recorder.record(Stage::infer, 30.0);
    recorder.record(Stage::postprocess, 2.0);
    recorder.record(Stage::postprocess, 3.0);
    recorder.record(Stage::postprocess, 4.0);

    CHECK(recorder.sample_count() == 9);
    const auto inference = recorder.stats(Stage::infer);
    CHECK(inference.has_data);
    CHECK(inference.count == 3);
    CHECK(near(inference.mean_ms, 20.0));
    CHECK(near(inference.p50_ms, 20.0));
    CHECK(near(inference.p95_ms, 30.0));
    CHECK(near(inference.p99_ms, 30.0));

    Budget budget;
    budget.stage_ms = {2.0, 30.0, 4.0};
    budget.total_ms = 36.0;
    const auto budget_report = compare_budget(recorder, budget);
    CHECK(budget_report.has_data);
    CHECK(budget_report.stages[1].within_budget);
    CHECK(near(budget_report.measured_total_ms, 36.0));
    CHECK(budget_report.within_budget);

    budget.total_ms = 35.0;
    CHECK(!compare_budget(recorder, budget).within_budget);

    const Baseline baseline = capture_baseline(recorder);
    Recorder slower;
    slower.record(Stage::preprocess, 2.0);
    slower.record(Stage::preprocess, 1.0);
    slower.record(Stage::preprocess, 1.0);
    slower.record(Stage::infer, 10.0);
    slower.record(Stage::infer, 22.0);
    slower.record(Stage::infer, 40.0);
    slower.record(Stage::postprocess, 2.0);
    slower.record(Stage::postprocess, 3.0);
    slower.record(Stage::postprocess, 4.0);

    const auto regressions = detect_regressions(slower, baseline, 10.0);
    CHECK(regressions[1].has_data);
    CHECK(regressions[1].regressed);
    CHECK(near(regressions[1].change_percent, 100.0 / 3.0));
    CHECK(!regressions[0].regressed);

    const auto suggestions = advise(slower);
    CHECK(suggestions.size() == 3);
    CHECK(suggestions[0].hint == Hint::quantization);
    CHECK(suggestions[1].hint == Hint::batch);
    CHECK(suggestions[2].hint == Hint::threads);
    CHECK(suggestions[0].supported_by_measurement);

    bool rejected_bad_latency = false;
    try {
        recorder.record(Stage::infer, -1.0);
    } catch (const std::invalid_argument&) {
        rejected_bad_latency = true;
    }
    CHECK(rejected_bad_latency);

    bool rejected_bad_clock_step = false;
    try {
        clock.advance(-1.0);
    } catch (const std::invalid_argument&) {
        rejected_bad_clock_step = true;
    }
    CHECK(rejected_bad_clock_step);

    Recorder empty;
    CHECK(advise(empty).empty());
    CHECK(!detect_regressions(empty, baseline)[0].has_data);

    if (passed == checks) {
        std::cout << "CHECK PASS " << passed << '/' << checks << '\n';
        return 0;
    }

    std::cout << "CHECK FAIL " << passed << '/' << checks << '\n';
    return 1;
}
