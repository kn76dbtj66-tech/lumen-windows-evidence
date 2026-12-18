#include "lumen/winuia/winuia_c.h"
#include "lumen/winuia/winuia.hpp"
#include <string>
int lumen_winuia_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::winuia;
    Tree tree;
    Node root; root.id = 1; root.control_type = ControlType::Window; root.name = "LUMEN Live";
    (void)tree.add(root);
    Node go; go.id = 2; go.parent_id = 1; go.control_type = ControlType::Button;
    go.name = "GO"; go.focusable = true; go.focused = true; go.tab_index = 1;
    go.patterns = {Pattern::Invoke};
    (void)tree.add(go);
    Node fader; fader.id = 3; fader.parent_id = 1; fader.control_type = ControlType::Slider;
    fader.name = "Grand master"; fader.focusable = true; fader.tab_index = 2;
    fader.patterns = {Pattern::RangeValue};
    (void)tree.add(fader);
    std::string err; bool valid = tree.validate(&err);
    auto order = tree.focus_order();
    NarratorQueue queue;
    (void)queue.enqueue(2, "Cue 5 ready");
    (void)queue.enqueue(0, "Blackout", AnnouncementPriority::Assertive);
    auto encoded = tree.encode(&err);
    auto decoded = encoded ? Tree::decode(*encoded, &err) : std::nullopt;
    out[0] = static_cast<double>(tree.nodes().size());
    out[1] = static_cast<double>(order.size());
    out[2] = tree.focused_id().value_or(0);
    out[3] = static_cast<double>(queue.size());
    out[4] = valid ? 1.0 : 0.0;
    out[5] = encoded ? static_cast<double>(encoded->size()) : 0;
    out[6] = (decoded && decoded->nodes().size() == tree.nodes().size()) ? 1.0 : 0.0;
    return 7;
}
