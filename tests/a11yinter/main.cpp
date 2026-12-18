#include "lumen/a11yinter/a11yinter.hpp"

#include <iostream>
#include <string>
#include <vector>

using namespace lumen::a11yinter;

int main()
{
    int checks = 0;
    int failures = 0;
#define CHECK(expr)                                                           \
    do {                                                                      \
        ++checks;                                                             \
        if (!(expr)) {                                                        \
            ++failures;                                                       \
            std::cerr << "CHECK FAIL " << checks << ": " << #expr << '\n';    \
        }                                                                     \
    } while (false)

    Registry registry;
    std::vector<AccessibilityEvent> events;
    registry.setAccessibilityHook(
        [&events](const AccessibilityEvent& event) { events.push_back(event); });

    CHECK(registry.add({"save", "Save", "Store changes", "Save tips", "button",
                        "Save changes", "Activate to save", "en-US", true}));
    CHECK(registry.add({"open", "Open", "Open a project", "Opening tips",
                        "button", "Open project", "Choose a project", "en-US",
                        true}));
    CHECK(registry.add({"help", "Help", "Read help", "", "link", "Help",
                        "Open help", "en-US", true}));
    CHECK(!registry.add({"save", "Duplicate", "", "", "button", "", "", "",
                         true}));
    CHECK(registry.get("open") != nullptr);
    CHECK(registry.get("missing") == nullptr);

    CHECK(registry.search({"store", "en-US", true}).size() == 1);
    CHECK(registry.search({"save", "fr-FR", std::nullopt}).empty());
    CHECK(registry.search({"", "", false}).empty());

    auto result = registry.dispatch({InputKind::KeyTab, ""});
    CHECK(result.handled && result.focusedId == "help");
    result = registry.dispatch({InputKind::KeyShiftTab, ""});
    CHECK(result.handled && result.focusedId == "save");
    result = registry.dispatch({InputKind::KeyEnter, ""});
    CHECK(result.activatedId == "save");
    CHECK(!events.empty());
    CHECK(events.back().kind == AccessibilityEvent::Kind::Activate);
    CHECK(events.back().text == "Activate to save");

    result = registry.dispatch({InputKind::MouseSelect, "open"});
    CHECK(result.handled && result.selectionChanged);
    result = registry.dispatch({InputKind::TouchLongPress, "help"});
    CHECK(result.handled && result.selectionChanged);
    CHECK((registry.selected() == std::vector<std::string>{"help", "open"}));

    registry.selectAll({"save", "", std::nullopt});
    CHECK((registry.selected() == std::vector<std::string>{"save"}));
    CHECK(registry.batchSetEnabled(false) == 1);
    CHECK(registry.search({"", "", false}).size() == 1);
    CHECK(!registry.focus("save"));
    CHECK(registry.batchSetEnabled(true) == 1);

    Profile profile;
    CHECK(registry.batchCompleteOnboarding(profile) == 1);
    CHECK((profile.completedOnboarding == std::vector<std::string>{"save"}));
    CHECK(registry.batchCompleteOnboarding(profile) == 0);
    CHECK(registry.batchResetOnboarding(profile) == 1);
    CHECK(profile.completedOnboarding.empty());

    result = registry.dispatch({InputKind::KeyEscape, ""});
    CHECK(result.handled && result.selectionChanged);
    CHECK(registry.selected().empty());
    CHECK(registry.remove("help"));
    CHECK(!registry.remove("help"));

    Profile source;
    source.locale = "it-IT";
    source.screenReader = true;
    source.highContrast = true;
    source.reducedMotion = true;
    source.touchTargetScale = 125;
    source.completedOnboarding = {"step/2", "step 1", "step/2"};
    const auto encoded = encodeProfile(source);
    CHECK(!encoded.empty());
    const auto decoded = decodeProfile(encoded);
    CHECK(decoded.has_value());
    CHECK(decoded->locale == source.locale);
    CHECK(decoded->screenReader && decoded->highContrast);
    CHECK(decoded->reducedMotion && decoded->touchTargetScale == 125);
    CHECK((decoded->completedOnboarding ==
           std::vector<std::string>{"step 1", "step/2"}));
    CHECK(!decodeProfile("bad").has_value());
    source.touchTargetScale = 301;
    CHECK(encodeProfile(source).empty());

    if (failures == 0)
        std::cout << "CHECK PASS " << checks << '/' << checks << '\n';
    else
        std::cout << "CHECK FAIL " << (checks - failures) << '/' << checks
                  << '\n';
    return failures == 0 ? 0 : 1;
}
