#include "lumen/tccue/tccue.hpp"

#include <iostream>
#include <string>
#include <vector>

namespace {

int checks = 0;
int failures = 0;

#define CHECK(...)                                                   \
    do {                                                                    \
        ++checks;                                                           \
        if (!(__VA_ARGS__)) {                                                \
            ++failures;                                                     \
            std::cerr << "FAIL line " << __LINE__ << ": " #__VA_ARGS__ "\n"; \
        }                                                                   \
    } while (false)

using lumen::tccue::Cue;
using lumen::tccue::Engine;
using lumen::tccue::Frame;
using lumen::tccue::MissedCuePolicy;
using lumen::tccue::Rate;
using lumen::tccue::TriggeredCue;

void test_codec() {
    const Rate film{24, false};
    CHECK(lumen::tccue::encode(24 * 3661 + 7, film) == "01:01:01:07");
    CHECK(lumen::tccue::decode("01:01:01:07", film) == 24 * 3661 + 7);
    CHECK(!lumen::tccue::decode("01:61:01:07", film).has_value());
    CHECK(lumen::tccue::encode(-1, film).empty());

    const Rate drop{30, true};
    CHECK(lumen::tccue::encode(1798, drop) == "00:00:59;28");
    CHECK(lumen::tccue::encode(1800, drop) == "00:01:00;02");
    CHECK(lumen::tccue::decode("00:01:00;02", drop) == 1800); // coordinator fix: DF minute1 starts at real frame 1800
    CHECK(!lumen::tccue::decode("00:01:00;01", drop).has_value());
    CHECK(!lumen::tccue::decode("00:01:00:02", drop).has_value());
    CHECK(!Rate{29, true}.valid());
}

void test_crossing_preroll_and_rearm() {
    Engine engine(10);
    std::string error;
    CHECK(engine.set_cues({Cue{"a", 100, true}, Cue{"b", 200, true}},
                          &error));
    CHECK(error.empty());
    CHECK(engine.arm(80));
    CHECK(engine.update(89).empty());

    std::vector<TriggeredCue> fired = engine.update(90);
    CHECK(fired.size() == 1U);
    CHECK(fired[0].cue_id == "a");
    CHECK(fired[0].cue_frame == 100);
    CHECK(fired[0].trigger_frame == 90);

    CHECK(engine.update(50).empty());
    CHECK(engine.update(90).empty());
    fired = engine.update(190);
    CHECK(fired.size() == 1U);
    CHECK(fired[0].cue_id == "b");

    CHECK(engine.update(150).empty());
    CHECK(engine.update(190).empty());
    CHECK(engine.arm(150));
    fired = engine.update(190);
    CHECK(fired.size() == 1U);
    CHECK(fired[0].cue_id == "b");

    engine.disarm();
    CHECK(!engine.armed());
    CHECK(engine.update(250).empty());
}

void test_missed_policies() {
    const std::vector<Cue> cues{Cue{"a", 10, true}, Cue{"b", 20, true}};

    Engine all;
    CHECK(all.set_cues(cues));
    CHECK(all.arm(0));
    CHECK(all.update(25).size() == 2U);

    Engine latest;
    latest.set_missed_policy(MissedCuePolicy::fire_latest);
    CHECK(latest.set_cues(cues));
    CHECK(latest.arm(0));
    const std::vector<TriggeredCue> latest_fired = latest.update(25);
    CHECK(latest_fired.size() == 1U);
    CHECK(latest_fired[0].cue_id == "b");

    Engine skip;
    skip.set_missed_policy(MissedCuePolicy::skip);
    CHECK(skip.set_cues(cues));
    CHECK(skip.arm(0));
    CHECK(skip.update(25).empty());
    CHECK(skip.update(30).empty());
    CHECK(skip.arm(0));
    const std::vector<TriggeredCue> exact = skip.update(10);
    CHECK(exact.size() == 1U);
    CHECK(exact[0].cue_id == "a");
}

void test_chase_and_validation() {
    Engine engine;
    CHECK(engine.set_cues(
        {Cue{"first", 10, true}, Cue{"second", 20, true},
         Cue{"third", 30, true}}));
    engine.set_chase(true);

    std::vector<TriggeredCue> chased;
    CHECK(engine.arm(25, &chased));
    CHECK(chased.size() == 1U);
    CHECK(chased[0].cue_id == "second");
    CHECK(chased[0].chased);
    CHECK(engine.update(30).size() == 1U);
    CHECK(engine.update(0).empty());
    CHECK(engine.update(10).empty());

    const std::size_t original_size = engine.cues().size();
    std::string error;
    CHECK(!engine.set_cues(
        {Cue{"duplicate", 1, true}, Cue{"duplicate", 2, true}}, &error));
    CHECK(!error.empty());
    CHECK(engine.cues().size() == original_size);
    CHECK(!engine.set_cues({Cue{"negative", -1, true}}, &error));
    CHECK(engine.cues().size() == original_size);
    CHECK(!engine.set_preroll(-1));
    CHECK(engine.set_preroll(5));
    CHECK(engine.preroll() == 5);
}

}  // namespace

int main() {
    test_codec();
    test_crossing_preroll_and_rearm();
    test_missed_policies();
    test_chase_and_validation();

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks << '\n';
    return 1;
}
