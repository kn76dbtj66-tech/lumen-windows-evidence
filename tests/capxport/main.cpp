// S17.08 capxport tests. Standalone: g++ -std=c++20 -Iinclude
//   src/capxport/capxport.cpp src/capxport/capxport_c.cpp tests/capxport/main.cpp
#include "lumen/capxport/capxport.hpp"
#include "lumen/capxport/capxport_c.h"

#include <cmath>
#include <cstdio>
#include <limits>
#include <string>

using namespace lumen::capxport;
static int checks = 0, failures = 0;
#define CHECK(cond) do { ++checks; if (!(cond)) { ++failures; \
    std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); } } while (0)
static bool near(double a, double b, double e = 1e-9) { return std::abs(a - b) <= e; }

static GeometrySource manual() {
    GeometrySource s; s.name = "Main stage";
    s.items = {{"truss-a", ItemKind::truss, {0, 6, -4}, 0, 0, 0, 8, 1.0, "Front truss"},
               {"fix-1", ItemKind::fixture, {-3, 6, -4}, 10, -30, 0, 0, 1.0, "wash L"},
               {"fix-2", ItemKind::fixture, {3, 6, -4}, -10, -30, 0, 0, 1.0, ""}};
    return s;
}
static GeometrySource capture() {
    GeometrySource s; s.kind = SourceKind::camera_capture; s.name = "Phone scan";
    s.units = Units::centimeters;
    s.items = {{"truss-a", ItemKind::truss, {0, 610, -400}, 0, 0, 0, 800, 0.9, ""},
               {"fix-1", ItemKind::fixture, {-290, 605, -395}, 0, -30, 0, 0, 0.88, ""},
               {"fix-2", ItemKind::fixture, {300, 600, -400}, 0, -30, 0, 0, 0.92, ""},
               {"fix-3", ItemKind::fixture, {0, 600, -400}, 0, -30, 0, 0, 0.85, ""}};
    return s;
}
static GeometrySource imported() {
    GeometrySource s; s.kind = SourceKind::imported; s.name = "CAD import";
    s.units = Units::feet;
    s.items = {{"fix-9", ItemKind::fixture, {10, 20, 0}, 0, 0, 0, 0, 0.95, ""}};
    return s;
}

