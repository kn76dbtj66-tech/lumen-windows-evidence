#include "lumen/testinter/testinter.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

using namespace lumen::testinter;

namespace {
int checks = 0;
int failures = 0;

void check(bool condition, const char* expression) {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL " << expression << '\n';
    }
}
}  // namespace

#define CHECK(expression) check((expression), #expression)

int main() {
    ResultRegistry registry;
    Result unit{"unit-1", "Registry basics", "core", ResultKind::Test,
                Status::Pass, std::nullopt, {"core"}};
    Result benchmark{"bench-1", "Search timing", "perf",
                     ResultKind::Benchmark, Status::Pass, 2.5, {"fast"}};
    Result security{"sec-1", "Profile decode", "security",
                    ResultKind::Security, Status::Fail, std::nullopt, {}};

    CHECK(registry.upsert(unit));
    CHECK(registry.upsert(benchmark));
    CHECK(registry.upsert(security));
    CHECK(!registry.upsert(Result{"", "bad", "", ResultKind::Test}));
    CHECK(!registry.upsert(Result{"bad-time", "bad", "",
                                  ResultKind::Benchmark, Status::Pass,
                                  std::numeric_limits<double>::infinity()}));
    CHECK(registry.size() == 3);
    CHECK(registry.find("bench-1") != nullptr);
    CHECK(registry.all().front().id == "bench-1");

    Filter filter;
    filter.query = "SEARCH";
    filter.kind = ResultKind::Benchmark;
    CHECK(registry.search(filter).size() == 1);
    filter.status = Status::Fail;
    CHECK(registry.search(filter).empty());

    const std::vector<std::string> batch{"unit-1", "sec-1", "unit-1",
                                         "missing"};
    CHECK(registry.batch_set_status(batch, Status::Skip) == 3);
    CHECK(registry.find("sec-1")->status == Status::Skip);
    CHECK(registry.batch_add_tag(batch, "reviewed") == 2);
    CHECK(registry.batch_add_tag(batch, "reviewed") == 0);
    CHECK(registry.erase("sec-1"));
    CHECK(!registry.erase("sec-1"));

    const std::vector<std::string> visible{"alpha", "beta", "gamma"};
    SelectionModel selection;
    selection.select_range("alpha", "gamma", visible);
    CHECK(selection.selected().size() == 3);
    selection.toggle("beta");
    CHECK(!selection.contains("beta"));
    selection.select_only("alpha");
    CHECK(selection.contains("alpha"));
    CHECK(selection.anchor() == "alpha");

    AccessibilityHooks accessibility;
    InputModel input;
    InputEvent key_down;
    key_down.key = Key::ArrowDown;
    CHECK(input.handle(key_down, visible, selection, &accessibility).command ==
          InputCommand::FocusChanged);
    CHECK(input.focused_id() == "alpha");

    InputEvent space;
    space.key = Key::Space;
    CHECK(input.handle(space, visible, selection, &accessibility).command ==
          InputCommand::SelectionChanged);
    CHECK(!selection.contains("alpha"));  // Space toggles off
    input.handle(space, visible, selection, &accessibility);
    CHECK(selection.contains("alpha"));  // Space toggles back on

    InputEvent tab;
    tab.key = Key::Tab;
    input.handle(tab, visible, selection, &accessibility);
    CHECK(input.focused_id() == "beta");
    tab.shift = true;
    input.handle(tab, visible, selection, &accessibility);
    CHECK(input.focused_id() == "alpha");

    InputEvent mouse;
    mouse.device = InputDevice::Mouse;
    mouse.pointer = PointerAction::Click;
    mouse.target = "beta";
    mouse.shift = true;
    CHECK(input.handle(mouse, visible, selection, &accessibility).command ==
          InputCommand::SelectionChanged);
    CHECK(selection.contains("beta"));

    InputEvent touch;
    touch.device = InputDevice::Touch;
    touch.touch = TouchAction::LongPress;
    touch.target = "gamma";
    input.handle(touch, visible, selection, &accessibility);
    CHECK(selection.contains("gamma"));
    touch.touch = TouchAction::DoubleTap;
    CHECK(input.handle(touch, visible, selection, &accessibility).command ==
          InputCommand::Activate);

    InputEvent search;
    search.key = Key::Search;
    CHECK(input.handle(search, visible, selection, &accessibility).command ==
          InputCommand::SearchStarted);
    CHECK(input.search_active());
    InputEvent escape;
    escape.key = Key::Escape;
    input.handle(escape, visible, selection, &accessibility);
    CHECK(selection.empty());
    CHECK(input.handle(escape, visible, selection, &accessibility).command ==
          InputCommand::SearchCleared);
    CHECK(!input.search_active());
    CHECK(!accessibility.events().empty());

    Profile profile{"query\nwith delimiters: 42", ResultKind::Security,
                    Status::Fail, "alpha", {"gamma", "beta", "beta"}};
    const auto encoded = encode_profile(profile);
    const auto decoded = decode_profile(encoded);
    CHECK(decoded.has_value());
    CHECK(decoded->query == profile.query);
    CHECK(decoded->kind == profile.kind);
    CHECK(decoded->status == profile.status);
    CHECK(decoded->focused_id == profile.focused_id);
    CHECK(decoded->selected_ids.size() == 2);
    CHECK(decoded->selected_ids[0] == "beta");
    CHECK(!decode_profile("LTP1\ninvalid"));
    CHECK(!decode_profile(encoded + "trailing"));

    std::cout << (failures == 0 ? "PASS " : "FAIL ")
              << checks - failures << "/" << checks << '\n';
    return failures == 0 ? 0 : 1;
}

#undef CHECK
