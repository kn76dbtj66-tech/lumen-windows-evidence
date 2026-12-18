#include "lumen/envelope/envelope.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace lumen::envelope {

Limits Limits::safe() {
    return Limits{};
}

bool Limits::valid() const noexcept {
    if (!std::isfinite(max_intensity) || max_intensity < 0.0 ||
        max_intensity > 1.0 || !std::isfinite(max_rate_hz) ||
        max_rate_hz < 0.0 || !std::isfinite(max_strobe_hz) ||
        max_strobe_hz < 0.0) {
        return false;
    }

    for (std::size_t i = 0; i < zones.size(); ++i) {
        const ZoneCap& cap = zones[i];
        if (!std::isfinite(cap.max_intensity) ||
            cap.max_intensity < 0.0 || cap.max_intensity > 1.0 ||
            !std::isfinite(cap.max_rate_hz) || cap.max_rate_hz < 0.0 ||
            !std::isfinite(cap.max_strobe_hz) || cap.max_strobe_hz < 0.0) {
            return false;
        }
        for (std::size_t j = i + 1; j < zones.size(); ++j) {
            if (cap.zone == zones[j].zone) {
                return false;
            }
        }
    }
    return true;
}

Milliseconds VirtualClock::now_ms() const noexcept {
    return now_ms_;
}

void VirtualClock::advance(Milliseconds delta_ms) noexcept {
    const Milliseconds maximum = std::numeric_limits<Milliseconds>::max();
    if (delta_ms > maximum - now_ms_) {
        now_ms_ = maximum;
        return;
    }
    now_ms_ += delta_ms;
}

Limits limits_for(Profile profile) {
    Limits limits;
    switch (profile) {
    case Profile::Concert:
        limits.max_intensity = 0.95;
        limits.max_rate_hz = 4.0;
        limits.max_strobe_hz = 2.0;
        limits.minimum_interval_ms = 25;
        break;
    case Profile::Theatre:
        limits.max_intensity = 0.70;
        limits.max_rate_hz = 1.0;
        limits.max_strobe_hz = 0.0;
        limits.minimum_interval_ms = 100;
        break;
    case Profile::Club:
        limits.max_intensity = 0.85;
        limits.max_rate_hz = 2.5;
        limits.max_strobe_hz = 1.0;
        limits.minimum_interval_ms = 40;
        break;
    default:
        return Limits::safe();
    }

    limits.max_active_zones = 8;
    for (std::uint32_t zone = 0; zone < 8; ++zone) {
        limits.zones.push_back(ZoneCap{
            zone,
            limits.max_intensity,
            limits.max_rate_hz,
            limits.max_strobe_hz
        });
    }
    return limits;
}

Limits TightenOnlyAdapter::tighten(const Limits& ceiling,
                                   const Limits& stage_caps) {
    if (!ceiling.valid() || !stage_caps.valid()) {
        return Limits::safe();
    }

    Limits effective = ceiling;
    effective.max_intensity =
        std::min(ceiling.max_intensity, stage_caps.max_intensity);
    effective.max_rate_hz =
        std::min(ceiling.max_rate_hz, stage_caps.max_rate_hz);
    effective.max_strobe_hz =
        std::min(ceiling.max_strobe_hz, stage_caps.max_strobe_hz);
    effective.minimum_interval_ms =
        std::max(ceiling.minimum_interval_ms, stage_caps.minimum_interval_ms);
    effective.max_active_zones =
        std::min(ceiling.max_active_zones, stage_caps.max_active_zones);
    effective.zones.clear();

    for (const ZoneCap& ceiling_zone : ceiling.zones) {
        const auto stage_zone = std::find_if(
            stage_caps.zones.begin(), stage_caps.zones.end(),
            [&ceiling_zone](const ZoneCap& cap) {
                return cap.zone == ceiling_zone.zone;
            });
        if (stage_zone == stage_caps.zones.end()) {
            continue;
        }
        effective.zones.push_back(ZoneCap{
            ceiling_zone.zone,
            std::min(ceiling_zone.max_intensity, stage_zone->max_intensity),
            std::min(ceiling_zone.max_rate_hz, stage_zone->max_rate_hz),
            std::min(ceiling_zone.max_strobe_hz, stage_zone->max_strobe_hz)
        });
    }
    return effective;
}

