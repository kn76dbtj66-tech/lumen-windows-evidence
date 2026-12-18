#include "lumen/runharvest/runharvest_c.h"
#include "lumen/runharvest/runharvest.hpp"
extern "C" int lumen_runharvest_demo(double* out, int capacity) {
    if (!out || capacity < 7) return 0;
    using namespace lumen::runharvest;
    Store store;
    store.expected_red_suites.insert("audio2");
    auto suite = [](const char* id, bool passed) {
        SuiteResult s; s.suite_id = id; s.passed = passed;
        s.checks_total = 10; s.checks_passed = passed ? 10 : 7;
        s.duration_ms = 120; s.failure_kind = passed ? FailureKind::none : FailureKind::test;
        return s;
    };
    Run r1; r1.id = "win-1"; r1.platform = Platform::windows; r1.compiler = Compiler::msvc;
    r1.commit = "abc123"; r1.started_at = "2026-12-18T10:00:00"; r1.finished_at = "2026-12-18T11:00:00";
    r1.status = RunStatus::failed; r1.suites = {suite("core", true), suite("audio2", false), suite("flaky", false)};
    Run r2; r2.id = "win-2"; r2.platform = Platform::windows; r2.compiler = Compiler::msvc;
    r2.commit = "def456"; r2.started_at = "2026-12-18T12:00:00"; r2.finished_at = "2026-12-18T13:00:00";
    r2.status = RunStatus::passed; r2.suites = {suite("core", true), suite("audio2", true), suite("flaky", true)};
    store.upsert_run(r1);
    store.upsert_run(r2);
    const auto ev = evaluate(store);
    double expected = 0.0, regression = 0.0;
    for (const auto& red : ev.red_suites) {
        if (red.classification == RedClassification::expected_red) expected += 1.0;
        else regression += 1.0;
    }
    Store dec; std::string err;
    const bool codec = decode(encode(store), dec, &err) && encode(dec) == encode(store);
    out[0] = static_cast<double>(store.runs_by_id.size());
    out[1] = ev.first_green_windows_run_id ? 1.0 : 0.0;
    out[2] = expected;
    out[3] = regression;
    out[4] = static_cast<double>(ev.flaky_suite_ids.size());
    out[5] = static_cast<double>(ev.red_suites.size());
    out[6] = codec ? 1.0 : 0.0;
    return 7;
}
