#include "lumen/qualit/qualit.hpp"

#include <array>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <system_error>

namespace lumen::qualit {
namespace {

constexpr std::uint8_t slow_samples_required = 3;
constexpr std::uint8_t fast_samples_required = 8;

bool is_valid_tier(quality_tier tier) noexcept
{
    switch (tier) {
    case quality_tier::low:
    case quality_tier::medium:
    case quality_tier::high:
    case quality_tier::ultra:
        return true;
    }
    return false;
}

quality_tier step_down(quality_tier tier) noexcept
{
    switch (tier) {
    case quality_tier::ultra:
        return quality_tier::high;
    case quality_tier::high:
        return quality_tier::medium;
    case quality_tier::medium:
    case quality_tier::low:
        return quality_tier::low;
    }
    return quality_tier::low;
}

quality_tier step_up(quality_tier tier) noexcept
{
    switch (tier) {
    case quality_tier::low:
        return quality_tier::medium;
    case quality_tier::medium:
        return quality_tier::high;
    case quality_tier::high:
    case quality_tier::ultra:
        return quality_tier::ultra;
    }
    return quality_tier::low;
}

bool parse_bool(std::string_view text, bool& result) noexcept
{
    if (text == "0") {
        result = false;
        return true;
    }
    if (text == "1") {
        result = true;
        return true;
    }
    return false;
}

bool parse_double(std::string_view text, double& result) noexcept
{
    if (text.empty()) {
        return false;
    }

    const char* first = text.data();
    const char* last = first + text.size();
    const auto parsed = std::from_chars(
        first, last, result, std::chars_format::general);
    return parsed.ec == std::errc{} && parsed.ptr == last;
}

} // namespace

std::string_view to_string(quality_tier tier) noexcept
{
    switch (tier) {
    case quality_tier::low:
        return "low";
    case quality_tier::medium:
        return "medium";
    case quality_tier::high:
        return "high";
    case quality_tier::ultra:
        return "ultra";
    }
    return "low";
}

bool parse_quality_tier(std::string_view text,
                        quality_tier& result) noexcept
{
    if (text == "low") {
        result = quality_tier::low;
    } else if (text == "medium") {
        result = quality_tier::medium;
    } else if (text == "high") {
        result = quality_tier::high;
    } else if (text == "ultra") {
        result = quality_tier::ultra;
    } else {
        return false;
    }
    return true;
}

bool valid_settings(const settings& value) noexcept
{
    return is_valid_tier(value.initial_tier) &&
           (!value.manual_override ||
            is_valid_tier(*value.manual_override)) &&
           std::isfinite(value.target_frame_ms) &&
           value.target_frame_ms >= 1.0 &&
           value.target_frame_ms <= 1000.0;
}

feature_profile profile_for(quality_tier tier, bool low_power) noexcept
{
    feature_profile result{};

    switch (tier) {
    case quality_tier::low:
        result = {false, false, 8, 0.50};
        break;
    case quality_tier::medium:
        result = {false, false, 16, 0.67};
        break;
    case quality_tier::high:
        result = {true, true, 32, 0.85};
        break;
    case quality_tier::ultra:
        result = {true, true, 64, 1.00};
        break;
    default:
        result = {false, false, 8, 0.50};
        break;
    }

    if (low_power) {
        result.haze = false;
        result.shadows = false;
        if (result.beam_segments > 16) {
            result.beam_segments = 16;
        }
        if (result.resolution_scale > 0.75) {
            result.resolution_scale = 0.75;
        }
    }

    return result;
}

std::string encode_settings(const settings& value)
{
    if (!valid_settings(value)) {
        return {};
    }

    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << "LQ1|" << to_string(value.initial_tier) << '|'
           << (value.adaptive ? '1' : '0') << '|'
           << (value.low_power ? '1' : '0') << '|';

    if (value.manual_override) {
        output << to_string(*value.manual_override);
    } else {
        output << "none";
    }

    output << '|' << std::setprecision(
        std::numeric_limits<double>::max_digits10)
           << value.target_frame_ms;
    return output.str();
}

std::optional<settings> decode_settings(std::string_view text)
{
    std::array<std::string_view, 6> fields{};
    std::size_t start = 0;

    for (std::size_t index = 0; index < fields.size(); ++index) {
        const std::size_t separator = text.find('|', start);
        if (index + 1 < fields.size()) {
            if (separator == std::string_view::npos) {
                return std::nullopt;
            }
            fields[index] = text.substr(start, separator - start);
            start = separator + 1;
        } else {
            if (separator != std::string_view::npos) {
                return std::nullopt;
            }
            fields[index] = text.substr(start);
        }
    }

    if (fields[0] != "LQ1") {
        return std::nullopt;
    }

    settings result;
    if (!parse_quality_tier(fields[1], result.initial_tier) ||
        !parse_bool(fields[2], result.adaptive) ||
        !parse_bool(fields[3], result.low_power)) {
        return std::nullopt;
    }

    if (fields[4] == "none") {
        result.manual_override.reset();
    } else {
        quality_tier override_tier{};
        if (!parse_quality_tier(fields[4], override_tier)) {
            return std::nullopt;
        }
        result.manual_override = override_tier;
    }

    if (!parse_double(fields[5], result.target_frame_ms) ||
        !valid_settings(result)) {
        return std::nullopt;
    }

    return result;
}

model::model(settings initial)
{
    if (!configure(initial)) {
        (void)configure(settings{});
    }
}

bool model::configure(const settings& value) noexcept
{
    if (!valid_settings(value)) {
        return false;
    }

    settings_ = value;
    adaptive_tier_ = value.initial_tier;
    clear_hysteresis();
    return true;
}

settings model::configuration() const noexcept
{
    return settings_;
}

quality_tier model::adaptive_tier() const noexcept
{
    return adaptive_tier_;
}

quality_tier model::active_tier() const noexcept
{
    return settings_.manual_override.value_or(adaptive_tier_);
}

feature_profile model::active_profile() const noexcept
{
    return profile_for(active_tier(), settings_.low_power);
}

void model::sample_frame_time(double frame_time_ms) noexcept
{
    if (!settings_.adaptive || settings_.manual_override ||
        !std::isfinite(frame_time_ms) || frame_time_ms <= 0.0) {
        clear_hysteresis();
        return;
    }

    if (frame_time_ms > settings_.target_frame_ms * 1.10) {
        fast_samples_ = 0;
        if (slow_samples_ < slow_samples_required) {
            ++slow_samples_;
        }
        if (slow_samples_ >= slow_samples_required) {
            adaptive_tier_ = step_down(adaptive_tier_);
            clear_hysteresis();
        }
        return;
    }

    if (frame_time_ms <= settings_.target_frame_ms * 0.80) {
        slow_samples_ = 0;
        if (fast_samples_ < fast_samples_required) {
            ++fast_samples_;
        }
        if (fast_samples_ >= fast_samples_required) {
            adaptive_tier_ = step_up(adaptive_tier_);
            clear_hysteresis();
        }
        return;
    }

    clear_hysteresis();
}

void model::set_manual_override(
    std::optional<quality_tier> override_tier) noexcept
{
    if (override_tier && !is_valid_tier(*override_tier)) {
        return;
    }

    if (settings_.manual_override == override_tier) {
        return;
    }

    settings_.manual_override = override_tier;
    clear_hysteresis();
}

void model::clear_hysteresis() noexcept
{
    slow_samples_ = 0;
    fast_samples_ = 0;
}

} // namespace lumen::qualit
