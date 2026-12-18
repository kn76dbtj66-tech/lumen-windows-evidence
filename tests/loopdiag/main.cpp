#include "lumen/loopdiag/loopdiag.hpp"

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

using lumen::loopdiag::CableModel;
using lumen::loopdiag::DiagnosticConfig;
using lumen::loopdiag::ElectricalFault;
using lumen::loopdiag::FaultKind;
using lumen::loopdiag::Frame;
using lumen::loopdiag::LoopbackDiagnostics;
using lumen::loopdiag::VirtualClock;

int main() {
    int checks = 0;
    int passed = 0;

    const auto CHECK = [&checks, &passed](bool condition, const char* label) {
        ++checks;
        if (condition) {
            ++passed;
        } else {
            std::cerr << "CHECK FAIL " << label << '\n';
        }
    };

    VirtualClock clock(100);
    clock.advance(25);
    CHECK(clock.now_us() == 125, "virtual clock advances deterministically");

    DiagnosticConfig clean_config;
    clean_config.expected_frame_period_us = 1000;
    clean_config.max_timing_jitter_us = 0;
    CableModel clean_cable;
    clean_cable.length_m = 100.0;

    VirtualClock clean_clock;
    LoopbackDiagnostics clean(clean_clock, clean_cable, clean_config);
    Frame input;
    input.sequence = 1;
    input.channels = {0U, 64U, 255U};
    const Frame first = clean.send_frame(input);
    clean_clock.advance(1000);
    input.sequence = 2;
    const Frame second = clean.send_frame(input);
    const auto clean_report = clean.report();

    CHECK(first.channels == input.channels, "clean cable preserves channel data");
    CHECK(first.timestamp_us == 1, "cable length adds deterministic delay");
    CHECK(second.timestamp_us == 1001, "virtual clock sets receive timestamp");
    CHECK(clean_report.passed, "clean loopback passes thresholds");
    CHECK(clean_report.timing.max_abs_jitter_us == 0, "nominal timing has no jitter");

    DiagnosticConfig noisy_config;
    noisy_config.max_channel_error_rate = 1.0;
    noisy_config.max_total_error_rate = 1.0;
    noisy_config.fail_on_classified_fault = false;
    CableModel noisy_cable;
    noisy_cable.noise_rate = 1.0;
    VirtualClock noisy_clock;
    LoopbackDiagnostics noisy(noisy_clock, noisy_cable, noisy_config);
    Frame noisy_input;
    noisy_input.sequence = 55;
    noisy_input.channels = {10U, 20U, 30U};
    const Frame noisy_receive = noisy.send_frame(noisy_input);
    const auto noisy_report = noisy.report();

    CHECK(noisy_receive.channels != noisy_input.channels,
          "noise deterministically corrupts data");
    CHECK(noisy_report.total_channel_errors > 0, "channel errors are counted");
    CHECK(noisy_report.channels.size() == 3U, "per-channel statistics are reported");
    CHECK(noisy_report.detected_faults.size() == 1U &&
              noisy_report.detected_faults[0] == FaultKind::noise,
          "noise fault is classified");
    CHECK(noisy_report.passed, "configured noise thresholds pass");

    CableModel reflected_cable;
    reflected_cable.terminated = false;
    reflected_cable.reflection_rate = 1.0;
    VirtualClock reflected_clock;
    LoopbackDiagnostics reflected(reflected_clock, reflected_cable);
    Frame reflected_input;
    reflected_input.sequence = 3;
    reflected_input.channels = {1U, 2U};
    reflected.send_frame(reflected_input);
    const auto reflected_report = reflected.report();

    CHECK(reflected_report.detected_faults.size() == 1U &&
              reflected_report.detected_faults[0] ==
                  FaultKind::termination_missing,
          "missing termination and reflection are classified");
    CHECK(!reflected_report.passed, "classified fault fails by default");

    for (ElectricalFault fault :
         {ElectricalFault::open, ElectricalFault::short_circuit}) {
        CableModel fault_cable;
        fault_cable.electrical_fault = fault;
        VirtualClock fault_clock;
        LoopbackDiagnostics diagnostic(fault_clock, fault_cable);
        Frame fault_input;
        fault_input.sequence = 7;
        fault_input.channels = {12U, 240U};
        const Frame fault_receive = diagnostic.send_frame(fault_input);
        const auto fault_report = diagnostic.report();

        const FaultKind expected_kind =
            fault == ElectricalFault::open ? FaultKind::open
                                          : FaultKind::short_circuit;
        CHECK(fault_report.detected_faults.size() == 1U &&
                  fault_report.detected_faults[0] == expected_kind,
              "open or short fault is classified");
        CHECK(fault_receive.channels != fault_input.channels,
              "open or short fault changes received frame");
    }

    DiagnosticConfig jitter_config;
    jitter_config.expected_frame_period_us = 1000;
    jitter_config.max_timing_jitter_us = 100;
    VirtualClock jitter_clock;
    LoopbackDiagnostics jitter(jitter_clock, CableModel{}, jitter_config);
    Frame timed_frame;
    timed_frame.sequence = 1;
    timed_frame.channels = {42U};
    jitter.send_frame(timed_frame);
    jitter_clock.advance(1200);
    timed_frame.sequence = 2;
    jitter.send_frame(timed_frame);
    const auto jitter_report = jitter.report();

    CHECK(jitter_report.timing.max_abs_jitter_us == 200,
          "frame timing jitter is measured");
    CHECK(!jitter_report.passed, "jitter threshold failure is reported");
    CHECK(jitter_report.text.find("result: FAIL") != std::string::npos,
          "diagnostic report includes pass or fail result");

    std::cout << "CHECK " << (passed == checks ? "PASS " : "FAIL ")
              << passed << '/' << checks << '\n';
    return passed == checks ? 0 : 1;
}
