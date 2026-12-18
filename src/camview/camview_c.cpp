// Coordinator C ABI for Luna Max M8.07 camera presets.
#include "lumen/camview/camview.hpp"
#include <cmath>
using namespace lumen::camview;
extern "C" {
int lumen_camview_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    CameraView v;
    bool preset = v.apply_preset(Preset::Iso, 10.0);
    bool save = v.save_slot(0);
    v.orbit(0.5, 0.1);
    bool recall = v.recall_slot(0);
    bool walk = v.set_mode(Mode::Walk);
    v.move({0, -100, 0});
    bool clamped = v.state().position.y >= v.floor_height();
    auto target = make_preset(Preset::Front);
    bool trans = target && v.start_transition(*target, 2.0);
    v.advance_transition(2.0);
    CameraView restored;
    bool codec = CameraView::decode(v.encode(), restored);
    out[0] = preset ? 1 : 0;
    out[1] = save && recall ? 1 : 0;
    out[2] = walk && clamped ? 1 : 0;
    out[3] = trans && !v.transition_active() ? 1 : 0;
    out[4] = codec ? 1 : 0;
    out[5] = v.state().fov;
    out[6] = std::abs(v.state().position.z - 10.0) < 1e-6 ? 1 : 0;
    return 7;
}
}
