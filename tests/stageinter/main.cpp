#include "lumen/stageinter/stageinter.hpp"

#include <iostream>
#include <string>
#include <vector>

using namespace lumen::stageinter;

namespace {

int checks = 0;
int passed = 0;

void check(bool condition, const char* name) {
    ++checks;
    if (condition) {
        ++passed;
    } else {
        std::cerr << "FAIL " << name << '\n';
    }
}

} // namespace

int main() {
    InteractionRegistry registry;
    check(registry.registerInteraction(
              {"move", "Move", "Move stage objects", "M", true}),
          "register interaction");
    check(!registry.registerInteraction(
              {"move", "Again", "Move again", "", true}) &&
              !registry.registerInteraction({"", "Bad", "Bad action", "", false}),
          "reject duplicate and invalid interaction");
    check(registry.find("move") != nullptr && registry.entries().size() == 1,
          "lookup interaction");

    StageModel model;
    const bool added = model.addObject(
                           {"a", "Front wash", "wash", 0, 0, true, false, {"warm"}}) &&
                       model.addObject(
                           {"b", "Blue wash", "wash", 4, 5, true, false, {"cool"}}) &&
                       model.addObject(
                           {"c", "Locked spot", "spot", 9, 9, true, true, {"warm"}});
    check(added && !model.addObject(
                       {"a", "Duplicate", "wash", 0, 0, true, false, {}}),
          "add unique stage objects");

    std::vector<std::string> announcements;
    std::vector<std::string> focuses;
    model.setAccessibilityHooks({
        [&announcements](const std::string& message) {
            announcements.push_back(message);
        },
        [&focuses](const std::string& id) {
            focuses.push_back(id);
        }});
    check(model.select({"a", "b"}, SelectionMode::Add).ok &&
              model.selectedIds() == std::vector<std::string>{"a", "b"},
          "multi-select objects");

    SearchFilter filter;
    filter.text = "WASH";
    filter.type = "wash";
    filter.visible = true;
    check(model.search(filter) == std::vector<std::string>{"a", "b"},
          "case-insensitive filtered search");

    BatchOperation move;
    move.kind = BatchKind::MoveBy;
    move.dx = 2;
    move.dy = -1;
    const OperationResult moved =
        model.applyInteraction(registry, "move", {"a", "b"}, move);
    check(moved.ok && moved.affected == 2 && model.object("a")->x == 2 &&
              model.object("b")->y == 4,
          "registered multi-object move");

    move.dx = 1;
    const OperationResult rejected = model.applyBatch({"a", "c"}, move);
    check(!rejected.ok && model.object("a")->x == 2 && model.object("c")->x == 9,
          "locked target keeps batch atomic");

    BatchOperation unlock;
    unlock.kind = BatchKind::SetLocked;
    unlock.flag = false;
    check(model.applyBatch({"c"}, unlock).ok && !model.object("c")->locked,
          "unlock object through batch");

    BatchOperation remove;
    remove.kind = BatchKind::Delete;
    check(model.applyBatch({"b"}, remove).ok && !model.hasObject("b") &&
              model.selectedIds() == std::vector<std::string>{"a"},
          "delete object and prune selection");

    check(announcements.size() == 4 && focuses.size() == 2 &&
              focuses.back() == "a",
          "accessibility announcements and focus");

    const std::string encoded = encodeProfile(model);
    const DecodeResult decoded = decodeProfile(encoded);
    check(decoded && encodeProfile(*decoded.model) == encoded &&
              decoded.model->selectedIds() == std::vector<std::string>{"a"},
          "deterministic profile round trip");
    check(!decodeProfile("LUMEN_STAGE_PROFILE\t2\n"),
          "reject unsupported profile version");

    std::cout << (passed == checks ? "CHECK PASS " : "CHECK FAIL ")
              << passed << '/' << checks << '\n';
    return passed == checks ? 0 : 1;
}