int main() {
    // Units / normalization (units * scale + origin).
    CHECK(near(unit_to_meters(Units::feet), 0.3048));
    CHECK(near(unit_to_meters(Units::inches), 0.0254));
    {
        GeometrySource s = imported(); s.scale = 2.0; s.origin_offset = {1, 0, -1};
        const Vec3 p = normalized_position_m(s, s.items[0]);
        CHECK(near(p.x, 10 * 0.3048 * 2 + 1)); CHECK(near(p.y, 20 * 0.3048 * 2));
        CHECK(near(p.z, -1));
    }
    // Validation: happy path + bounds.
    {
        const Validation v = validate(manual());
        CHECK(v.ok); CHECK(!v.bounds.empty);
        CHECK(near(v.bounds.min.x, -3)); CHECK(near(v.bounds.max.y, 6));
    }
    // Validation failures.
    {
        GeometrySource s = manual(); s.items.push_back(s.items[1]);
        CHECK(!validate(s).ok);  // duplicate id
        s = manual(); s.items[0].id.clear(); CHECK(!validate(s).ok);
        s = manual(); s.items[1].position.x = 9999; CHECK(!validate(s).ok);  // extent
        s = manual(); s.items[1].position.y = -50; CHECK(!validate(s).ok);   // height
        s = manual(); s.items[1].position.y = 999; CHECK(!validate(s).ok);
        s = manual(); s.items[1].confidence = 1.5; CHECK(!validate(s).ok);
        s = manual(); s.items[1].confidence = -0.1; CHECK(!validate(s).ok);
        s = manual(); s.scale = 0; CHECK(!validate(s).ok);
        s = manual(); s.scale = -2; CHECK(!validate(s).ok);
        s = manual(); s.items[0].length = 0; CHECK(!validate(s).ok);  // truss span
        s = manual(); s.items.clear(); CHECK(!validate(s).ok);
        s = manual(); s.items[1].position.x = std::numeric_limits<double>::quiet_NaN();
        CHECK(!validate(s).ok);
        s = manual(); s.items[1].confidence = 0.3;
        const Validation v = validate(s);
        CHECK(v.ok); CHECK(v.warnings.size() == 1);  // low-confidence warning only
    }
    // Selection: manual default wins, capture blocked + conflicts reported.
    {
        const Selection sel = select_source({manual(), capture()});
        CHECK(sel.ok); CHECK(sel.chosen_kind == SourceKind::designer_manual);
        CHECK(sel.capture_blocked);
        bool extra = false;
        for (const auto& c : sel.conflicts)
            if (c.kind == ConflictKind::only_in_other && c.item_id == "fix-3") extra = true;
        CHECK(extra);
        // AI suggestion: capture covers more at good confidence, needs enable.
        CHECK(sel.suggested_kind == SourceKind::camera_capture);
        CHECK(sel.suggestion_requires_user_enable);
    }
    // Capture preferred but NOT enabled -> still manual (gate holds).
    {
        SelectionPolicy p; p.preferred = SourceKind::camera_capture;
        const Selection sel = select_source({manual(), capture()}, p);
        CHECK(sel.ok); CHECK(sel.chosen_kind == SourceKind::designer_manual);
        CHECK(sel.capture_blocked);
    }
    // Capture enabled + preferred -> capture wins, cm normalized to metres.
    {
        SelectionPolicy p; p.capture_enabled_by_user = true;
        p.preferred = SourceKind::camera_capture;
        const ExportResult r = build_export({manual(), capture()}, p);
        CHECK(r.ok); CHECK(r.package.source_kind == SourceKind::camera_capture);
        CHECK(r.package.items.size() == 4);
        CHECK(near(r.package.applied_scale, 0.01));
        CHECK(near(r.package.items[0].position_m.y, 6.10));
        CHECK(near(r.package.items[0].length_m, 8.0));
        CHECK(near(r.package.items[1].confidence, 0.88));
    }
    // Capture enabled but manual preferred (default) -> manual still wins.
    {
        SelectionPolicy p; p.capture_enabled_by_user = true;
        const Selection sel = select_source({manual(), capture()}, p);
        CHECK(sel.chosen_kind == SourceKind::designer_manual);
        CHECK(!sel.capture_blocked);
    }
    // Fallbacks: imported when manual absent; capture-only needs enable.
    {
        const Selection sel = select_source({imported(), capture()});
        CHECK(sel.ok); CHECK(sel.chosen_kind == SourceKind::imported);
        const Selection only = select_source({capture()});
        CHECK(!only.ok); CHECK(only.capture_blocked);
        SelectionPolicy p; p.capture_enabled_by_user = true;
        CHECK(select_source({capture()}, p).ok);
        CHECK(!select_source({}).ok);
    }
    // Invalid manual is ineligible; imported takes over.
    {
        GeometrySource bad = manual(); bad.items.push_back(bad.items[0]);
        const Selection sel = select_source({bad, imported()});
        CHECK(sel.ok); CHECK(sel.chosen_kind == SourceKind::imported);
    }
    // Conflict kinds: position + kind mismatch.
    {
        GeometrySource cap = capture();
        cap.items[1].position.x = -100;               // 2 m from manual fix-1
        cap.items[2].kind = ItemKind::truss; cap.items[2].length = 100;
        const Selection sel = select_source({manual(), cap});
        bool pos = false, kind = false;
        for (const auto& c : sel.conflicts) {
            if (c.kind == ConflictKind::position_mismatch && c.item_id == "fix-1") {
                pos = true; CHECK(c.distance_m > 1.9 && c.distance_m < 2.1);
            }
            if (c.kind == ConflictKind::kind_mismatch && c.item_id == "fix-2") kind = true;
        }
        CHECK(pos); CHECK(kind);
    }
    // Min mean confidence eligibility.
    {
        SelectionPolicy p; p.min_mean_confidence = 0.99;
        CHECK(!select_source({capture()}, p).ok);
        p.capture_enabled_by_user = true;
        CHECK(!select_source({capture()}, p).ok);  // mean ~0.89 < 0.99
    }
    // Export + encode/decode roundtrip (labels with spaces survive).
    {
        const ExportResult r = build_export({manual(), capture()});
        CHECK(r.ok); CHECK(r.package.items.size() == 3);
        CHECK(near(r.package.bounds.min.x, -3));
        const std::string text = encode(r.package);
        ExportPackage back; std::string err;
        CHECK(decode(text, back, err));
        CHECK(back.items.size() == 3);
        CHECK(back.items[0].label == "Front truss");
        CHECK(back.source_name == "Main stage");
        CHECK(back.checksum == r.package.checksum);
        CHECK(near(back.items[1].position_m.x, -3));
        CHECK(near(back.items[1].yaw_deg, 10));
        // Tamper detection.
        std::string bad = text;
        const std::size_t at = bad.find("fix-1");
        bad[at] = 'X';
        CHECK(!decode(bad, back, err)); CHECK(err == "checksum mismatch");
        CHECK(!decode("garbage\n", back, err));
        CHECK(!decode(text.substr(0, text.size() / 2), back, err));
        // Wrong version with a *valid* checksum is still rejected.
        std::string payload = text.substr(0, text.rfind("checksum "));
        payload.replace(payload.find("LUMEN-CAPXPORT 1"), 16, "LUMEN-CAPXPORT 2");
        char hex[32];
        std::snprintf(hex, sizeof hex, "%016llx",
                      static_cast<unsigned long long>(checksum_of(payload)));
        CHECK(!decode(payload + "checksum " + hex + "\n", back, err));
    }
    // C demo scenarios.
    {
        double out[8] = {};
        CHECK(lumen_capxport_demo(0, out, 8) == 8);
        CHECK(out[0] == 1 && out[1] == 1 && out[3] == 3 && out[5] == 1 && out[6] == 1);
        CHECK(out[4] >= 1);  // fix-3 only in capture
        CHECK(lumen_capxport_demo(1, out, 8) == 8);
        CHECK(out[0] == 1 && out[2] == 1 && out[3] == 4 && out[5] == 0 && out[6] == 1);
        CHECK(lumen_capxport_demo(2, out, 8) == 8);
        CHECK(out[0] == 0 && out[5] == 1 && out[7] == 1);  // dup manual invalid, capture gated
        CHECK(lumen_capxport_demo(3, out, 8) == 0);
        CHECK(lumen_capxport_demo(0, nullptr, 8) == 0);
        CHECK(lumen_capxport_demo(0, out, 4) == 0);
    }
    std::printf("capxport: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
