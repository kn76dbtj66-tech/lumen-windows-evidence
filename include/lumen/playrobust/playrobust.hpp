#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::playrobust {

inline constexpr std::size_t kMaxChannels = 512;
inline constexpr std::size_t kMaxNameBytes = 128;
inline constexpr std::uint32_t kMaxFadeMs = 24u * 60u * 60u * 1000u;
inline constexpr std::uint32_t kMaxLevel = 65535u;
inline constexpr std::uint32_t kMaxFader = 10000u;

enum class Error {
    none,
    invalid_argument,
    invalid_profile,
    corrupt_data,
    overflow,
    invalid_state
};

struct Profile {
    std::string name;
    std::vector<std::uint32_t> levels;
    std::uint32_t fade_ms{};

    friend bool operator==(const Profile&, const Profile&) = default;
};

struct Snapshot {
    bool playing{};
    std::uint32_t fader{kMaxFader};
    std::uint32_t elapsed_ms{};
    std::vector<std::uint32_t> output;

    friend bool operator==(const Snapshot&, const Snapshot&) = default;
};

using ByteVector = std::vector<std::uint8_t>;

struct DecodeResult {
    Profile profile;
    Error error{Error::none};
    bool used_fallback{};
};

bool valid_profile(const Profile& profile) noexcept;
bool valid_snapshot(const Profile& profile, const Snapshot& snapshot) noexcept;

Error scale_level(std::int64_t level, std::int64_t fader,
                  std::uint32_t& result) noexcept;

Error encode_profile(const Profile& profile, ByteVector& output);
DecodeResult decode_profile(const ByteVector& bytes, const Profile& fallback);

class Executor {
public:
    explicit Executor(const Profile& profile);

    Error load(const Profile& profile);
    Error start();
    void stop() noexcept;
    Error set_fader(std::int64_t fader);
    Error advance(std::uint64_t delta_ms);

    const Profile& profile() const noexcept;
    const Snapshot& snapshot() const noexcept;
    bool invariant() const noexcept;

private:
    Error compute_output(std::uint32_t elapsed_ms, std::uint32_t fader,
                         std::vector<std::uint32_t>& output) const;

    Profile profile_;
    Snapshot state_;
};

}  // namespace lumen::playrobust
