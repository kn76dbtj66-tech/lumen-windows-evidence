#include "lumen/core2/pan_tilt_c_api.h"
#include "lumen/core2/pan_tilt.hpp"
#include <cstring>
struct LumenPanTilt { lumen::core2::pantilt::CalibrationHistory history; };
extern "C" {
LumenPanTilt* lumen_pantilt_create(void) { return new LumenPanTilt(); }
void lumen_pantilt_destroy(LumenPanTilt* h) { delete h; }
int lumen_pantilt_set_json(LumenPanTilt* h, const char* json) {
    if (!h || !json) return 0;
    auto c = lumen::core2::pantilt::Calibration::fromJson(json);
    return c && h->history.set(*c) ? 1 : 0;
}
int lumen_pantilt_get_json(LumenPanTilt* h, char* buf, int cap) {
    if (!h) return -1;
    const std::string s = h->history.current().toJson();
    if (buf && cap > 0) {
        const std::size_t n = std::min<std::size_t>(s.size(), cap - 1);
        std::memcpy(buf, s.data(), n); buf[n] = '\0';
    }
    return static_cast<int>(s.size()) + 1;
}
static int put(double a, double b, double* x, double* y) {
    if (!x || !y) return 0;
    *x = a; *y = b; return 1;
}
int lumen_pantilt_apply(LumenPanTilt* h, double p, double t, double* op, double* ot) {
    if (!h) return 0;
    const auto o = h->history.current().apply({p, t});
    return put(o.panDeg, o.tiltDeg, op, ot);
}
int lumen_pantilt_pad(LumenPanTilt* h, double x, double y, double* lp, double* lt,
                      double* op, double* ot) {
    if (!h) return 0;
    const auto& c = h->history.current();
    const auto logical = c.padToLogical({x, y});
    const auto o = c.apply(logical);
    return put(logical.panDeg, logical.tiltDeg, lp, lt) &&
           put(o.panDeg, o.tiltDeg, op, ot);
}
int lumen_pantilt_home(LumenPanTilt* h, double* lp, double* lt, double* op, double* ot) {
    if (!h) return 0;
    const auto& c = h->history.current();
    const auto logical = c.homeLogical(); const auto o = c.homeOutput();
    return put(logical.panDeg, logical.tiltDeg, lp, lt) &&
           put(o.panDeg, o.tiltDeg, op, ot);
}
int lumen_pantilt_undo(LumenPanTilt* h) { return h && h->history.undo() ? 1 : 0; }
int lumen_pantilt_redo(LumenPanTilt* h) { return h && h->history.redo() ? 1 : 0; }
int lumen_pantilt_can_undo(LumenPanTilt* h) { return h && h->history.canUndo() ? 1 : 0; }
int lumen_pantilt_can_redo(LumenPanTilt* h) { return h && h->history.canRedo() ? 1 : 0; }
} // extern "C"
