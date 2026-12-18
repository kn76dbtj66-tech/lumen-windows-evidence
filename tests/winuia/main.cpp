#include "lumen/winuia/winuia.hpp"

#include <iostream>
#include <string>
#include <vector>

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                    \
    do {                                                                     \
        ++checks;                                                            \
        if (!(expression)) {                                                 \
            ++failures;                                                      \
            std::cerr << "FAIL: " << #expression << '\n';                   \
        }                                                                    \
    } while (false)

lumen::winuia::Node make_node(
    std::uint32_t id,
    std::uint32_t parent_id,
    lumen::winuia::ControlType type,
    std::string name) {
    lumen::winuia::Node node;
    node.id = id;
    node.parent_id = parent_id;
    node.control_type = type;
    node.name = std::move(name);
    return node;
}

} // namespace

int main() {
    using namespace lumen::winuia;

    CHECK(parse_control_type("Window") == ControlType::Window);
    CHECK(!parse_control_type("NotAControl").has_value());
    CHECK(parse_pattern("Invoke") == Pattern::Invoke);
    CHECK(supports_pattern(ControlType::Button, Pattern::Invoke));
    CHECK(!supports_pattern(ControlType::Text, Pattern::Invoke));

    Tree tree;
    Node root = make_node(1, 0, ControlType::Window, "Lumen");
    CHECK(tree.add(std::move(root)));

    Node button = make_node(2, 1, ControlType::Button, "Save");
    button.automation_id = "save\tbutton";
    button.help_text = "Save the current scene\nwhen ready.";
    button.focusable = true;
    button.focused = true;
    button.tab_index = 2;
    button.patterns = {Pattern::Invoke};
    CHECK(tree.add(std::move(button)));

    Node edit = make_node(3, 1, ControlType::Edit, "Title");
    edit.focusable = true;
    edit.tab_index = 1;
    edit.patterns = {Pattern::Value, Pattern::Text};
    CHECK(tree.add(std::move(edit)));

    Node disabled = make_node(4, 1, ControlType::Button, "Disabled");
    disabled.focusable = true;
    disabled.enabled = false;
    disabled.tab_index = 0;
    disabled.patterns = {Pattern::Invoke};
    CHECK(tree.add(std::move(disabled)));

    std::string error;
    CHECK(tree.validate(&error));
    CHECK(error.empty());
    CHECK(tree.focus_order() == std::vector<std::uint32_t>({3, 2}));
    CHECK(tree.focused_id() == std::optional<std::uint32_t>(2));
    CHECK(tree.find(3) != nullptr);
    CHECK(tree.find(99) == nullptr);

    const auto encoded = tree.encode(&error);
    CHECK(encoded.has_value());
    CHECK(encoded.has_value() &&
          encoded->find("%09") != std::string::npos);
    CHECK(encoded.has_value() &&
          encoded->find("%0A") != std::string::npos);

    if (encoded.has_value()) {
        const auto decoded = Tree::decode(*encoded, &error);
        CHECK(decoded.has_value());
        CHECK(decoded.has_value() && decoded->validate());
        CHECK(decoded.has_value() &&
              decoded->focus_order() == std::vector<std::uint32_t>({3, 2}));
        const auto reencoded =
            decoded.has_value() ? decoded->encode() : std::nullopt;
        CHECK(reencoded == encoded);
    } else {
        CHECK(false);
        CHECK(false);
        CHECK(false);
        CHECK(false);
    }

    CHECK(!Tree::decode("LUMEN-UIA-TREE\t2\n").has_value());
    CHECK(!Tree::decode(
               "LUMEN-UIA-TREE\t1\n1\t0\tWindow\t0\t1\t0\t0\tbad%Q0\t\t\t\n")
               .has_value());

    Tree invalid_parent;
    CHECK(invalid_parent.add(make_node(1, 7, ControlType::Window, "Bad root")));
    CHECK(!invalid_parent.validate(&error));
    CHECK(!error.empty());

    Tree duplicate;
    CHECK(duplicate.add(make_node(1, 0, ControlType::Window, "Root")));
    CHECK(!duplicate.add(make_node(1, 0, ControlType::Window, "Duplicate")));

    NarratorQueue queue;
    CHECK(queue.empty());
    CHECK(!queue.enqueue(1, ""));
    CHECK(queue.enqueue(
        2, "Save button", AnnouncementPriority::Assertive));
    CHECK(queue.enqueue(3, "Title field", AnnouncementPriority::Polite));
    CHECK(queue.size() == 2);
    CHECK(queue.peek() != nullptr);
    CHECK(queue.peek() != nullptr && queue.peek()->node_id == 2);
    CHECK(queue.peek() != nullptr &&
          queue.peek()->priority == AnnouncementPriority::Assertive);

    const auto first = queue.pop_next();
    CHECK(first.has_value());
    CHECK(first.has_value() && first->text == "Save button");
    const auto second = queue.pop_next();
    CHECK(second.has_value());
    CHECK(second.has_value() && second->node_id == 3);
    CHECK(queue.empty());
    CHECK(!queue.pop_next().has_value());

    CHECK(queue.enqueue(0, "Application ready"));
    queue.clear();
    CHECK(queue.empty());

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << '/' << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << '/' << checks
              << '\n';
    return 1;
}
