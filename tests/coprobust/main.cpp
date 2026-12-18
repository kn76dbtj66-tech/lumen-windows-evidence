#include "lumen/coprobust/coprobust.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace {

bool same_profile(
    const lumen::coprobust::Profile& left,
    const lumen::coprobust::Profile& right) {
    if (left.version != right.version ||
        left.score_floor != right.score_floor ||
        left.suggestions.size() != right.suggestions.size()) {
        return false;
    }
    for (std::size_t i = 0U; i < left.suggestions.size(); ++i) {
        const auto& a = left.suggestions[i];
        const auto& b = right.suggestions[i];
        if (a.id != b.id || a.text != b.text || a.score != b.score) {
            return false;
        }
    }
    return true;
}

}  // namespace

int main() {
    using namespace lumen::coprobust;

    std::size_t checks = 0U;
    std::size_t passed = 0U;
    const auto check = [&checks, &passed](bool condition) {
        ++checks;
        if (condition) {
            ++passed;
        }
    };

    Profile profile;
    profile.score_floor = 0.2;
    profile.suggestions.push_back({"cue-1", "Use a concise cue", 0.82});
    profile.suggestions.push_back({"cue-2", "Group related controls", 0.64});

    check(check_invariants(profile));

    const std::string encoded = encode_profile(profile);
    const auto decoded = decode_profile(encoded);
    check(!encoded.empty());
    check(decoded.has_value());
    check(decoded && same_profile(profile, *decoded));
    check(decoded && encode_profile(*decoded) == encoded);
    check(!decode_profile(encoded + "x"));
    check(!decode_profile(""));

    const ProfileRecovery valid_recovery = recover_profile(encoded, profile);
    check(!valid_recovery.recovered);
    check(!valid_recovery.used_fallback);
    check(same_profile(profile, valid_recovery.profile));

    const ProfileRecovery fallback_recovery =
        recover_profile("damaged-profile", profile);
    check(fallback_recovery.recovered);
    check(fallback_recovery.used_fallback);
    check(same_profile(profile, fallback_recovery.profile));

    Profile duplicate = profile;
    duplicate.suggestions[1].id = duplicate.suggestions[0].id;
    check(!check_invariants(duplicate));

    Profile non_finite = profile;
    non_finite.suggestions[0].score =
        std::numeric_limits<double>::quiet_NaN();
    check(!check_invariants(non_finite));

    const ScoreResult scored = score_suggestion({0.8, 0.6, 0.5, 1.0});
    check(scored.valid);
    check(std::abs(scored.value - 0.7) < 1.0e-12);

    const ScoreResult nan_score = score_suggestion(
        {std::numeric_limits<double>::quiet_NaN(), 0.5, 0.5, 1.0});
    check(!nan_score.valid);
    check(nan_score.value == 0.0);

    const ScoreResult infinite_score = score_suggestion(
        {0.5, std::numeric_limits<double>::infinity(), 0.5, 1.0});
    check(!infinite_score.valid);

    const ScoreResult clamped_score = score_suggestion({4.0, 2.0, 3.0, 8.0});
    check(clamped_score.valid);
    check(std::abs(clamped_score.value - 1.0) < 1.0e-12);

    const MutationReport sweep_a =
        mutation_sweep(encoded, 1234567U, 128U);
    const MutationReport sweep_b =
        mutation_sweep(encoded, 1234567U, 128U);
    check(sweep_a.cases == 128U);
    check(sweep_a.cases == sweep_b.cases);
    check(sweep_a.decoded == sweep_b.decoded);
    check(sweep_a.rejected == sweep_b.rejected);
    check(sweep_a.invariant_failures == 0U);
    check(sweep_a.decoded + sweep_a.rejected == sweep_a.cases);

    bool invalid_encode_threw = false;
    try {
        static_cast<void>(encode_profile(duplicate));
    } catch (const std::invalid_argument&) {
        invalid_encode_threw = true;
    }
    check(invalid_encode_threw);

    const ProfileRecovery default_recovery =
        recover_profile("damaged-profile", duplicate);
    check(default_recovery.recovered);
    check(!default_recovery.used_fallback);
    check(check_invariants(default_recovery.profile));
    check(default_recovery.profile.suggestions.empty());

    std::cout << "CHECK PASS " << passed << '/' << checks << '\n';
    return passed == checks ? 0 : 1;
}
