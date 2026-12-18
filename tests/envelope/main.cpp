#include "lumen/envelope/envelope.hpp"

#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::envelope;

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (!(expression)) {                                                  \
            ++failures;                                                       \
            std::cerr << "FAIL: " << #expression << '\n';                     \
        }                                                                     \
    } while (false)

Limits two_zone_limits() {
    Limits limits;
    limits.max_intensity = 0.8;
    limits.max_rate_hz = 5.0;
    limits.max_strobe_hz = 2.0;
    limits.minimum_interval_ms = 0;
    limits.max_active_zones = 1;
    limits.zones.push_back(ZoneCap{1, 0.8, 5.0, 2.0});
    limits.zones.push_back(ZoneCap{2, 0.4, 1.0, 0.0});
    return limits;
}

} // namespace

int main() {
    VirtualClock clock;
    CHECK(clock.now_ms() == 0);
    clock.advance(12);
    CHECK(clock.now_ms() == 12);

    Director safe_director;
    const Decision safe_decision = safe_director.submit(Intent{0, 0.2, 0.0, 0.0});
    CHECK(!safe_decision.accepted);
    CHECK(safe_decision.code == DecisionCode::UnsafeConfiguration);
    CHECK(safe_director.audit().size() == 1);

    Director theatre(Profile::Theatre);
    CHECK(theatre.effective_limits().max_strobe_hz == 0.0);
    Decision decision = theatre.submit(Intent{0, 0.5, 0.5, 0.0});
    CHECK(decision.accepted);
    CHECK(decision.code == DecisionCode::Accepted);

    decision = theatre.submit(Intent{0, 0.5, 0.5, 0.0});
    CHECK(!decision.accepted);
    CHECK(decision.code == DecisionCode::RateLimited);

    theatre.clock().advance(100);
    decision = theatre.submit(Intent{0, 0.5, 0.5, 0.0});
    CHECK(decision.accepted);

    decision = theatre.submit(Intent{0, 0.5, 1.1, 0.0});
    CHECK(decision.code == DecisionCode::RateCapExceeded);

    decision = theatre.submit(Intent{0, 0.5, 0.0, 0.1});
    CHECK(decision.code == DecisionCode::StrobeCapExceeded);

    decision = theatre.submit(Intent{8, 0.2, 0.0, 0.0});
    CHECK(decision.code == DecisionCode::ZoneRejected);

    decision = theatre.submit(Intent{0, 1.1, 0.0, 0.0});
    CHECK(decision.code == DecisionCode::InvalidIntent);

    decision = theatre.submit(Intent{
        0, std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0
    });
    CHECK(decision.code == DecisionCode::InvalidIntent);

    Director zones(two_zone_limits());
    decision = zones.submit(Intent{2, 0.5, 0.5, 0.0});
    CHECK(decision.code == DecisionCode::IntensityCapExceeded);

    decision = zones.submit(Intent{1, 0.4, 1.0, 0.0});
    CHECK(decision.accepted);

    decision = zones.submit(Intent{2, 0.2, 0.5, 0.0});
    CHECK(decision.code == DecisionCode::ZoneLimitExceeded);

    decision = zones.submit(Intent{1, 0.0, 0.0, 0.0});
    CHECK(decision.accepted);

    decision = zones.submit(Intent{2, 0.2, 0.5, 0.0});
    CHECK(decision.accepted);

    Limits stage_caps;
    stage_caps.max_intensity = 0.4;
    stage_caps.max_rate_hz = 0.5;
    stage_caps.max_strobe_hz = 0.0;
    stage_caps.minimum_interval_ms = 100;
    stage_caps.max_active_zones = 2;
    stage_caps.zones.push_back(ZoneCap{0, 0.3, 0.4, 0.0});

    Director staged(Profile::Club, stage_caps);
    CHECK(staged.effective_limits().max_intensity == 0.4);
    CHECK(staged.effective_limits().max_rate_hz == 0.5);
    CHECK(staged.effective_limits().minimum_interval_ms == 100);
    CHECK(staged.effective_limits().zones.size() == 1);
    CHECK(staged.effective_limits().zones[0].max_intensity == 0.3);

    decision = staged.submit(Intent{0, 0.35, 0.2, 0.0});
    CHECK(decision.code == DecisionCode::IntensityCapExceeded);

    Limits loose_caps;
    loose_caps.max_intensity = 1.0;
    loose_caps.max_rate_hz = 100.0;
    loose_caps.max_strobe_hz = 100.0;
    loose_caps.minimum_interval_ms = 0;
    loose_caps.max_active_zones = 100;
    loose_caps.zones.push_back(ZoneCap{0, 1.0, 100.0, 100.0});
    loose_caps.zones.push_back(ZoneCap{99, 1.0, 100.0, 100.0});

    const Limits tightened =
        TightenOnlyAdapter::tighten(limits_for(Profile::Theatre), loose_caps);
    CHECK(tightened.max_intensity == limits_for(Profile::Theatre).max_intensity);
    CHECK(tightened.zones.size() == 1);
    CHECK(tightened.zones[0].zone == 0);
    CHECK(tightened.zones[0].max_strobe_hz == 0.0);

    Limits invalid_caps;
    invalid_caps.max_intensity = std::numeric_limits<double>::quiet_NaN();
    Director invalid_director(invalid_caps);
    decision = invalid_director.submit(Intent{0, 0.1, 0.0, 0.0});
    CHECK(decision.code == DecisionCode::UnsafeConfiguration);

    const std::size_t before_clear = theatre.audit().size();
    CHECK(before_clear > 0);
    theatre.clear_audit();
    CHECK(theatre.audit().empty());

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks << '\n';
    return 1;
}
