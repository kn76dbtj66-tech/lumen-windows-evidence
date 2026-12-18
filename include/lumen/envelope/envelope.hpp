#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace lumen::envelope {

using Milliseconds = std::uint64_t;

enum class Profile {
    Concert,
    Theatre,
    Club
};

enum class DecisionCode {
    Accepted,
    UnsafeConfiguration,
    InvalidIntent,
    RangeRejected,
    IntensityCapExceeded,
    RateCapExceeded,
    StrobeCapExceeded,
    ZoneRejected,
    ZoneLimitExceeded,
    RateLimited
};

struct Intent {
    std::uint32_t zone{0};
    double intensity{0.0};
    double rate_hz{0.0};
    double strobe_hz{0.0};
};

struct ZoneCap {
    std::uint32_t zone{0};
    double max_intensity{0.0};
    double max_rate_hz{0.0};
    double max_strobe_hz{0.0};
};

struct Limits {
    double max_intensity{0.0};
    double max_rate_hz{0.0};
    double max_strobe_hz{0.0};
    Milliseconds minimum_interval_ms{0};
    std::size_t max_active_zones{0};
    std::vector<ZoneCap> zones{};

    static Limits safe();
    bool valid() const noexcept;
};

struct Decision {
    DecisionCode code{DecisionCode::UnsafeConfiguration};
    bool accepted{false};
    Intent intent{};
    Milliseconds timestamp_ms{0};
};

struct AuditRecord {
    Milliseconds timestamp_ms{0};
    DecisionCode code{DecisionCode::UnsafeConfiguration};
    Intent requested{};
};

class VirtualClock {
public:
    Milliseconds now_ms() const noexcept;
    void advance(Milliseconds delta_ms) noexcept;

private:
    Milliseconds now_ms_{0};
};

Limits limits_for(Profile profile);

class TightenOnlyAdapter {
public:
    static Limits tighten(const Limits& ceiling, const Limits& stage_caps);
};

class Director {
public:
    Director();
    explicit Director(Profile profile);
    Director(Profile profile, const Limits& stage_caps);
    explicit Director(const Limits& limits);

    Decision submit(const Intent& intent);

    const Limits& effective_limits() const noexcept;
    VirtualClock& clock() noexcept;
    const VirtualClock& clock() const noexcept;
    const std::vector<AuditRecord>& audit() const noexcept;
    void clear_audit() noexcept;

private:
    struct ZoneState {
        std::uint32_t zone{0};
        bool active{false};
        bool has_last_submit{false};
        Milliseconds last_submit_ms{0};
    };

    void initialize_states();
    std::size_t zone_index(std::uint32_t zone) const noexcept;
    std::size_t active_zone_count() const noexcept;

    Limits limits_{};
    VirtualClock clock_{};
    std::vector<ZoneState> zone_states_{};
    std::vector<AuditRecord> audit_{};
    bool fail_safe_{true};
};

} // namespace lumen::envelope
