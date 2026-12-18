#include "lumen/touchgest/touchgest_c.h"
#include "lumen/touchgest/touchgest.hpp"
static lumen::touchgest::PointerEvent ev(std::uint64_t id, lumen::touchgest::PointerDevice d,
    lumen::touchgest::PointerPhase p, double x, double y, std::uint64_t t, double pressure = 0.0) {
    lumen::touchgest::PointerEvent e; e.pointer_id = id; e.device = d; e.phase = p;
    e.x = x; e.y = y; e.timestamp_ms = t; e.pressure = pressure; return e;
}
int lumen_touchgest_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::touchgest;
    GestureRecognizer tap;
    (void)tap.process(ev(1, PointerDevice::Touch, PointerPhase::Down, 10, 10, 100));
    auto tap_events = tap.process(ev(1, PointerDevice::Touch, PointerPhase::Up, 11, 10, 150));
    GestureRecognizer drag;
    (void)drag.process(ev(2, PointerDevice::Touch, PointerPhase::Down, 0, 0, 100));
    auto drag_events = drag.process(ev(2, PointerDevice::Touch, PointerPhase::Move, 40, 0, 150));
    GestureRecognizer pinch;
    (void)pinch.process(ev(3, PointerDevice::Touch, PointerPhase::Down, 0, 0, 100));
    (void)pinch.process(ev(4, PointerDevice::Touch, PointerPhase::Down, 100, 0, 110));
    auto pinch_events = pinch.process(ev(4, PointerDevice::Touch, PointerPhase::Move, 160, 0, 200));
    GestureRecognizer pen;
    (void)pen.process(ev(5, PointerDevice::Pen, PointerPhase::Down, 5, 5, 100, 0.4));
    auto rejected = pen.process(ev(6, PointerDevice::Touch, PointerPhase::Down, 6, 5, 105));
    auto pressure = PenPressureModel::normalize(0.4);
    GestureConfig config; auto encoded = encode_config(config);
    auto decoded = decode_config(encoded);
    out[0] = static_cast<double>(tap_events.size());
    out[1] = static_cast<double>(drag_events.size());
    out[2] = static_cast<double>(pinch_events.size());
    out[3] = rejected.empty() ? 1.0 : 0.0;
    out[4] = pressure.normalized * 100.0;
    out[5] = static_cast<double>(encoded.size());
    out[6] = decoded.has_value() ? 1.0 : 0.0;
    return 7;
}
