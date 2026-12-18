#include "lumen/camstage/camstage.hpp"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

using namespace lumen::camstage;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (!(expression)) {                                                  \
            std::cerr << "CHECK FAIL " << checks << ": " << #expression       \
                      << '\n';                                                \
            return 1;                                                         \
        }                                                                     \
        ++passed;                                                             \
    } while (false)

int main() {
    int checks = 0;
    int passed = 0;

    const auto focal = focal_length_pixels(200.0, 90.0);
    CHECK(focal.has_value());
    CHECK(std::abs(*focal - 100.0) < 1e-9);
    CHECK(!focal_length_pixels(200.0, 180.0).has_value());

    Shot calibration_shot;
    calibration_shot.reference_pixels = 40.0;
    calibration_shot.reference_size_m = 2.0;
    const CalibrationResult calibration = evaluate_scale(calibration_shot);
    CHECK(calibration.valid);
    CHECK(std::abs(calibration.meters_per_pixel - 0.05) < 1e-12);
    CHECK(!evaluate_scale(0.0, 2.0).valid);

    StageElement corrected;
    corrected.x = 1.5;
    corrected.y = -2.0;
    corrected.z = 3.0;
    set_manual_position(corrected, {2.25, 0.5, -1.0});
    CHECK((effective_position(corrected) == Position{2.25, 0.5, -1.0}));
    clear_manual_position(corrected);
    CHECK((effective_position(corrected) == Position{1.5, -2.0, 3.0}));

    CaptureSession session;
    session.id = "s1";
    session.name = "A|B\nCam";

    Shot inside;
    inside.id = "z";
    inside.view = View::inside;
    inside.reference_pixels = 100.0;
    inside.reference_size_m = 2.0;
    inside.horizontal_fov_degrees = 90.0;
    inside.coverage = 0.5;

    Shot side;
    side.id = "a";
    side.view = View::side;
    side.reference_pixels = 50.0;
    side.reference_size_m = 1.0;
    side.horizontal_fov_degrees = 60.0;
    side.coverage = 0.25;
    session.shots.push_back(inside);
    session.shots.push_back(side);

    StageElement fixture;
    fixture.id = "e1";
    fixture.kind = ElementKind::fixture;
    fixture.x = 1.5;
    fixture.y = -2.0;
    fixture.z = 3.0;
    fixture.confidence = 0.75;
    fixture.override_x = 2.25;
    fixture.override_z = -1.0;
    fixture.tags = {"zeta", "alpha"};
    session.elements.push_back(fixture);

    const auto encoded = encode(session);
    CHECK(encoded.has_value());
    const std::string expected =
        "LUMEN_CAMSTAGE_1\n"
        "S|s1|A\\|B\\nCam\n"
        "H|a|side|50|1|60|0.25\n"
        "H|z|inside|100|2|90|0.5\n"
        "E|e1|fixture|1.5|-2|3|0.75|2.25||-1\n"
        "T|e1|alpha\n"
        "T|e1|zeta\n";
    CHECK(*encoded == expected);

    const auto decoded = decode(*encoded);
    CHECK(decoded.has_value());
    CHECK(decoded->name == session.name);
    CHECK(decoded->shots.size() == 2);
    CHECK(decoded->shots[0].id == "a");
    CHECK(decoded->elements.size() == 1);
    CHECK((decoded->elements[0].tags ==
           std::vector<std::string>{"alpha", "zeta"}));
    CHECK(!decode("bad header\n").has_value());

    Registry registry;
    CHECK(registry.merge(*decoded));
    CaptureSession alpha = *decoded;
    alpha.name = "Alpha";
    CHECK(registry.merge(alpha));

    CaptureSession zulu = alpha;
    zulu.id = "s2";
    zulu.name = "Zulu";
    zulu.elements[0].confidence = 0.9;
    CHECK(registry.merge(zulu));

    CaptureSession zulu_early_id = zulu;
    zulu_early_id.id = "s0";
    CHECK(registry.merge(zulu_early_id));

    SearchQuery query;
    query.text = "ALPHA";
    query.kind = ElementKind::fixture;
    query.min_confidence = 0.7;
    query.descending = true;
    const auto matches = registry.search(query);
    CHECK(matches.size() == 3);
    CHECK(matches[0]->id == "s0");
    CHECK(matches[1]->id == "s2");
    CHECK(matches[2]->id == "s1");

    query.kind = ElementKind::truss;
    CHECK(registry.search(query).empty());

    CaptureSession update = alpha;
    StageElement changed = update.elements[0];
    changed.x = 9.0;
    changed.tags.push_back("new");
    StageElement extra = changed;
    extra.id = "e2";
    update.elements.clear();
    update.elements.push_back(changed);
    update.elements.push_back(extra);
    CHECK(registry.merge(update));
    const CaptureSession* merged = registry.get("s1");
    CHECK(merged != nullptr);
    CHECK(merged->elements.size() == 2);
    CHECK(merged->elements[0].id == "e1");
    CHECK(merged->elements[0].x == 9.0);
    CHECK((merged->elements[0].tags ==
           std::vector<std::string>{"alpha", "new", "zeta"}));

    const auto exported = registry.export_encoded("s1");
    CHECK(exported.has_value());
    Registry imported;
    CHECK(imported.import_encoded(*exported));
    CHECK(imported.get("s1") != nullptr);
    CHECK(imported.get("s1")->elements.size() == 2);

    CHECK(registry.preset_names().size() == 1);
    Preset blank;
    blank.name = "blank";
    CHECK(registry.add_preset(blank));
    const auto applied = registry.apply_preset("blank", "fresh", "Fresh");
    CHECK(applied.has_value());
    CHECK(applied->shots.empty());
    CHECK(applied->elements.empty());
    CHECK(!registry.apply_preset("missing", "x", "X").has_value());

    CaptureSession ready_session;
    ready_session.id = "ready";
    ready_session.shots = {side, inside, side};
    ready_session.shots[0].id = "side-1";
    ready_session.shots[1].id = "inside-1";
    ready_session.shots[2].id = "side-2";
    ready_session.elements.push_back(fixture);
    ready_session.elements[0].confidence = 0.9;
    Readiness readiness = assess_readiness(ready_session);
    CHECK(readiness.enough_views);
    CHECK(readiness.enough_coverage);
    CHECK(readiness.enough_confidence);
    CHECK(readiness.calibrated);
    CHECK(readiness.ready);

    for (Shot& shot : ready_session.shots) {
        shot.coverage = 0.1;
    }
    readiness = assess_readiness(ready_session);
    CHECK(!readiness.enough_coverage);
    CHECK(!readiness.ready);

    std::cout << "CHECK PASS " << passed << "/" << checks << '\n';
    return 0;
}
