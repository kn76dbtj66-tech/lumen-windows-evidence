#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace lumen::cuelistrobust {

inline constexpr std::uint32_t format_version = 1U;
inline constexpr std::size_t max_cues = 4096U;
inline constexpr std::uint16_t max_level_permille = 1000U;
inline constexpr std::size_t no_cue = std::numeric_limits<std::size_t>::max();
inline constexpr std::uint64_t max_profile_duration_ms =
    30ULL * 24ULL * 60ULL * 60ULL * 1000ULL;

enum class Error {
    none,
    malformed,
    checksum_mismatch,
    unsupported_version,
    too_many_cues,
    invalid_invariant,
    timing_overflow,
    invalid_profile,
    duration_exceeds_profile
};

struct Cue {
    std::uint32_t id{};
    std::uint64_t start_ms{};
    std::uint64_t duration_ms{};
    std::uint16_t level_permille{};

    friend bool operator==(const Cue&, const Cue&) = default;
};

struct CueList {
    std::uint32_t version{format_version};
    std::uint64_t total_duration_ms{};
    std::vector<Cue> cues;

    friend bool operator==(const CueList&, const CueList&) = default;
};

struct Profile {
    std::uint32_t version{format_version};
    std::uint64_t default_fade_ms{250U};
    std::uint64_t max_cue_duration_ms{24ULL * 60ULL * 60ULL * 1000ULL};

    friend bool operator==(const Profile&, const Profile&) = default;
};

struct EncodeResult {
    Error error{Error::none};
    std::vector<std::uint8_t> bytes;

    bool ok() const noexcept { return error == Error::none; }
};

struct DecodeResult {
    Error error{Error::malformed};
    CueList value;

    bool ok() const noexcept { return error == Error::none; }
};

struct ProfileEncodeResult {
    Error error{Error::none};
    std::vector<std::uint8_t> bytes;

    bool ok() const noexcept { return error == Error::none; }
};

struct ProfileRecovery {
    Profile value{};
    bool recovered{true};
    Error error{Error::malformed};

    bool ok() const noexcept {
        return !recovered && error == Error::none;
    }
};

struct TimingSnapshot {
    std::size_t cue_index{no_cue};
    std::uint64_t list_elapsed_ms{};
    std::uint64_t cue_elapsed_ms{};
    bool active{};
    bool complete{};
};

struct TimingResult {
    Error error{Error::none};
    TimingSnapshot snapshot;

    bool ok() const noexcept { return error == Error::none; }
};

bool checked_end_ms(std::uint64_t start_ms,
                    std::uint64_t duration_ms,
                    std::uint64_t& end_ms) noexcept;

Error validate(const CueList& list) noexcept;
Error validate(const Profile& profile) noexcept;
Error validate(const CueList& list, const Profile& profile) noexcept;

std::uint32_t crc32(std::span<const std::uint8_t> bytes) noexcept;

EncodeResult encode(const CueList& list);
DecodeResult decode(std::span<const std::uint8_t> bytes);

ProfileEncodeResult encode_profile(const Profile& profile);
ProfileRecovery recover_profile(std::span<const std::uint8_t> bytes) noexcept;

TimingResult track(const CueList& list,
                   std::uint64_t elapsed_ms) noexcept;

}  // namespace lumen::cuelistrobust
