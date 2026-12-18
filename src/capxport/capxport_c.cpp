#include "lumen/capxport/capxport.hpp"
#include "lumen/capxport/capxport_c.h"

using namespace lumen::capxport;

namespace {
GeometrySource manual() {
    GeometrySource s;
    s.kind = SourceKind::designer_manual; s.name = "Designer demo";
    s.items = {{"truss-a", ItemKind::truss, {0, 6, -4}, 0, 0, 0, 8, 1.0, "Front truss"},
               {"fix-1", ItemKind::fixture, {-3, 6, -4}, 0, -30, 0, 0, 1.0, ""},
               {"fix-2", ItemKind::fixture, {3, 6, -4}, 0, -30, 0, 0, 1.0, ""}};
    return s;
}
GeometrySource capture() {
    GeometrySource s;
    s.kind = SourceKind::camera_capture; s.name = "Capture demo";
    s.units = Units::centimeters;
    s.items = {{"truss-a", ItemKind::truss, {0, 610, -400}, 0, 0, 0, 800, 0.9, ""},
               {"fix-1", ItemKind::fixture, {-290, 605, -395}, 0, -30, 0, 0, 0.88, ""},
               {"fix-2", ItemKind::fixture, {300, 600, -400}, 0, -30, 0, 0, 0.92, ""},
               {"fix-3", ItemKind::fixture, {0, 600, -400}, 0, -30, 0, 0, 0.85, ""}};
    return s;
}
}  // namespace

extern "C" int lumen_capxport_demo(int scenario, double* out, int capacity) {
    if (!out || capacity < 8 || scenario < 0 || scenario > 2) return 0;
    SelectionPolicy policy;
    std::vector<GeometrySource> sources{manual(), capture()};
    if (scenario == 1) {
        policy.capture_enabled_by_user = true;
        policy.preferred = SourceKind::camera_capture;
    }
    if (scenario == 2) sources[0].items.push_back(sources[0].items[1]);  // duplicate id
    const ExportResult r = build_export(sources, policy);
    bool roundtrip = false;
    if (r.ok) {
        ExportPackage back; std::string err;
        roundtrip = decode(encode(r.package), back, err) &&
                    back.items.size() == r.package.items.size() &&
                    back.checksum == r.package.checksum;
    }
    out[0] = r.ok ? 1.0 : 0.0;
    out[1] = r.selection.ok && r.selection.chosen_kind == SourceKind::designer_manual ? 1.0 : 0.0;
    out[2] = r.selection.ok && r.selection.chosen_kind == SourceKind::camera_capture ? 1.0 : 0.0;
    out[3] = static_cast<double>(r.package.items.size());
    out[4] = static_cast<double>(r.selection.conflicts.size());
    out[5] = r.selection.capture_blocked ? 1.0 : 0.0;
    out[6] = roundtrip ? 1.0 : 0.0;
    out[7] = static_cast<double>(r.errors.size());
    return 8;
}
