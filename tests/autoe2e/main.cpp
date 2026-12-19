#include "lumen/autoe2e/autoe2e.hpp"

#include <iostream>

using namespace lumen::autoe2e;

namespace {

int checkCount = 0;
int failureCount = 0;

#define CHECK(expression)                                                      \
    do {                                                                       \
        ++checkCount;                                                          \
        if (!(expression)) {                                                   \
            ++failureCount;                                                   \
            std::cerr << "CHECK FAIL line " << __LINE__ << ": "               \
                      << #expression << '\n';                                  \
        }                                                                      \
    } while (false)

void testConfigCodec() {
    PipelineConfig config{};
    config.enabled = false;
    config.safety.maxIntensity = 0.65;
    config.safety.maxStrobeHz = 2.4;
    config.safety.allowStrobe = false;
    config.latency = {11, 22, 33, 44, 55};

    const std::string encoded = encodeConfig(config);
    const auto decoded = decodeConfig(encoded);
    CHECK(!encoded.empty());
    CHECK(decoded.has_value());
    if (decoded.has_value()) {
        CHECK(decoded->enabled == config.enabled);
        CHECK(decoded->safety.maxIntensity == config.safety.maxIntensity);
        CHECK(decoded->safety.maxStrobeHz == config.safety.maxStrobeHz);
        CHECK(decoded->safety.allowStrobe == config.safety.allowStrobe);
        CHECK(decoded->latency.featuresUs == 11);
        CHECK(decoded->latency.sectionEnergyUs == 22);
        CHECK(decoded->latency.intentUs == 33);
        CHECK(decoded->latency.safetyUs == 44);
        CHECK(decoded->latency.virtualFrameUs == 55);
    }
    CHECK(!decodeConfig("version=1\nversion=1\n").has_value());
}

void testAutomaticPipeline() {
    PipelineConfig config{};
    config.safety.maxIntensity = 0.60;
    config.safety.maxStrobeHz = 2.5;
    config.latency = {10, 20, 30, 40, 50};
    Engine engine(config);

    const PipelineResult result = engine.process({0.90, 0.80, true});
    CHECK(engine.configAccepted());
    CHECK(result.status == ProcessStatus::Applied);
    CHECK(result.section == Section::Drop);
    CHECK(result.energy > 0.78);
    CHECK(result.requestedIntent.strobeHz > kAbsoluteStrobeLimitHz);
    CHECK(result.safeIntent.intensity <= 0.60);
    CHECK(result.safeIntent.strobeHz <= 2.5);
    CHECK(result.safetyClamped);
    CHECK(result.frame.channels.size() == kVirtualChannelCount);
    CHECK(result.frame.channels[0] > 0);
    CHECK(result.frame.channels.size() == 512); // coordinator fix: uint8<=255 tautology
    CHECK(result.latency.featuresUs == 10);
    CHECK(result.latency.sectionEnergyUs == 20);
    CHECK(result.latency.intentUs == 30);
    CHECK(result.latency.safetyUs == 40);
    CHECK(result.latency.virtualFrameUs == 50);
    CHECK(result.latency.totalUs == 150);
    CHECK(engine.decisionLog().size() == 1);
    CHECK(engine.decisionLog()[0].safetyClamped);
}

void testTightenOnlyEnvelope() {
    Engine engine{};
    CHECK(engine.tightenSafety(0.30, 1.20, false));
    CHECK(engine.tightenSafety(0.90, 3.0, true));
    CHECK(engine.config().safety.maxIntensity == 0.30);
    CHECK(engine.config().safety.maxStrobeHz == 1.20);
    CHECK(!engine.config().safety.allowStrobe);

    const PipelineResult result = engine.process({0.95, 0.95, true});
    CHECK(result.safeIntent.intensity <= 0.30);
    CHECK(result.safeIntent.strobeHz == 0.0);
}

void testManualTakeover() {
    Engine engine{};
    VirtualDmxFrame manual{};
    manual.channels[9] = 99;
    engine.setManualFrame(manual);
    engine.setManualTakeover(true);

    const PipelineResult held = engine.process({0.9, 0.9, true});
    CHECK(engine.manualTakeover());
    CHECK(held.status == ProcessStatus::ManualTakeover);
    CHECK(held.frame.channels[9] == 99);
    CHECK(held.latency.totalUs == 0);
    CHECK(engine.decisionLog().size() == 1);

    engine.setManualTakeover(false);
    const PipelineResult automatic = engine.process({0.9, 0.9, true});
    CHECK(!engine.manualTakeover());
    CHECK(automatic.status == ProcessStatus::Applied);
    CHECK(automatic.sequence == 2);
    CHECK(engine.decisionLog().size() == 2);
}

void testFailClosedCases() {
    Engine engine{};
    const PipelineResult invalid = engine.process({1.1, 0.2, false});
    CHECK(invalid.status == ProcessStatus::InvalidFeatures);
    CHECK(invalid.latency.featuresUs == engine.config().latency.featuresUs);
    CHECK(invalid.frame.channels[0] == 0);
    CHECK(engine.decisionLog().size() == 1);

    PipelineConfig disabledConfig{};
    disabledConfig.enabled = false;
    Engine disabled(disabledConfig);
    const PipelineResult result = disabled.process({0.7, 0.6, true});
    CHECK(result.status == ProcessStatus::Disabled);
    CHECK(result.frame.channels[0] == 0);

    PipelineConfig unsafeConfig{};
    unsafeConfig.safety.maxStrobeHz = 4.0;
    Engine fallback(unsafeConfig);
    CHECK(!fallback.configAccepted());
    CHECK(fallback.config().safety.maxStrobeHz == kAbsoluteStrobeLimitHz);
}

} // namespace

int main() {
    testConfigCodec();
    testAutomaticPipeline();
    testTightenOnlyEnvelope();
    testManualTakeover();
    testFailClosedCases();

    if (failureCount == 0) {
        std::cout << "CHECK PASS " << checkCount << '/' << checkCount << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << (checkCount - failureCount) << '/'
              << checkCount << '\n';
    return 1;
}
