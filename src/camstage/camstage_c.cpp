#include "lumen/camstage/camstage_c.h"
#include "lumen/camstage/camstage.hpp"
extern "C" int lumen_camstage_demo(double* out, int capacity) {
    if (!out || capacity < 7) return 0;
    using namespace lumen::camstage;
    CaptureSession s; s.id = "verdi-capture"; s.name = "Teatro capture";
    s.shots = {{"shot-left", View::side, 200.0, 2.0, 60.0, 0.4},
               {"shot-right", View::side, 200.0, 2.0, 60.0, 0.4},
               {"shot-inside", View::inside, 100.0, 1.0, 70.0, 0.3}};
    StageElement truss; truss.id = "truss-front"; truss.kind = ElementKind::truss;
    truss.x = 0; truss.y = 6; truss.z = 0; truss.confidence = 0.9; truss.tags = {"americana"};
    StageElement fix; fix.id = "wash-1"; fix.kind = ElementKind::fixture;
    fix.x = -3; fix.y = 6; fix.z = 0; fix.confidence = 0.85; fix.tags = {"wash"};
    set_manual_position(fix, {-3.2, 6.0, 0.0});
    s.elements = {truss, fix};
    Registry reg; reg.merge(s);
    const auto ready = assess_readiness(s);
    const auto scale = evaluate_scale(s.shots.front());
    const auto enc = encode(s);
    const auto dec = enc ? decode(*enc) : std::nullopt;
    out[0] = static_cast<double>(s.shots.size());
    out[1] = static_cast<double>(s.elements.size());
    out[2] = ready.ready ? 1.0 : 0.0;
    out[3] = ready.coverage;
    out[4] = scale.valid ? scale.meters_per_pixel : 0.0;
    out[5] = effective_position(fix).x;
    out[6] = (dec && dec->id == s.id) ? 1.0 : 0.0;
    return 7;
}
