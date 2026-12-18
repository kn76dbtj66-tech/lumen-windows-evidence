#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::coprobust {

inline constexpr std::uint32_t kProfileVersion = 1U;
inline constexpr double kDefaultScoreFloor = 0.15;
inline constexpr std::uint64_t kDefaultMutationSeed = 0xC0B057A5EEDULL;

struct Suggestion {
    std::string id;
    std::string text;
    double score{0.0};
};

struct Profile {
    std::uint32_t version{kProfileVersion};
    double score_floor{kDefaultScoreFloor};
    std::vector<Suggestion> suggestions;
};

struct ScoreInputs {
    double confidence{0.0};
    double relevance{0.0};
    double novelty{0.0};
    double safety{0.0};
};

struct ScoreResult {
    double value{0.0};
    bool valid{false};
};

struct ProfileRecovery {
    Profile profile;
    bool recovered{false};
    bool used_fallback{false};
};

struct MutationReport {
    std::size_t cases{0};
    std::size_t decoded{0};
    std::size_t rejected{0};
    std::size_t invariant_failures{0};
};

ScoreResult score_suggestion(const ScoreInputs& inputs) noexcept;
bool check_invariants(const Profile& profile) noexcept;

std::string encode_profile(const Profile& profile);
std::optional<Profile> decode_profile(std::string_view encoded);
ProfileRecovery recover_profile(
    std::string_view encoded,
    const Profile& fallback = Profile{});

MutationReport mutation_sweep(
    std::string_view encoded,
    std::uint64_t seed = kDefaultMutationSeed,
    std::size_t iterations = 128U);

}  // namespace lumen::coprobust
