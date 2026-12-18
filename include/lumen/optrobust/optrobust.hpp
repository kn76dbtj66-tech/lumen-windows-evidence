#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace lumen::optrobust {

inline constexpr std::uint16_t kSchemaVersion = 1;
inline constexpr std::size_t kMaxNameBytes = 64;
inline constexpr std::size_t kNoOffset = static_cast<std::size_t>(-1);

struct BeamProfile {
    double intensity{1.0};
    double angle_deg{0.0};
    double length_m{10.0};
    double width_m{1.0};

    friend bool operator==(const BeamProfile&, const BeamProfile&) = default;
};

struct OpticsProfile {
    double transmission{1.0};
    double focus{0.5};
    double aperture_mm{25.0};

    friend bool operator==(const OpticsProfile&, const OpticsProfile&) = default;
};

struct Profile {
    std::uint16_t version{kSchemaVersion};
    std::string name{"Default"};
    BeamProfile beam{};
    OpticsProfile optics{};

    friend bool operator==(const Profile&, const Profile&) = default;
};

enum class ErrorCode : std::uint8_t {
    unsupported_version,
    invalid_name,
    non_finite,
    out_of_range,
    inconsistent,
    bad_magic,
    truncated,
    trailing_data,
    length_limit
};

struct Error {
    ErrorCode code{};
    std::string field;
    std::size_t offset{kNoOffset};
};

struct EncodeResult {
    bool ok{false};
    std::vector<std::uint8_t> bytes;
    std::vector<Error> errors;
};

struct DecodeResult {
    bool ok{false};
    Profile profile{};
    std::vector<Error> errors;
};

struct RecoveryResult {
    Profile profile{};
    std::vector<Error> repaired;
    bool changed{false};
};

std::vector<Error> validate(const Profile& profile);
RecoveryResult recover(const Profile& profile);
EncodeResult encode(const Profile& profile);
DecodeResult decode(std::span<const std::uint8_t> bytes);

}  // namespace lumen::optrobust
