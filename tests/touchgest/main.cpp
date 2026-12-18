#include "lumen/touchgest/touchgest.hpp"

#include <cmath>
#include <iostream>
#include <string>

using namespace lumen::touchgest;

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                   \
    do {                                                                    \
        ++checks;                                                           \
        if (!(expression)) {                                                \
            ++failures;                                                     \
            std::cerr << "FAIL line " << __LINE__ << ": " #expression "\n"; \
        }                                                                   \
    } while (false)

PointerEvent pointer(
    std::uint64_t id, PointerDevice device, PointerPhase phase,
    double x, double y, std::uint64_t time,
    double pressure = 0.0, double width = 0.0, double height = 0.0) {
    PointerEvent event;
    event.pointer_id = id;
    event.device = device;
    event.phase = phase;
    event.x = x;
    event.y = y;
    event.timestamp_ms = time;
    event.pressure = pressure;
    event.contact_width = width;
    event.contact_height = height;
    return event;
}

bool contains(const std::vector<GestureEvent>& events, GestureType type) {
    for (const GestureEvent& event : events) {
        if (event.type == type) {
            return true;
        }
    }
    return false;
}

}  // namespace

int main() {
    const PressureSample low = PenPressureModel::normalize(-1.0);
    const PressureSample middle = PenPressureModel::normalize(0.5);
    const PressureSample high = PenPressureModel::normalize(2.0);
    const PressureSample invalid = PenPressureModel::normalize(
        std::nan(""), 0.0, 1.0);
    CHECK(low.normalized == 0.0);
    CHECK(middle.normalized == 0.5);
    CHECK(high.normalized == 1.0);
    CHECK(invalid.normalized == 0.0);
    CHECK(PenPressureModel::normalize(15.0, 10.0, 20.0).normalized == 0.5);
    CHECK(PenPressureModel::normalize(1.0, 2.0, 2.0).normalized == 0.0);

    GestureConfig config;
    PalmRejectionPolicy palm(config);
    CHECK(palm.rejects(pointer(1, PointerDevice::Touch, PointerPhase::Down,
                               0.0, 0.0, 0, 0.0, 60.0, 10.0),
                       false, 0.0, 0.0));
    CHECK(!palm.rejects(pointer(1, PointerDevice::Touch, PointerPhase::Down,
                                0.0, 0.0, 0, 0.0, 10.0, 10.0),
                        false, 0.0, 0.0));

    GestureRecognizer tap_recognizer;
    (void)tap_recognizer.process(pointer(
        1, PointerDevice::Touch, PointerPhase::Down, 10.0, 10.0, 100));
    const auto tap = tap_recognizer.process(pointer(
        1, PointerDevice::Touch, PointerPhase::Up, 11.0, 10.0, 150));
    CHECK(tap.size() == 1);
    CHECK(tap.front().type == GestureType::Tap);

    GestureRecognizer drag_recognizer;
    (void)drag_recognizer.process(pointer(
        2, PointerDevice::Touch, PointerPhase::Down, 0.0, 0.0, 100));
    const auto drag_start = drag_recognizer.process(pointer(
        2, PointerDevice::Touch, PointerPhase::Move, 20.0, 0.0, 110));
    CHECK(contains(drag_start, GestureType::DragStart));
    CHECK(contains(drag_start, GestureType::DragUpdate));
    const auto drag_end = drag_recognizer.process(pointer(
        2, PointerDevice::Touch, PointerPhase::Up, 20.0, 0.0, 120));
    CHECK(contains(drag_end, GestureType::DragEnd));

    GestureRecognizer pinch_recognizer;
    (void)pinch_recognizer.process(pointer(
        10, PointerDevice::Touch, PointerPhase::Down, 0.0, 0.0, 100));
    const auto pair_start = pinch_recognizer.process(pointer(
        11, PointerDevice::Touch, PointerPhase::Down, 10.0, 0.0, 105));
    CHECK(contains(pair_start, GestureType::TwoFingerStart));
    const auto pinch = pinch_recognizer.process(pointer(
        11, PointerDevice::Touch, PointerPhase::Move, 20.0, 0.0, 110));
    CHECK(contains(pinch, GestureType::TwoFingerUpdate));
    CHECK(contains(pinch, GestureType::PinchStart));
    CHECK(contains(pinch, GestureType::PinchUpdate));
    const auto pinch_end = pinch_recognizer.process(pointer(
        11, PointerDevice::Touch, PointerPhase::Up, 20.0, 0.0, 115));
    CHECK(contains(pinch_end, GestureType::PinchEnd));
    CHECK(contains(pinch_end, GestureType::TwoFingerEnd));
    (void)pinch_recognizer.process(pointer(
        10, PointerDevice::Touch, PointerPhase::Up, 0.0, 0.0, 120));

    GestureRecognizer two_tap_recognizer;
    (void)two_tap_recognizer.process(pointer(
        20, PointerDevice::Touch, PointerPhase::Down, 0.0, 0.0, 100));
    (void)two_tap_recognizer.process(pointer(
        21, PointerDevice::Touch, PointerPhase::Down, 10.0, 0.0, 105));
    (void)two_tap_recognizer.process(pointer(
        20, PointerDevice::Touch, PointerPhase::Up, 0.0, 0.0, 110));
    const auto two_tap = two_tap_recognizer.process(pointer(
        21, PointerDevice::Touch, PointerPhase::Up, 10.0, 0.0, 115));
    CHECK(contains(two_tap, GestureType::TwoFingerTap));

    GestureRecognizer pen_recognizer;
    (void)pen_recognizer.process(pointer(
        30, PointerDevice::Pen, PointerPhase::Down, 5.0, 5.0, 100, 0.4));
    const auto rejected_touch = pen_recognizer.process(pointer(
        31, PointerDevice::Touch, PointerPhase::Down, 6.0, 5.0, 105));
    CHECK(rejected_touch.empty());
    pen_recognizer.reset();
    CHECK(pen_recognizer.process(pointer(
        31, PointerDevice::Touch, PointerPhase::Down, 6.0, 5.0, 105)).empty());
    // After reset the pen is gone: touch down/up is a normal tap.
    const auto after_reset = pen_recognizer.process(pointer(
        31, PointerDevice::Touch, PointerPhase::Up, 6.0, 5.0, 110));
    CHECK(after_reset.size() == 1 && after_reset.front().type == GestureType::Tap);

    config.tap_max_distance = 12.25;
    config.reject_touch_near_pen = false;
    const std::string encoded = encode_config(config);
    const auto decoded = decode_config(encoded);
    CHECK(!encoded.empty());
    CHECK(decoded.has_value());
    CHECK(decoded->tap_max_distance == config.tap_max_distance);
    CHECK(decoded->reject_touch_near_pen == config.reject_touch_near_pen);
    CHECK(!decode_config("lumen-touchgest-v1\n").has_value());
    CHECK(!decode_config(encoded + "unexpected=1\n").has_value());

    GestureConfig invalid_config = config;
    invalid_config.drag_start_distance = -1.0;
    CHECK(!valid_config(invalid_config));
    CHECK(encode_config(invalid_config).empty());

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks << '\n';
    return 1;
}
