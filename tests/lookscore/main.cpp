#include "lumen/lookscore/lookscore.hpp"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (!(expression)) {                                                  \
            ++failures;                                                       \
            std::cerr << "CHECK failed at line " << __LINE__ << ": "          \
                      << #expression << '\n';                                  \
        }                                                                     \
    } while (false)

bool in_range(double value) {
    return std::isfinite(value) && value >= 0.0 && value <= 100.0;
}

}  // namespace

int main() {
    using namespace lumen::lookscore;

    const Score empty = score({}, Viewpoint{});
    CHECK(!empty.has_data);
    CHECK(empty.total == 0.0);
    CHECK(empty.fixtures.empty());

    std::vector<Fixture> look{
        {"left", {-2.0, 5.0, 5.0}, {-2.0, 0.0, 0.0},
         {1.0, 0.1, 0.1}, 0.65, 0.8, 30.0, true},
        {"center", {0.0, 5.0, 5.0}, {0.0, 0.0, 0.0},
         {0.1, 1.0, 0.2}, 0.55, 0.8, 25.0, true},
        {"right", {2.0, 5.0, 5.0}, {2.0, 0.0, 0.0},
         {0.1, 0.2, 1.0}, 0.60, 0.8, 35.0, true},
        {"off-view", {80.0, 5.0, 5.0}, {80.0, 0.0, 0.0},
         {1.0, 1.0, 1.0}, 0.90, 0.40, 20.0, true},
    };

    Viewpoint view;
    view.position = {0.0, 2.0, 10.0};
    view.look_at = {0.0, 0.0, 0.0};
    const Score first = score(look, view);
    const Score repeated = score(look, view);

    CHECK(first.has_data);
    CHECK(first.fixtures.size() == look.size());
    CHECK(first.total == repeated.total);
    CHECK(in_range(first.total));
    CHECK(in_range(first.composition));
    CHECK(in_range(first.coverage));
    CHECK(in_range(first.visibility));
    CHECK(in_range(first.color_harmony));
    CHECK(in_range(first.color_contrast));
    CHECK(in_range(first.intensity_balance));
    CHECK(first.fixtures[1].visible);
    CHECK(first.fixtures[1].visibility > 0.0);
    CHECK(first.fixtures[3].visibility == 0.0);
    CHECK(first.fixtures[0].energy_share_percent > 0.0);
    CHECK(!first.suggestions.empty());

    bool found_tighten_only_cap = false;
    for (const Suggestion& suggestion : first.suggestions) {
        CHECK(suggestion.recommended_intensity_cap <= suggestion.current_intensity);
        CHECK(suggestion.rank > 0);
        if (suggestion.fixture_id == "off-view") {
            found_tighten_only_cap =
                suggestion.recommended_intensity_cap <= 0.40;
        }
    }
    CHECK(found_tighten_only_cap);

    const Score disabled = score(
        {Fixture{"dark", {0.0, 0.0, 0.0}, {0.0, 0.0, 0.0},
                 {1.0, 1.0, 1.0}, 1.0, 1.0, 25.0, false}},
        view);
    CHECK(!disabled.has_data);
    CHECK(disabled.total == 0.0);

    Options no_advice;
    no_advice.maximum_suggestions = 0;
    CHECK(score(look, view, no_advice).suggestions.empty());

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks << '\n';
    return 1;
}
