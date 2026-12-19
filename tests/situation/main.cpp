#include "lumen/situation/situation.hpp"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

namespace {

int checks = 0;
int passed = 0;

#define CHECK(expression)                                                   \
    do {                                                                    \
        ++checks;                                                           \
        if (expression) {                                                   \
            ++passed;                                                       \
        } else {                                                            \
            std::cerr << "CHECK FAIL " << __LINE__ << ": " #expression     \
                      << '\n';                                              \
        }                                                                   \
    } while (false)

} // namespace

int main() {
    using lumen::situation::Slot;
    using lumen::situation::Situation;

    const auto extracted = lumen::situation::understand({
        "theatre",
        "phase:doors",
        "audience:families",
        "constraint:no strobe",
        "mood:celebratory",
        "venue:club",
        "no-flash",
        "unknown-tag"
    });

    CHECK(extracted.venue_type == "theater");
    CHECK(extracted.event_phase == "doors");
    CHECK(extracted.audience == "families");
    CHECK(extracted.mood == "celebratory");
    CHECK(extracted.constraints.size() == 1);
    CHECK(extracted.constraints.front() == "no-strobe");

    const Situation empty;
    const auto empty_state = lumen::situation::completeness(empty);
    CHECK(empty_state.filled_slots == 0);
    CHECK(empty_state.total_slots == 5);
    CHECK(empty_state.score == 0.0);
    CHECK(empty_state.missing_slots.size() == 5);

    const auto questions = lumen::situation::clarifying_questions(empty);
    CHECK(questions.size() == 5);
    CHECK(questions.front().slot == Slot::venue_type);
    CHECK(questions.back().slot == Slot::mood);

    const auto complete = lumen::situation::understand({
        "venue:warehouse",
        "event_phase:performance",
        "audience:standing",
        "constraint:no strobe",
        "constraint:low power",
        "mood:dramatic"
    });
    const auto complete_state = lumen::situation::completeness(complete);
    CHECK(complete_state.filled_slots == 5);
    CHECK(complete_state.missing_slots.empty());
    CHECK(std::abs(complete_state.score - 1.0) < 0.000001);
    CHECK(lumen::situation::clarifying_questions(complete).empty());

    const auto partial = lumen::situation::understand({"venue:club"});
    const auto partial_state = lumen::situation::completeness(partial);
    CHECK(partial_state.filled_slots == 1);
    CHECK(std::abs(partial_state.score - 0.2) < 0.000001);
    CHECK(partial_state.missing_slots[0] == Slot::event_phase);

    Situation special = complete;
    special.mood = "quiet = calm\nsoft";
    special.constraints.push_back("no%strobe");
    const std::string encoded = lumen::situation::encode(special);
    std::string error;
    const auto decoded = lumen::situation::decode(encoded, &error);
    CHECK(decoded.has_value());
    CHECK(error.empty());
    CHECK(decoded.has_value() && decoded->mood == special.mood);
    CHECK(decoded.has_value() && decoded->constraints == special.constraints);
    CHECK(decoded.has_value() &&
          lumen::situation::encode(*decoded) == encoded);

    const auto bad_header =
        lumen::situation::decode("LUMEN-SITUATION/2\n", &error);
    CHECK(!bad_header.has_value());
    CHECK(!error.empty());

    const auto bad_escape = lumen::situation::decode(
        "LUMEN-SITUATION/1\nvenue_type=%XZ\n", &error);
    CHECK(!bad_escape.has_value());

    const auto missing_field = lumen::situation::decode(
        "LUMEN-SITUATION/1\nvenue_type=club\n", &error);
    CHECK(!missing_field.has_value());

    CHECK(lumen::situation::slot_name(Slot::constraints) == "constraints");

    std::cout << "CHECK PASS " << passed << "/" << checks << '\n';
    return passed == checks ? 0 : 1;
}
