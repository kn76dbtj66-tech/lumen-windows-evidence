#include "lumen/audinter/audinter.hpp"

#include <algorithm>
#include <iostream>
#include <string>
#include <vector>

using lumen::audinter::AccessibilityNode;
using lumen::audinter::AnalysisReading;
using lumen::audinter::InputFilter;
using lumen::audinter::InputSpec;
using lumen::audinter::Profile;
using lumen::audinter::Registry;

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (!(expression)) {                                                  \
            ++failures;                                                       \
            std::cerr << "CHECK failed at line " << __LINE__ << ": "          \
                      << #expression << '\n';                                 \
        }                                                                     \
    } while (false)

InputSpec spec(std::string id, std::string name) {
    InputSpec result;
    result.id = std::move(id);
    result.name = std::move(name);
    return result;
}

bool hasAction(const AccessibilityNode& node, const std::string& action) {
    return std::find(node.actions.begin(), node.actions.end(), action) !=
           node.actions.end();
}

} // namespace

int main() {
    Registry registry;
    CHECK(registry.addSimulatedInput(spec("mic-a", "Studio Mic")));
    CHECK(registry.addSimulatedInput(spec("line-b", "Line Input")));
    CHECK(!registry.addSimulatedInput(spec("mic-a", "Duplicate")));
    CHECK(registry.all().size() == 2U);

    CHECK(registry.selectMany({"mic-a", "line-b"}, true));
    CHECK(registry.selectedIds().size() == 2U);
    CHECK(!registry.selectMany({"mic-a", "missing"}, false));
    CHECK(registry.selectedIds().size() == 2U);

    InputFilter filter;
    filter.text = "STUDIO";
    CHECK(registry.search(filter).size() == 1U);
    filter.text.clear();
    filter.enabledOnly = true;
    CHECK(registry.search(filter).size() == 2U);

    CHECK(registry.setCapturingMany({"mic-a", "line-b"}, true));
    CHECK(registry.setSimulatedAnalysis(
        "mic-a", AnalysisReading{-8000, -16000, 0U}));
    CHECK(!registry.setSimulatedAnalysis(
        "mic-a", AnalysisReading{-16000, -8000, 0U}));
    CHECK(registry.search(InputFilter{"", false, false, true}).size() == 2U);

    CHECK(registry.setEnabledMany({"mic-a"}, false));
    CHECK(!registry.get("mic-a")->capturing);
    CHECK(!registry.setCapturingMany({"mic-a"}, true));
    CHECK(registry.setEnabledMany({"mic-a"}, true));

    CHECK(registry.setMutedMany({"line-b"}, true));
    CHECK(!registry.setSimulatedAnalysis(
        "line-b", AnalysisReading{-1000, -2000, 0U}));
    CHECK(registry.setSimulatedAvailability("line-b", false));
    CHECK(!registry.get("line-b")->available);
    CHECK(registry.search(InputFilter{"", false, true, false}).size() == 1U);
    CHECK(registry.setSimulatedAvailability("line-b", true));

    const auto nodes = registry.accessibilitySnapshot();
    CHECK(nodes.size() == 2U);
    CHECK(hasAction(nodes.front(), "remove"));
    CHECK(hasAction(nodes.front(), "deselect"));
    CHECK(registry.performAccessibleAction("mic-a", "stop"));
    CHECK(!registry.performAccessibleAction("mic-a", "unknown"));

    Profile profile;
    profile.name = "Quiet | Room";
    profile.thresholdMilliDb = -42000;
    profile.attackMs = 25;
    profile.releaseMs = 250;
    profile.holdMs = 80;
    const std::string encoded = lumen::audinter::encodeProfile(profile);
    CHECK(!encoded.empty());

    Profile decoded;
    CHECK(lumen::audinter::decodeProfile(encoded, decoded));
    CHECK(decoded.name == profile.name);
    CHECK(decoded.thresholdMilliDb == profile.thresholdMilliDb);
    CHECK(decoded.attackMs == profile.attackMs);
    CHECK(decoded.releaseMs == profile.releaseMs);
    CHECK(decoded.holdMs == profile.holdMs);
    CHECK(registry.applyProfileMany({"mic-a", "line-b"}, decoded));
    CHECK(registry.get("line-b")->profile.name == profile.name);

    const Profile beforeInvalidDecode = decoded;
    CHECK(!lumen::audinter::decodeProfile("AUDINTER/2|00|0|1|1|0", decoded));
    CHECK(decoded.name == beforeInvalidDecode.name);
    CHECK(lumen::audinter::encodeProfile(Profile{}).size() > 0U);

    CHECK(registry.performAccessibleAction("mic-a", "remove"));
    CHECK(!registry.get("mic-a").has_value());
    CHECK(!registry.takeAnnouncements().empty());

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << '/' << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << '/' << checks << '\n';
    return 1;
}
