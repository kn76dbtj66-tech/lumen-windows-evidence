// Coordinator C ABI for Luna Max S29.07 optional camera Director eval.
#include "lumen/camdir/camdir.hpp"
using namespace lumen::camdir;
extern "C" {
int lumen_camdir_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    StageScene scene;
    for (int i = 0; i < 8; ++i) {
        Fixture f; f.id = "F" + std::to_string(i);
        double x = -3.5 + i;
        f.position = {x, 4.0, 0.0};
        f.beam_target = {x * 0.6, 0.0, 1.0};
        scene.fixtures.push_back(f);
    }
    Camera cam;  // enabled=false default: Stage Designer evaluation
    Evaluation ev = evaluate(scene, cam);
    Camera on = cam; on.enabled = true;
    Evaluation ev_on = evaluate(scene, on);
    SafetyCaps cur{100, 270, 135}, prop{80, 300, 135}, tight{};
    bool tok = tighten_only(cur, prop, tight);
    out[0] = ev.status == Status::ok ? 1 : 0;
    out[1] = ev.metrics.symmetry;
    out[2] = ev.metrics.coverage;
    out[3] = ev.metrics.balance;
    out[4] = static_cast<double>(ev.metrics.occlusion_count);
    out[5] = ev_on.status == Status::camera_enabled ? 1 : 0;
    out[6] = tok && tight.max_intensity_percent == 80 && tight.max_pan_degrees == 270 ? 1 : 0;
    return 7;
}
}
