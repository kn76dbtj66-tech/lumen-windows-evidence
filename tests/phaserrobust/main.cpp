#include "lumen/phaserrobust/phaserrobust.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string>

namespace {

int check_count = 0;
int failure_count = 0;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++check_count;                                                        \
        if (!(expression)) {                                                  \
            ++failure_count;                                                  \
            std::cerr << "CHECK FAIL " << __FILE__ << ':' << __LINE__ << ' '  \
                      << #expression << '\n';                                 \
        }                                                                     \
    } while (false)

bool near(double left, double right, double tolerance = 1.0e-6) {
    return std::abs(left - right) <= tolerance;
}

bool is_default_profile(const lumen::phaserrobust::Profile& profile) {
    const lumen::phaserrobust::Profile defaults{};
    return profile.rate_hz == defaults.rate_hz &&
           profile.phase == defaults.phase &&
           profile.depth == defaults.depth &&
           profile.stages == defaults.stages &&
           profile.enabled == defaults.enabled;
}

std::uint32_t next_random(std::uint32_t& state) {
    state = state * 1664525U + 1013904223U;
    return state;
}

double spread(std::uint32_t value) {
    const double centered = static_cast<double>(value % 2'000'001U) - 1'000'000.0;
    return centered / 1000.0;
}

void test_sanitize_and_invariants() {
    using namespace lumen::phaserrobust;

    Profile damaged{};
    damaged.rate_hz = std::numeric_limits<double>::quiet_NaN();
    damaged.phase = std::numeric_limits<double>::infinity();
    damaged.depth = -std::numeric_limits<double>::infinity();
    damaged.stages = 99U;

    const SanitizeResult recovered = sanitize(damaged);
    CHECK(recovered.changed);
    CHECK(recovered.used_fallback);
    CHECK(valid_profile(recovered.value));
    CHECK(recovered.value.rate_hz == 0.5);
    CHECK(recovered.value.phase == 0.0);
    CHECK(recovered.value.depth == 0.5);
    CHECK(recovered.value.stages == 12U);

    Profile out_of_range{};
    out_of_range.rate_hz = std::numeric_limits<double>::max();
    out_of_range.phase = -0.25;
    out_of_range.depth = 2.0;
    out_of_range.stages = 0U;

    const SanitizeResult clamped = sanitize(out_of_range);
    CHECK(clamped.changed);
    CHECK(!clamped.used_fallback);
    CHECK(valid_profile(clamped.value));
    CHECK(clamped.value.rate_hz == 20.0);
    CHECK(near(clamped.value.phase, 0.75));
    CHECK(clamped.value.depth == 1.0);
    CHECK(clamped.value.stages == 2U);

    Engine engine;
    CHECK(engine.invariant());
    const Frame frame = engine.advance(0.25);
    CHECK(frame.accepted);
    CHECK(!frame.clamped);
    CHECK(near(frame.phase, 0.125));
    CHECK(engine.invariant());
}

void test_engine_guards() {
    using namespace lumen::phaserrobust;

    Engine engine;
    const double initial_phase = engine.advance(0.0).phase;

    const Frame nan_frame = engine.advance(std::numeric_limits<double>::quiet_NaN());
    const Frame inf_frame = engine.advance(std::numeric_limits<double>::infinity());
    const Frame negative_frame = engine.advance(-1.0);

    CHECK(!nan_frame.accepted);
    CHECK(!inf_frame.accepted);
    CHECK(!negative_frame.accepted);
    CHECK(nan_frame.phase == initial_phase);
    CHECK(inf_frame.phase == initial_phase);
    CHECK(negative_frame.phase == initial_phase);
    CHECK(engine.rejected_updates() == 3U);

    const Frame large_frame = engine.advance(std::numeric_limits<double>::max());
    CHECK(large_frame.accepted);
    CHECK(large_frame.clamped);
    CHECK(std::isfinite(large_frame.phase));
    CHECK(std::isfinite(large_frame.modulation));
    CHECK(engine.invariant());

    Profile disabled{};
    disabled.enabled = false;
    Engine muted(disabled);
    const Frame silent = muted.advance(1.0);
    CHECK(silent.accepted);
    CHECK(silent.modulation == 0.0);
    CHECK(muted.invariant());
}

