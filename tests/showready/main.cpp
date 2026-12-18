#include "lumen/showready/showready.hpp"

#include <iostream>
#include <string>
#include <vector>

using namespace lumen::showready;

namespace {

Show makeReadyShow() {
    Show show;
    show.id = "main";
    show.name = "Main show";
    show.items = standardChecklist();
    for (ChecklistItem& item : show.items) {
        item.status = item.critical ? Status::Pass : Status::Warn;
    }
    return show;
}

}  // namespace

int main() {
    int checks = 0;
    int passed = 0;
#define CHECK(expression)                         \
    do {                                          \
        ++checks;                                 \
        if (expression) {                         \
            ++passed;                             \
        } else {                                  \
            std::cerr << "CHECK FAILED: "         \
                      << #expression << '\n';     \
        }                                         \
    } while (false)

    CHECK(!kPhysicalOutputEnabled);

    Show ready = makeReadyShow();
    const Evaluation readyResult = evaluate(ready);
    CHECK(readyResult.ready);
    CHECK(readyResult.pass == 6);
    CHECK(readyResult.warn == 3);
    CHECK(readyResult.blockers.empty());

    ready.items[0].status = Status::Warn;
    CHECK(!evaluate(ready).ready);
    ready.items[0].status = Status::Pass;

    Show missing = makeReadyShow();
    missing.items.erase(
        missing.items.begin(),
        missing.items.begin() + static_cast<std::ptrdiff_t>(missing.items.size()));
    CHECK(!evaluate(missing).ready);
    CHECK(evaluate(missing).pending == 6);

    Show unsafe = makeReadyShow();
    unsafe.demoMode = false;
    CHECK(!isValidShow(unsafe));
    CHECK(!evaluate(unsafe).ready);

    Show encodedShow;
    encodedShow.id = "s|1";
    encodedShow.name = "Night\nRun";
    encodedShow.items = {
        {"z", "Zed", false, Status::Warn, "detail|line"},
        {"a", "Alpha", true, Status::Pass, ""},
    };
    encodedShow.fixtures = {
        {"f2", "Beta", {"front"}, true},
        {"f1", "Alpha", {"cyan", "blue"}, false},
    };

    const std::string encoded = encode(encodedShow);
    const std::string expected =
        "LUMEN_SHOWREADY_V1\n"
        "SHOW|s%7C1|Night%0ARun|1\n"
        "ITEM|a|Alpha|1|pass|\n"
        "ITEM|z|Zed|0|warn|detail%7Cline\n"
        "FIXTURE|f1|Alpha|0|blue,cyan\n"
        "FIXTURE|f2|Beta|1|front\n";
    CHECK(encoded == expected);

    Show decoded;
    CHECK(decode(encoded, decoded));
    CHECK(decoded.id == "s|1");
    CHECK(decoded.name == "Night\nRun");
    CHECK(decoded.items.size() == 2);
    CHECK(decoded.items[0].id == "a");
    CHECK(decoded.items[1].detail == "detail|line");
    CHECK(decoded.fixtures.size() == 2);
    CHECK(decoded.fixtures[0].id == "f1");
    CHECK(decoded.fixtures[0].tags.size() == 2);
    CHECK(decoded.fixtures[0].tags[0] == "blue");
    CHECK(encode(decoded) == encoded);

    const Show unchanged = decoded;
    CHECK(!decode("not a show", decoded));
    CHECK(decoded == unchanged);
    CHECK(encode(unsafe).empty());

    Registry registry;
    Show registered = makeReadyShow();
    registered.fixtures = {
        {"f2", "Amber", {"wash"}, false},
        {"b", "Shared", {"wash"}, false},
        {"a", "Shared", {"wash"}, false},
        {"f3", "Blue", {"wash"}, true},
    };
    CHECK(registry.upsertShow(registered));
    CHECK(registry.find("main") != nullptr);

    FixtureQuery fixtureQuery;
    fixtureQuery.text = "WASH";
    fixtureQuery.tested = false;
    fixtureQuery.sortBy = FixtureSort::Name;
    fixtureQuery.descending = true;
    const std::vector<Fixture> foundFixtures =
        registry.searchFixtures("main", fixtureQuery);
    CHECK(foundFixtures.size() == 3);
    CHECK(foundFixtures[0].id == "a");
    CHECK(foundFixtures[1].id == "b");
    CHECK(foundFixtures[2].id == "f2");

    Fixture copied = foundFixtures[0];
    copied.tags.push_back("changed");
    CHECK(registry.find("main")->fixtures[0].tags.size() == 1);

    const std::vector<Fixture> incoming = {
        {"f2", "", {"green"}, true},
        {"f1", "New fixture", {"new"}, false},
    };
    CHECK(registry.mergeFixtures("main", incoming));
    const Show* merged = registry.find("main");
    CHECK(merged->fixtures.front().id == "a");
    const auto mergedAmber = registry.searchFixtures("main", FixtureQuery{});
    CHECK(mergedAmber.size() == 5);
    CHECK(mergedAmber[0].id == "f2");
    CHECK(merged->fixtures[3].id == "f2");
    CHECK(merged->fixtures[3].name == "Amber");
    CHECK(merged->fixtures[3].tested);
    CHECK(merged->fixtures[3].tags.size() == 2);
    CHECK(merged->fixtures[3].tags[0] == "green");
    CHECK(merged->fixtures[3].tags[1] == "wash");

    CHECK(registry.searchShows("green").size() == 1);
    CHECK(registry.searchShows("missing").empty());

    ItemQuery itemQuery;
    itemQuery.text = "audio";
    itemQuery.status = Status::Warn;
    itemQuery.critical = false;
    const std::vector<ChecklistItem> audioItems =
        registry.searchItems("main", itemQuery);
    CHECK(audioItems.size() == 1);
    CHECK(audioItems[0].id == "audio_input");
    CHECK(registry.setItemStatus("main", "audio_input", Status::Pass, "ready"));
    CHECK(registry.searchItems("main", itemQuery).empty());
    CHECK(!registry.setItemStatus("main", "missing", Status::Pass));

    Registry catalog;
    Show target = makeReadyShow();
    target.id = "target";
    CHECK(catalog.upsertShow(target));

    ChecklistItem updatedPatch{"patch_complete", "Patch checked", true,
                               Status::Pending, "template default"};
    ChecklistItem customItem{"custom", "Custom item", false,
                             Status::Pending, ""};
    const std::vector<ChecklistItem> templateItems{updatedPatch, customItem};
    CHECK(catalog.setTemplate("compact", templateItems));
    CHECK(catalog.applyTemplate("target", "compact"));
    const Show* templated = catalog.find("target");
    CHECK(templated->items.size() == 2);
    CHECK(templated->items[0].id == "custom");
    CHECK(templated->items[1].label == "Patch checked");
    CHECK(templated->items[1].status == Status::Pass);
    CHECK(templated->items[1].detail.empty());
    CHECK(!catalog.applyTemplate("target", "unknown"));

    ChecklistItem presetItem{"backup_saved", "Backup saved", true,
                              Status::Fail, "snapshot"};
    const std::vector<ChecklistItem> presetItems{presetItem};
    CHECK(catalog.savePreset("preflight", presetItems));
    CHECK(catalog.applyPreset("target", "preflight"));
    const Show* presetShow = catalog.find("target");
    CHECK(presetShow->items.size() == 1);
    CHECK(presetShow->items[0].status == Status::Fail);
    CHECK(presetShow->items[0].detail == "snapshot");

    CHECK(registry.eraseShow(std::string_view("main")));
    CHECK(registry.find("main") == nullptr);

    if (passed == checks) {
        std::cout << "CHECK PASS " << passed << "/" << checks << '\n';
    } else {
        std::cout << "CHECK FAIL " << passed << "/" << checks << '\n';
    }
    return passed == checks ? 0 : 1;
#undef CHECK
}
