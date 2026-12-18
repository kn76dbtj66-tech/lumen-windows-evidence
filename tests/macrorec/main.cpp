#include "lumen/macrorec/macrorec.hpp"

#include <array>
#include <cstddef>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

std::size_t checks = 0U;
std::size_t failures = 0U;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (!(expression)) {                                                  \
            ++failures;                                                       \
            std::cerr << "CHECK failed at line " << __LINE__ << ": "          \
                      << #expression << '\n';                                 \
        }                                                                     \
    } while (false)

}  // namespace

int main() {
    using lumen::macrorec::Macro;

    Macro macro;
    CHECK(macro.record(100U, "cue", "A"));
    CHECK(macro.record(130U, "fade", "B"));
    CHECK(macro.insert(1U, {110U, "level", "A|\nB"}));
    CHECK(macro.retime(2U, 125U));
    CHECK(macro.reorder(2U, 0U));
    CHECK(macro.steps()[0U].command == "fade");
    CHECK(macro.steps()[1U].command == "cue");
    CHECK(macro.steps()[2U].command == "level");

    const auto plan = macro.playback_plan(2U);
    CHECK(plan.size() == 6U);
    CHECK(plan[0U].at_ms == 0U);
    CHECK(plan[1U].at_ms == 0U);
    CHECK(plan[2U].at_ms == 10U);
    CHECK(plan[3U].at_ms == 11U);
    CHECK(plan[4U].at_ms == 11U);
    CHECK(plan[5U].at_ms == 21U);
    CHECK(plan[3U].loop_index == 1U);
    CHECK(plan[3U].step_index == 0U);

    CHECK(macro.erase(1U));
    CHECK(macro.size() == 2U);

    Macro safety;
    const std::array<std::string_view, 4U> unsafe_commands{
        "dmx.tx", "fixture.rdm.read", "laser.fire", "blackout-bypass"};
    for (const std::string_view command : unsafe_commands) {
        CHECK(!safety.record(1U, std::string(command)));
    }
    CHECK(safety.empty());
    CHECK(safety.record(2U, "blackout"));
    CHECK(safety.size() == 1U);

    const std::string encoded = macro.encode();
    Macro decoded;
    CHECK(Macro::decode(encoded, decoded));
    CHECK(decoded.encode() == encoded);
    CHECK(decoded.steps()[1U].payload == "A|\nB");

    Macro unchanged;
    CHECK(unchanged.record(9U, "safe"));
    const std::string before_rejected_decode = unchanged.encode();
    const std::string unsafe_encoded =
        "LUMEN-MACROREC-1\n1\n0\n7\nlaser.x\n0\n\n";
    CHECK(!Macro::decode(unsafe_encoded, unchanged));
    CHECK(unchanged.encode() == before_rejected_decode);
    CHECK(!Macro::decode("not-a-macro", unchanged));

    bool zero_loop_rejected = false;
    try {
        static_cast<void>(macro.playback_plan(0U));
    } catch (const std::invalid_argument&) {
        zero_loop_rejected = true;
    }
    CHECK(zero_loop_rejected);

    if (failures == 0U) {
        std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
        return 0;
    }

    std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks
              << '\n';
    return 1;
}
