#include "lumen/convinter/convinter.hpp"

#include <iostream>
#include <string>
#include <vector>

using namespace lumen::convinter;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (!(expression)) {                                                  \
            ++failures;                                                       \
            std::cerr << "FAIL line " << __LINE__ << ": " #expression "\n";   \
        }                                                                     \
    } while (false)

int main() {
    int checks = 0;
    int failures = 0;

    Store store;
    const Id conversation = store.create_conversation("First");
    const Id first = store.add_message(conversation, Role::user, "Hello Lumen", 1);
    const Id second =
        store.add_message(conversation, Role::assistant, "Ready to help", 2);
    CHECK(conversation != 0);
    CHECK(first != 0 && second != 0);
    CHECK(store.conversation(conversation) != nullptr);
    CHECK(store.message(first)->role == Role::user);

    SearchFilter search;
    search.query = "LUMEN";
    CHECK(store.search(search) == std::vector<Id>{first});
    search.query.clear();
    search.role = Role::assistant;
    CHECK(store.search(search) == std::vector<Id>{second});

    store.set_selection({first, second, 999999});
    CHECK(store.selected_ids() == (std::vector<Id>{first, second}));
    CHECK(store.batch_pin(true) == 2);
    CHECK(store.batch_pin(true) == 0);
    CHECK(store.message(first)->pinned);
    CHECK(store.batch_archive(true) == 2);
    CHECK(store.search().empty());
    search.include_archived = true;
    search.role.reset();
    CHECK(store.search(search).size() == 2);
    CHECK(store.batch_delete() == 2);
    CHECK(store.message(first) == nullptr);
    CHECK(store.selected_ids().empty());

    const Id hidden = store.create_conversation("Hidden");
    CHECK(store.archive_conversation(hidden, true));
    CHECK(store.conversation_ids().size() == 1);  // First still active
    CHECK(store.conversation_ids(true).size() == 2);
    CHECK(store.rename_conversation(hidden, "Renamed"));
    CHECK(store.conversation(hidden)->title == "Renamed");

    Store input;
    const Id input_conversation = input.create_conversation("Input");
    const Id one = input.add_message(input_conversation, Role::user, "One");
    const Id two = input.add_message(input_conversation, Role::assistant, "Two");
    input.set_view({one, two, one, 999});
    CHECK(input.accessible_messages().size() == 2);

    std::vector<AccessibilityEvent> events;
    AccessibilityHooks hooks;
    hooks.announce = [&events](const AccessibilityEvent& event) {
        events.push_back(event);
    };
    input.set_accessibility_hooks(std::move(hooks));

    const InputResult down = input.handle_input(
        {InputDevice::keyboard, Key::down, PointerAction::none, 0, false, false});
    CHECK(down.handled && down.focused == one);
    const InputResult range = input.handle_input(
        {InputDevice::keyboard, Key::down, PointerAction::none, 0, true, false});
    CHECK(range.focused == two);
    CHECK(range.selected == (std::vector<Id>{one, two}));

    const InputResult control_click = input.handle_input(
        {InputDevice::mouse, Key::none, PointerAction::press, one, false, true});
    CHECK(control_click.handled);
    CHECK(control_click.selected == (std::vector<Id>{two}));

    InteractionProfile touch_profile;
    touch_profile.touch_tap_toggles = true;
    input.set_profile(touch_profile);
    input.set_selection({});
    const InputResult tap_on = input.handle_input(
        {InputDevice::touch, Key::none, PointerAction::press, one, false, false});
    const InputResult tap_off = input.handle_input(
        {InputDevice::touch, Key::none, PointerAction::press, one, false, false});
    CHECK(tap_on.selected == (std::vector<Id>{one}));
    CHECK(tap_off.selected.empty());

    const auto accessible = input.accessible_messages();
    CHECK(accessible.size() == 2);
    CHECK(accessible[0].position == 1 && accessible[0].set_size == 2);
    CHECK(!events.empty());

    InteractionProfile profile;
    profile.name = "night\nshift";
    profile.wrap_navigation = false;
    profile.range_select_on_shift = true;
    profile.toggle_select_on_control = false;
    profile.touch_tap_toggles = true;
    profile.announce_focus = false;
    const std::string encoded = encode_profile(profile);
    const auto decoded = decode_profile(encoded);
    CHECK(decoded.has_value());
    CHECK(decoded && decoded->name == profile.name);
    CHECK(decoded && decoded->wrap_navigation == profile.wrap_navigation);
    CHECK(decoded && decoded->range_select_on_shift ==
                         profile.range_select_on_shift);
    CHECK(decoded && decoded->toggle_select_on_control ==
                         profile.toggle_select_on_control);
    CHECK(decoded && decoded->touch_tap_toggles == profile.touch_tap_toggles);
    CHECK(decoded && decoded->announce_focus == profile.announce_focus);
    CHECK(!decode_profile("bad").has_value());

    std::cout << (failures == 0 ? "CHECK PASS " : "CHECK FAIL ")
              << (checks - failures) << "/" << checks << "\n";
    return failures == 0 ? 0 : 1;
}
