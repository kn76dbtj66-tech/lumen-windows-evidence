#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace lumen::phaserrobust {

struct Profile {
    double rate_hz{0.5};
    double phase{0.0};
    double depth{0.5};
    std::uint32_t stages{4};
    bool enabled{true};
};

struct SanitizeResult {
    Profile value{};
    bool changed{false};
    bool used_fallback{false};
};

SanitizeResult sanitize(Profile input) noexcept;
bool valid_profile(const Profile& profile) noexcept;

enum class DecodeStatus : std::uint8_t {
    ok,
    corrupt
};

struct DecodeResult {
    Profile value{};
    DecodeStatus status{DecodeStatus::corrupt};

    bool ok() const noexcept {
        return status == DecodeStatus::ok;
    }
};

std::string encode(Profile profile);
DecodeResult decode(std::string_view text) noexcept;

struct Frame {
    double phase{0.0};
    double modulation{0.0};
    bool accepted{false};
    bool clamped{false};
};

class Engine {
public:
    Engine() noexcept = default;
    explicit Engine(Profile profile) noexcept;

    SanitizeResult set_profile(Profile profile) noexcept;
    Profile profile() const noexcept;
    Frame advance(double seconds) noexcept;
    bool invariant() const noexcept;
    std::uint64_t rejected_updates() const noexcept;

private:
    double modulation() const noexcept;

    Profile profile_{};
    double phase_{0.0};
    std::uint64_t rejected_updates_{0};
};

}  // namespace lumen::phaserrobust