void test_codec_and_recovery() {
    using namespace lumen::phaserrobust;

    Profile original{};
    original.rate_hz = 3.1256789;
    original.phase = 0.9876543;
    original.depth = 0.3333333;
    original.stages = 8U;
    original.enabled = false;

    const std::string encoded = encode(original);
    const DecodeResult decoded = decode(encoded);
    CHECK(decoded.ok());
    CHECK(valid_profile(decoded.value));
    CHECK(near(decoded.value.rate_hz, original.rate_hz));
    CHECK(near(decoded.value.phase, original.phase));
    CHECK(near(decoded.value.depth, original.depth));
    CHECK(decoded.value.stages == original.stages);
    CHECK(decoded.value.enabled == original.enabled);

    for (std::size_t index = 0; index < encoded.size(); ++index) {
        std::string mutated = encoded;
        mutated[index] = encoded[index] == 'X' ? 'Y' : 'X';
        const DecodeResult recovered = decode(mutated);
        CHECK(!recovered.ok());
        CHECK(is_default_profile(recovered.value));
    }

    CHECK(!decode("PHR1,NaN,0,0,4,1,00000000").ok());
    CHECK(!decode("PHR1,500000,0").ok());
}

void test_mutation_sweep() {
    using namespace lumen::phaserrobust;

    std::uint32_t random_state = 0x51A4F00DU;
    for (std::uint32_t index = 0; index < 512U; ++index) {
        Profile candidate{};
        candidate.rate_hz = spread(next_random(random_state));
        candidate.phase = spread(next_random(random_state));
        candidate.depth = spread(next_random(random_state));
        candidate.stages = next_random(random_state);

        if (index % 7U == 0U) {
            candidate.rate_hz = std::numeric_limits<double>::quiet_NaN();
        }
        if (index % 11U == 0U) {
            candidate.phase = std::numeric_limits<double>::infinity();
        }
        if (index % 13U == 0U) {
            candidate.depth = -std::numeric_limits<double>::infinity();
        }
        if (index % 17U == 0U) {
            candidate.phase = std::numeric_limits<double>::max();
        }

        const SanitizeResult clean = sanitize(candidate);
        CHECK(valid_profile(clean.value));

        Engine engine(clean.value);
        double delta = static_cast<double>(next_random(random_state) % 100'000U) /
                       100.0;
        if (index % 19U == 0U) {
            delta = std::numeric_limits<double>::quiet_NaN();
        } else if (index % 23U == 0U) {
            delta = std::numeric_limits<double>::infinity();
        } else if (index % 29U == 0U) {
            delta = -1.0;
        }

        const Frame frame = engine.advance(delta);
        CHECK(std::isfinite(frame.phase));
        CHECK(frame.phase >= 0.0 && frame.phase < 1.0);
        CHECK(std::isfinite(frame.modulation));
        CHECK(std::abs(frame.modulation) <= 1.0);
        CHECK(engine.invariant());

        const std::string encoded = encode(clean.value);
        const DecodeResult decoded = decode(encoded);
        CHECK(decoded.ok());
        CHECK(valid_profile(decoded.value));

        std::string corrupted = encoded;
        corrupted[0] = 'X';
        const DecodeResult recovered = decode(corrupted);
        CHECK(!recovered.ok());
        CHECK(is_default_profile(recovered.value));
    }
}

}  // namespace

int main() {
    test_sanitize_and_invariants();
    test_engine_guards();
    test_codec_and_recovery();
    test_mutation_sweep();

    if (failure_count == 0) {
        std::cout << "CHECK PASS " << check_count << '/' << check_count << '\n';
        return 0;
    }

    std::cout << "CHECK FAIL " << (check_count - failure_count) << '/'
              << check_count << '\n';
    return 1;
}
