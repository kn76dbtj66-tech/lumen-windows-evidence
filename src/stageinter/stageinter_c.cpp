#include "lumen/stageinter/stageinter_c.h"
#include "lumen/stageinter/stageinter.hpp"
#include <string>
#include <vector>
int lumen_stageinter_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::stageinter;
    StageModel model;
    int announcements = 0;
    AccessibilityHooks hooks;
    hooks.announce = [&announcements](const std::string&) { ++announcements; };
    hooks.focus = [](const std::string&) {};
    model.setAccessibilityHooks(hooks);
    (void)model.addObject({"truss1", "Truss back", "truss", 0, 0, true, false, {"rig"}});
    (void)model.addObject({"wash1", "Wash 1", "fixture", 100, 0, true, false, {"rig"}});
    (void)model.addObject({"wash2", "Wash 2", "fixture", 200, 0, true, false, {"rig"}});
    SearchFilter filter; filter.tag = "rig"; filter.type = "fixture";
    auto matches = model.search(filter);
    (void)model.select(matches, SelectionMode::Replace);
    BatchOperation op; op.kind = BatchKind::MoveBy; op.dx = 10; op.dy = 5;
    auto batch = model.applyBatch(model.selectedIds(), op);
    auto encoded = encodeProfile(model);
    auto decoded = decodeProfile(encoded);
    out[0] = static_cast<double>(model.objects().size());
    out[1] = static_cast<double>(matches.size());
    out[2] = static_cast<double>(model.selectedIds().size());
    out[3] = static_cast<double>(batch.affected);
    out[4] = static_cast<double>(announcements);
    out[5] = static_cast<double>(encoded.size());
    out[6] = decoded ? 1.0 : 0.0;
    return 7;
}