Director::Director()
    : Director(Limits::safe()) {
}

Director::Director(Profile profile)
    : Director(limits_for(profile)) {
}

Director::Director(Profile profile, const Limits& stage_caps)
    : Director(TightenOnlyAdapter::tighten(limits_for(profile), stage_caps)) {
}

Director::Director(const Limits& limits)
    : limits_(limits.valid() ? limits : Limits::safe()),
      fail_safe_(!limits.valid() || limits.zones.empty()) {
    initialize_states();
}

void Director::initialize_states() {
    zone_states_.clear();
    zone_states_.reserve(limits_.zones.size());
    for (const ZoneCap& cap : limits_.zones) {
        zone_states_.push_back(ZoneState{cap.zone, false, false, 0});
    }
}

std::size_t Director::zone_index(std::uint32_t zone) const noexcept {
    for (std::size_t i = 0; i < zone_states_.size(); ++i) {
        if (zone_states_[i].zone == zone) {
            return i;
        }
    }
    return zone_states_.size();
}

std::size_t Director::active_zone_count() const noexcept {
    std::size_t count = 0;
    for (const ZoneState& state : zone_states_) {
        if (state.active) {
            ++count;
        }
    }
    return count;
}

Decision Director::submit(const Intent& intent) {
    const Milliseconds now = clock_.now_ms();
    const auto finish = [this, &intent, now](DecisionCode code, bool accepted) {
        Decision decision{code, accepted, intent, now};
        audit_.push_back(AuditRecord{now, code, intent});
        return decision;
    };

    if (fail_safe_) {
        return finish(DecisionCode::UnsafeConfiguration, false);
    }

    if (!std::isfinite(intent.intensity) ||
        !std::isfinite(intent.rate_hz) ||
        !std::isfinite(intent.strobe_hz) ||
        intent.intensity < 0.0 || intent.intensity > 1.0 ||
        intent.rate_hz < 0.0 || intent.strobe_hz < 0.0) {
        return finish(DecisionCode::InvalidIntent, false);
    }

    const std::size_t index = zone_index(intent.zone);
    if (index == zone_states_.size()) {
        return finish(DecisionCode::ZoneRejected, false);
    }

    const auto cap = std::find_if(
        limits_.zones.begin(), limits_.zones.end(),
        [&intent](const ZoneCap& zone_cap) {
            return zone_cap.zone == intent.zone;
        });
    if (cap == limits_.zones.end()) {
        return finish(DecisionCode::ZoneRejected, false);
    }

    const double intensity_cap =
        std::min(limits_.max_intensity, cap->max_intensity);
    const double rate_cap = std::min(limits_.max_rate_hz, cap->max_rate_hz);
    const double strobe_cap =
        std::min(limits_.max_strobe_hz, cap->max_strobe_hz);

    if (intent.intensity > intensity_cap) {
        return finish(DecisionCode::IntensityCapExceeded, false);
    }
    if (intent.rate_hz > rate_cap) {
        return finish(DecisionCode::RateCapExceeded, false);
    }
    if (intent.strobe_hz > strobe_cap) {
        return finish(DecisionCode::StrobeCapExceeded, false);
    }

    ZoneState& state = zone_states_[index];
    if (intent.intensity > 0.0 && !state.active &&
        active_zone_count() >= limits_.max_active_zones) {
        return finish(DecisionCode::ZoneLimitExceeded, false);
    }

    if (state.has_last_submit) {
        if (now < state.last_submit_ms ||
            now - state.last_submit_ms < limits_.minimum_interval_ms) {
            return finish(DecisionCode::RateLimited, false);
        }
    }

    state.active = intent.intensity > 0.0;
    state.has_last_submit = true;
    state.last_submit_ms = now;
    return finish(DecisionCode::Accepted, true);
}

const Limits& Director::effective_limits() const noexcept {
    return limits_;
}

VirtualClock& Director::clock() noexcept {
    return clock_;
}

const VirtualClock& Director::clock() const noexcept {
    return clock_;
}

const std::vector<AuditRecord>& Director::audit() const noexcept {
    return audit_;
}

void Director::clear_audit() noexcept {
    audit_.clear();
}

} // namespace lumen::envelope
