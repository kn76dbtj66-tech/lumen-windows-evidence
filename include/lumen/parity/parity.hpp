#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::parity {

enum class Platform : std::uint8_t {
    Windows,
    MacOS,
    Linux,
    Pi
};

inline constexpr std::size_t kPlatformCount = 4;
inline constexpr std::array<Platform, kPlatformCount> kPlatforms{
    Platform::Windows,
    Platform::MacOS,
    Platform::Linux,
    Platform::Pi
};

std::string_view platformName(Platform platform) noexcept;

enum class Status : std::uint8_t {
    Planned,
    Partial,
    Implemented,
    Verified,
    Blocked,
    Missing
};

std::string_view statusName(Status status) noexcept;
bool parseStatus(std::string_view text, Status& status) noexcept;

// Credits follow the project accounting: VERIFIED=1, IMPLEMENTED=0.5,
// PARTIAL=0.25; PLANNED, BLOCKED and MISSING receive no credit.
double statusCredit(Status status) noexcept;

enum class CapabilityFlag : std::uint64_t {
    None             = 0,
    TouchInput       = 1ULL << 0,
    HighDpiDisplay   = 1ULL << 1,
    MidiInput        = 1ULL << 2,
    SerialPort       = 1ULL << 3,
    GpuAcceleration  = 1ULL << 4,
    AudioInput       = 1ULL << 5
};

using CapabilityFlags = std::uint64_t;

constexpr CapabilityFlags operator|(CapabilityFlag lhs,
                                    CapabilityFlag rhs) noexcept {
    return static_cast<CapabilityFlags>(lhs) |
           static_cast<CapabilityFlags>(rhs);
}

constexpr CapabilityFlags operator|(CapabilityFlags lhs,
                                    CapabilityFlag rhs) noexcept {
    return lhs | static_cast<CapabilityFlags>(rhs);
}

constexpr CapabilityFlags operator|(CapabilityFlag lhs,
                                    CapabilityFlags rhs) noexcept {
    return static_cast<CapabilityFlags>(lhs) | rhs;
}

constexpr bool hasCapability(CapabilityFlags flags,
                             CapabilityFlag flag) noexcept {
    const auto bit = static_cast<CapabilityFlags>(flag);
    return bit != 0 && (flags & bit) == bit;
}

struct Feature {
    std::string id;
    std::string name;
    // Missing is a conservative default. Callers supply the actual statuses.
    std::array<Status, kPlatformCount> statuses{
        Status::Missing, Status::Missing, Status::Missing, Status::Missing
    };
};

struct Matrix {
    // Caller-supplied descriptive flags; this model does not detect hardware.
    std::array<CapabilityFlags, kPlatformCount> capabilities{};
    std::vector<Feature> features;
};

struct Gap {
    std::string featureId;
    std::string featureName;
    Platform platform{};
    Status status{};
};

// Scores are 0..100. Each feature has equal weight. The parity score is the
// lowest platform score, so it reflects the least-complete platform. An empty
// matrix scores zero.
std::array<double, kPlatformCount> computePlatformScores(
    const Matrix& matrix) noexcept;
double computeParityScore(const Matrix& matrix) noexcept;

// A gap is every feature/platform cell whose caller-supplied status is not
// VERIFIED. Results are sorted by feature ID, then platform order.
std::vector<Gap> gapList(const Matrix& matrix);

bool validate(const Matrix& matrix, std::string* error = nullptr);

// Versioned, deterministic UTF-8 byte-preserving text format. Encoding returns
// an empty string on invalid input. Decoding leaves `out` unchanged on failure.
std::string encode(const Matrix& matrix, std::string* error = nullptr);
bool decode(std::string_view text,
            Matrix& out,
            std::string* error = nullptr);

} // namespace lumen::parity
