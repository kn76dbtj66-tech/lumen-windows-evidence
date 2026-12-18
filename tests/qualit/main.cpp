#include "lumen/qualit/qualit.hpp"

#include <cmath>
#include <iostream>
#include <limits>

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                   \
    do {                                                                    \
        ++checks;                                                           \
        if (!(expression)) {                                                \
            ++failures;                                                     \
            std::cerr << "CHECK failed at line " << __LINE__ << ": "       \
                      << #expression << '\n';                               \
        }                                                                   \
    } while (false)

void test_tiers_and_profiles()
{
    using namespace lumen::qualit;

    quality_tier parsed{};
    CHECK(parse_quality_tier("low", parsed));
    CHECK(parsed == quality_tier::low);
    CHECK(parse_quality_tier("ultra", parsed));
    CHECK(parsed == quality_tier::ultra);
    CHECK(!parse_quality_tier("maximum", parsed));

    const feature_profile ultra = profile_for(quality_tier::ultra);
    CHECK(ultra.haze);
    CHECK(ultra.shadows);
    CHECK(ultra.beam_segments == 64);
    CHECK(ultra.resolution_scale == 1.0);

    const feature_profile power = profile_for(quality_tier::ultra, true);
    CHECK(!power.haze);
    CHECK(!power.shadows);
    CHECK(power.beam_segments == 16);
    CHECK(power.resolution_scale == 0.75);

    const feature_profile low_power_low =
        profile_for(quality_tier::low, true);
    CHECK(low_power_low.beam_segments == 8);
    CHECK(low_power_low.resolution_scale == 0.50);
}

void test_settings_codec()
{
    using namespace lumen::qualit;

    settings value;
    value.initial_tier = quality_tier::medium;
    value.adaptive = false;
    value.low_power = true;
    value.manual_override = quality_tier::ultra;
    value.target_frame_ms = 20.125;

    const std::string encoded = encode_settings(value);
    CHECK(!encoded.empty());
    CHECK(decode_settings(encoded).has_value());
    CHECK(*decode_settings(encoded) == value);

    settings no_override = value;
    no_override.manual_override.reset();
    CHECK(decode_settings(encode_settings(no_override)) == no_override);

    CHECK(!decode_settings("").has_value());
    CHECK(!decode_settings("LQ2|high|1|0|none|16.6667").has_value());
    CHECK(!decode_settings("LQ1|high|yes|0|none|16.6667").has_value());
    CHECK(!decode_settings("LQ1|high|1|0|other|16.6667").has_value());
    CHECK(!decode_settings("LQ1|high|1|0|none|nan").has_value());
    CHECK(!decode_settings("LQ1|high|1|0|none|16.6667|extra").has_value());

    settings invalid = value;
    invalid.target_frame_ms = 0.0;
    CHECK(!valid_settings(invalid));
    CHECK(encode_settings(invalid).empty());
}

void test_adaptation_and_hysteresis()
{
    using namespace lumen::qualit;

    settings config;
    config.initial_tier = quality_tier::ultra;
    config.target_frame_ms = 10.0;
    model scaler(config);

    scaler.sample_frame_time(12.0);
    scaler.sample_frame_time(12.0);
    CHECK(scaler.adaptive_tier() == quality_tier::ultra);
    scaler.sample_frame_time(12.0);
    CHECK(scaler.adaptive_tier() == quality_tier::high);

    scaler.sample_frame_time(12.0);
    scaler.sample_frame_time(12.0);
    scaler.sample_frame_time(12.0);
    CHECK(scaler.active_tier() == quality_tier::medium);

    for (int index = 0; index < 7; ++index) {
        scaler.sample_frame_time(8.0);
    }
    CHECK(scaler.adaptive_tier() == quality_tier::medium);
    scaler.sample_frame_time(8.0);
    CHECK(scaler.adaptive_tier() == quality_tier::high);

    for (int index = 0; index < 8; ++index) {
        scaler.sample_frame_time(8.0);
    }
    CHECK(scaler.adaptive_tier() == quality_tier::ultra);

    model reset_check(config);
    reset_check.sample_frame_time(12.0);
    reset_check.sample_frame_time(12.0);
    reset_check.sample_frame_time(9.0);
    reset_check.sample_frame_time(12.0);
    reset_check.sample_frame_time(12.0);
    CHECK(reset_check.adaptive_tier() == quality_tier::ultra);
    reset_check.sample_frame_time(12.0);
    CHECK(reset_check.adaptive_tier() == quality_tier::high);

    reset_check.sample_frame_time(std::numeric_limits<double>::quiet_NaN());
    reset_check.sample_frame_time(std::numeric_limits<double>::infinity());
    reset_check.sample_frame_time(0.0);
    reset_check.sample_frame_time(-1.0);
    CHECK(reset_check.adaptive_tier() == quality_tier::high);
}

void test_overrides_and_configuration()
{
    using namespace lumen::qualit;

    settings config;
    config.initial_tier = quality_tier::ultra;
    config.target_frame_ms = 10.0;
    model scaler(config);

    scaler.set_manual_override(quality_tier::low);
    CHECK(scaler.active_tier() == quality_tier::low);
    for (int index = 0; index < 4; ++index) {
        scaler.sample_frame_time(12.0);
    }
    CHECK(scaler.adaptive_tier() == quality_tier::ultra);
    CHECK(scaler.active_tier() == quality_tier::low);

    scaler.set_manual_override(std::nullopt);
    CHECK(scaler.active_tier() == quality_tier::ultra);

    scaler.set_manual_override(static_cast<quality_tier>(255));
    CHECK(!scaler.configuration().manual_override.has_value());
    CHECK(scaler.active_tier() == quality_tier::ultra);

    settings invalid = config;
    invalid.initial_tier = static_cast<quality_tier>(255);
    CHECK(!scaler.configure(invalid));
    CHECK(scaler.configuration().initial_tier == quality_tier::ultra);

    config.adaptive = false;
    CHECK(scaler.configure(config));
    for (int index = 0; index < 5; ++index) {
        scaler.sample_frame_time(20.0);
    }
    CHECK(scaler.adaptive_tier() == quality_tier::ultra);
}

} // namespace

int main()
{
    test_tiers_and_profiles();
    test_settings_codec();
    test_adaptation_and_hysteresis();
    test_overrides_and_configuration();

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << '/' << checks << '\n';
        return 0;
    }

    std::cout << "CHECK FAIL " << (checks - failures) << '/' << checks << '\n';
    return 1;
}
