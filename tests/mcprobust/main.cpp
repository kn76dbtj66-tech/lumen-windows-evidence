#include "lumen/mcprobust/mcprobust.hpp"

#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <span>
#include <vector>

using lumen::mcprobust::CapabilityDecision;
using lumen::mcprobust::Profile;
using lumen::mcprobust::ProfileError;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (!(expression)) {                                                  \
            ++failures;                                                       \
            std::cerr << "FAIL line " << __LINE__ << ": " #expression "\n";   \
        }                                                                     \
    } while (false)

int main() {
    std::size_t checks = 0U;
    std::size_t failures = 0U;

    const Profile profile{"model-v1", 825U, true};
    const auto encoded = lumen::mcprobust::encode_profile(profile);
    const auto decoded =
        lumen::mcprobust::decode_profile(std::span<const std::uint8_t>{encoded});
    CHECK(static_cast<bool>(decoded));
    CHECK(decoded.profile.has_value());
    CHECK(*decoded.profile == profile);
    CHECK(encoded == lumen::mcprobust::encode_profile(profile));

    auto corrupt = encoded;
    corrupt.back() ^= 0x01U;
    const auto rejected =
        lumen::mcprobust::decode_profile(std::span<const std::uint8_t>{corrupt});
    CHECK(!static_cast<bool>(rejected));
    CHECK(rejected.error == ProfileError::checksum_mismatch);

    const auto recovered = lumen::mcprobust::recover_profile(
        std::span<const std::uint8_t>{corrupt}, profile);
    CHECK(recovered.used_fallback);
    CHECK(recovered.profile == profile);
    CHECK(recovered.source_error == ProfileError::checksum_mismatch);

    Profile invalid_fallback{"../unsafe", 700U, true};
    const auto safe_recovery = lumen::mcprobust::recover_profile(
        std::span<const std::uint8_t>{corrupt}, invalid_fallback);
    CHECK(safe_recovery.used_fallback);
    CHECK(safe_recovery.profile == lumen::mcprobust::default_profile());

    bool invalid_encode_threw = false;
    try {
        (void)lumen::mcprobust::encode_profile(invalid_fallback);
    } catch (const std::invalid_argument&) {
        invalid_encode_threw = true;
    }
    CHECK(invalid_encode_threw);

    const auto sweep =
        lumen::mcprobust::mutation_sweep(std::span<const std::uint8_t>{encoded});
    CHECK(sweep.seed_valid);
    CHECK(sweep.cases == encoded.size() * 9U + 2U);
    CHECK(sweep.accepted == 0U);
    CHECK(sweep.rejected == sweep.cases);

    std::vector<std::uint8_t> oversized(
        lumen::mcprobust::max_encoded_profile_size + 1U, 0U);
    const auto too_large = lumen::mcprobust::decode_profile(
        std::span<const std::uint8_t>{oversized});
    CHECK(too_large.error == ProfileError::too_large);

    for (unsigned raw = 0U; raw <= 255U; ++raw) {
        const auto decision = lumen::mcprobust::evaluate_capability(
            static_cast<std::uint8_t>(raw));
        const bool should_allow_local = raw == 5U || raw == 6U;
        CHECK((decision == CapabilityDecision::allow_local) == should_allow_local);
        if (raw >= 1U && raw <= 4U) {
            CHECK(decision == CapabilityDecision::deny_protected);
        }
    }

    if (failures == 0U) {
        std::cout << "CHECK PASS " << checks << '/' << checks << '\n';
        return 0;
    }

    std::cout << "CHECK FAIL " << (checks - failures) << '/' << checks << '\n';
    return 1;
}
