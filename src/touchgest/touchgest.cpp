#include "lumen/touchgest/touchgest.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <string>

namespace lumen::touchgest {
namespace {

[[nodiscard]] double distance(double x1, double y1, double x2, double y2) noexcept {
    return std::hypot(x2 - x1, y2 - y1);
}

[[nodiscard]] std::uint64_t elapsed(
    std::uint64_t now, std::uint64_t then) noexcept {
    return now >= then ? now - then : 0;
}

[[nodiscard]] bool parse_double(std::string_view text, double& value) {
    std::istringstream input{std::string(text)};
    input.imbue(std::locale::classic());
    char extra{};
    if (!(input >> value) || (input >> extra) || !std::isfinite(value)) {
        return false;
    }
    return true;
}

[[nodiscard]] bool parse_uint64(
    std::string_view text, std::uint64_t& value) noexcept {
    if (text.empty()) {
        return false;
    }
    const char* const first = text.data();
    const char* const last = first + text.size();
    const auto result = std::from_chars(first, last, value);
    return result.ec == std::errc{} && result.ptr == last;
}

[[nodiscard]] bool parse_bool(std::string_view text, bool& value) noexcept {
    if (text == "0") {
        value = false;
        return true;
    }
    if (text == "1") {
        value = true;
        return true;
    }
    return false;
}

}  // namespace

bool valid_config(const GestureConfig& config) noexcept {
    const auto valid_distance = [](double value) {
        return std::isfinite(value) && value >= 0.0;
    };
    return valid_distance(config.tap_max_distance) &&
           valid_distance(config.drag_start_distance) &&
           valid_distance(config.pinch_min_distance_change) &&
           valid_distance(config.two_finger_tap_max_distance) &&
           valid_distance(config.palm_contact_size) &&
           valid_distance(config.pen_palm_radius);
}

std::string encode_config(const GestureConfig& config) {
    if (!valid_config(config)) {
        return {};
    }

    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << std::setprecision(std::numeric_limits<double>::max_digits10)
           << "lumen-touchgest-v1\n"
           << "tap_max_distance=" << config.tap_max_distance << '\n'
           << "tap_max_duration_ms=" << config.tap_max_duration_ms << '\n'
           << "drag_start_distance=" << config.drag_start_distance << '\n'
           << "pinch_min_distance_change="
           << config.pinch_min_distance_change << '\n'
           << "two_finger_tap_max_distance="
           << config.two_finger_tap_max_distance << '\n'
           << "two_finger_tap_max_duration_ms="
           << config.two_finger_tap_max_duration_ms << '\n'
           << "palm_rejection_enabled="
           << (config.palm_rejection_enabled ? "1" : "0") << '\n'
           << "palm_contact_size=" << config.palm_contact_size << '\n'
           << "pen_palm_radius=" << config.pen_palm_radius << '\n'
           << "reject_touch_near_pen="
           << (config.reject_touch_near_pen ? "1" : "0") << '\n';
    return output.str();
}

std::optional<GestureConfig> decode_config(std::string_view text) {
    constexpr std::array<std::string_view, 10> keys{
        "tap_max_distance",
        "tap_max_duration_ms",
        "drag_start_distance",
        "pinch_min_distance_change",
        "two_finger_tap_max_distance",
        "two_finger_tap_max_duration_ms",
        "palm_rejection_enabled",
        "palm_contact_size",
        "pen_palm_radius",
        "reject_touch_near_pen"
    };

    std::vector<std::string_view> lines;
    std::size_t position = 0;
    while (position < text.size()) {
        const std::size_t newline = text.find('\n', position);
        if (newline == std::string_view::npos) {
            lines.push_back(text.substr(position));
            position = text.size();
        } else {
            lines.push_back(text.substr(position, newline - position));
            position = newline + 1;
        }
    }
    if (lines.size() != keys.size() + 1 ||
        lines.front() != "lumen-touchgest-v1") {
        return std::nullopt;
    }

    GestureConfig config;
    for (std::size_t index = 0; index < keys.size(); ++index) {
        const std::string_view line = lines[index + 1];
        const std::size_t equals = line.find('=');
        if (equals == std::string_view::npos || equals == 0 ||
            line.find('=', equals + 1) != std::string_view::npos ||
            line.substr(0, equals) != keys[index]) {
            return std::nullopt;
        }

        const std::string_view value = line.substr(equals + 1);
        bool ok = false;
        switch (index) {
        case 0:
            ok = parse_double(value, config.tap_max_distance);
            break;
        case 1:
            ok = parse_uint64(value, config.tap_max_duration_ms);
            break;
        case 2:
            ok = parse_double(value, config.drag_start_distance);
            break;
        case 3:
            ok = parse_double(value, config.pinch_min_distance_change);
            break;
        case 4:
            ok = parse_double(value, config.two_finger_tap_max_distance);
            break;
        case 5:
            ok = parse_uint64(value, config.two_finger_tap_max_duration_ms);
            break;
        case 6:
            ok = parse_bool(value, config.palm_rejection_enabled);
            break;
        case 7:
            ok = parse_double(value, config.palm_contact_size);
            break;
        case 8:
            ok = parse_double(value, config.pen_palm_radius);
            break;
        case 9:
            ok = parse_bool(value, config.reject_touch_near_pen);
            break;
        default:
            return std::nullopt;
        }
        if (!ok) {
            return std::nullopt;
        }
    }

    return valid_config(config) ? std::optional<GestureConfig>{config}
                                : std::nullopt;
}

PressureSample PenPressureModel::normalize(
    double raw, double minimum, double maximum) noexcept {
    const double safe_raw = std::isfinite(raw) ? raw : 0.0;
    if (!std::isfinite(minimum) || !std::isfinite(maximum) ||
        maximum <= minimum) {
        return {safe_raw, 0.0};
    }

    const double clamped = std::clamp(safe_raw, minimum, maximum);
    const long double numerator =
        static_cast<long double>(clamped) - static_cast<long double>(minimum);
    const long double denominator =
        static_cast<long double>(maximum) - static_cast<long double>(minimum);
    const double normalized = static_cast<double>(numerator / denominator);
    return {safe_raw, std::clamp(normalized, 0.0, 1.0)};
}

PalmRejectionPolicy::PalmRejectionPolicy(const GestureConfig& config)
    : config_(valid_config(config) ? config : GestureConfig{}) {}

bool PalmRejectionPolicy::rejects(
    const PointerEvent& event, bool pen_active,
    double pen_x, double pen_y) const noexcept {
    if (!config_.palm_rejection_enabled ||
        event.device != PointerDevice::Touch ||
        event.phase != PointerPhase::Down) {
        return false;
    }

    if (!std::isfinite(event.contact_width) ||
        !std::isfinite(event.contact_height) ||
        event.contact_width < 0.0 || event.contact_height < 0.0) {
        return true;
    }

    if (std::max(event.contact_width, event.contact_height) >
        config_.palm_contact_size) {
        return true;
    }

    if (config_.reject_touch_near_pen && pen_active &&
        std::isfinite(pen_x) && std::isfinite(pen_y)) {
        const double separation = distance(event.x, event.y, pen_x, pen_y);
        if (separation <= config_.pen_palm_radius) {
            return true;
        }
    }
    return false;
}

GestureRecognizer::GestureRecognizer(const GestureConfig& config)
    : config_(valid_config(config) ? config : GestureConfig{}),
      palm_policy_(config_) {}

std::vector<GestureEvent> GestureRecognizer::process(const PointerEvent& event) {
    std::vector<GestureEvent> output;

    if (event.device == PointerDevice::Pen) {
        if ((event.phase == PointerPhase::Up ||
             event.phase == PointerPhase::Cancel) &&
            pen_active_ && pen_id_ == event.pointer_id) {
            pen_active_ = false;
        } else if (std::isfinite(event.x) && std::isfinite(event.y)) {
            if (event.phase == PointerPhase::Down) {
                pen_active_ = true;
                pen_id_ = event.pointer_id;
                pen_x_ = event.x;
                pen_y_ = event.y;
            } else if (event.phase == PointerPhase::Move &&
                       pen_active_ && pen_id_ == event.pointer_id) {
                pen_x_ = event.x;
                pen_y_ = event.y;
            }
        }
    }

    if (!std::isfinite(event.x) || !std::isfinite(event.y)) {
        return output;
    }

    const auto emit = [&](GestureType type, std::uint64_t pointer_id,
                          double x, double y, double delta_x = 0.0,
                          double delta_y = 0.0, double scale = 1.0,
                          bool cancelled = false) {
        const double pressure = event.device == PointerDevice::Pen
                                    ? PenPressureModel::normalize(
                                          event.pressure).normalized
                                    : 0.0;
        output.push_back({type, event.timestamp_ms, pointer_id, x, y,
                          delta_x, delta_y, scale, pressure, cancelled});
    };

    const auto pair_contains = [&](std::uint64_t id) {
        return pair_ && (pair_->id1 == id || pair_->id2 == id);
    };

    const auto update_pair = [&](bool changed) {
        if (!pair_ || !changed || !pair_contains(event.pointer_id)) {
            return;
        }

        PairState& pair = *pair_;
        if (event.pointer_id == pair.id1) {
            pair.x1 = event.x;
            pair.y1 = event.y;
        } else {
            pair.x2 = event.x;
            pair.y2 = event.y;
        }

        const double center_x = (pair.x1 + pair.x2) * 0.5;
        const double center_y = (pair.y1 + pair.y2) * 0.5;
        const double delta_x = center_x - pair.previous_center_x;
        const double delta_y = center_y - pair.previous_center_y;
        const double current_distance =
            distance(pair.x1, pair.y1, pair.x2, pair.y2);

        if (distance(pair.start_x1, pair.start_y1, pair.x1, pair.y1) >
                config_.two_finger_tap_max_distance ||
            distance(pair.start_x2, pair.start_y2, pair.x2, pair.y2) >
                config_.two_finger_tap_max_distance) {
            pair.moved = true;
        }

        const std::uint64_t primary_id = std::min(pair.id1, pair.id2);
        emit(GestureType::TwoFingerUpdate, primary_id,
             center_x, center_y, delta_x, delta_y);

        const double distance_change =
            std::abs(current_distance - pair.initial_distance);
        if (!pair.pinch_started &&
            distance_change >= config_.pinch_min_distance_change) {
            pair.pinch_started = true;
            emit(GestureType::PinchStart, primary_id, center_x, center_y);
        }
        if (pair.pinch_started) {
            const double scale = pair.initial_distance > 1.0e-12
                                     ? current_distance / pair.initial_distance
                                     : current_distance;
            emit(GestureType::PinchUpdate, primary_id, center_x, center_y,
                 0.0, 0.0, scale);
        }

        pair.previous_center_x = center_x;
        pair.previous_center_y = center_y;
    };

    const auto found = pointers_.find(event.pointer_id);
    const bool known_pointer = found != pointers_.end();

    if (event.device == PointerDevice::Touch &&
        event.phase == PointerPhase::Down && !known_pointer &&
        palm_policy_.rejects(event, pen_active_, pen_x_, pen_y_)) {
        return output;
    }

    if (event.phase == PointerPhase::Down) {
        if (known_pointer ||
            (event.device == PointerDevice::Touch && pair_)) {
            return output;
        }

        PointerState state;
        state.device = event.device;
        state.start_x = event.x;
        state.start_y = event.y;
        state.x = event.x;
        state.y = event.y;
        state.down_time_ms = event.timestamp_ms;
        const auto inserted = pointers_.emplace(event.pointer_id, state);
        if (!inserted.second) {
            return output;
        }

        if (event.device == PointerDevice::Touch) {
            auto first = pointers_.end();
            for (auto it = pointers_.begin(); it != pointers_.end(); ++it) {
                if (it->first != event.pointer_id &&
                    it->second.device == PointerDevice::Touch &&
                    !it->second.suppressed) {
                    first = it;
                    break;
                }
            }

            if (first != pointers_.end()) {
                PointerState& first_state = first->second;
                const std::uint64_t first_id = first->first;
                const bool had_drag = first_state.dragging;
                if (had_drag) {
                    emit(GestureType::DragEnd, first_id,
                         first_state.x, first_state.y, 0.0, 0.0, 1.0, true);
                    first_state.dragging = false;
                }
                first_state.suppressed = true;
                pointers_.at(event.pointer_id).suppressed = true;

                PairState pair;
                pair.id1 = std::min(first_id, event.pointer_id);
                pair.id2 = std::max(first_id, event.pointer_id);
                const PointerState& low =
                    pointers_.at(pair.id1);
                const PointerState& high =
                    pointers_.at(pair.id2);
                pair.start_x1 = pair.x1 = low.x;
                pair.start_y1 = pair.y1 = low.y;
                pair.start_x2 = pair.x2 = high.x;
                pair.start_y2 = pair.y2 = high.y;
                pair.previous_center_x = (pair.x1 + pair.x2) * 0.5;
                pair.previous_center_y = (pair.y1 + pair.y2) * 0.5;
                pair.initial_distance =
                    distance(pair.x1, pair.y1, pair.x2, pair.y2);
                pair.start_time_ms = event.timestamp_ms;
                pair.moved =
                    had_drag ||
                    distance(first_state.start_x, first_state.start_y,
                             first_state.x, first_state.y) >
                        config_.two_finger_tap_max_distance;
                pair_ = pair;

                emit(GestureType::TwoFingerStart, pair.id1,
                     pair.previous_center_x, pair.previous_center_y);
            }
        }
        return output;
    }

    if (!known_pointer) {
        return output;
    }

    PointerState& state = found->second;
    if (state.device != event.device) {
        return output;
    }

    if (pair_contains(event.pointer_id) &&
        event.device == PointerDevice::Touch) {
        const bool changed = state.x != event.x || state.y != event.y;
        state.x = event.x;
        state.y = event.y;
        update_pair(changed);

        if (event.phase == PointerPhase::Move) {
            return output;
        }

        if (event.phase == PointerPhase::Up ||
            event.phase == PointerPhase::Cancel) {
            PairState& pair = *pair_;
            pair.cancelled = pair.cancelled ||
                             event.phase == PointerPhase::Cancel;
            ++pair.up_count;
            pointers_.erase(event.pointer_id);

            if (pair.up_count == 1) {
                const std::uint64_t other_id =
                    pair.id1 == event.pointer_id ? pair.id2 : pair.id1;
                const auto other = pointers_.find(other_id);
                if (other != pointers_.end()) {
                    other->second.suppressed = true;
                }
                if (pair.pinch_started) {
                    emit(GestureType::PinchEnd, std::min(pair.id1, pair.id2),
                         (pair.x1 + pair.x2) * 0.5,
                         (pair.y1 + pair.y2) * 0.5,
                         0.0, 0.0, 1.0, pair.cancelled);
                }
                emit(GestureType::TwoFingerEnd,
                     std::min(pair.id1, pair.id2),
                     (pair.x1 + pair.x2) * 0.5,
                     (pair.y1 + pair.y2) * 0.5,
                     0.0, 0.0, 1.0, pair.cancelled);
            } else {
                if (!pair.cancelled && !pair.moved &&
                    elapsed(event.timestamp_ms, pair.start_time_ms) <=
                        config_.two_finger_tap_max_duration_ms) {
                    emit(GestureType::TwoFingerTap,
                         std::min(pair.id1, pair.id2),
                         (pair.x1 + pair.x2) * 0.5,
                         (pair.y1 + pair.y2) * 0.5);
                }
                pair_.reset();
            }
        }
        return output;
    }

    if (event.phase == PointerPhase::Move ||
        event.phase == PointerPhase::Up) {
        const double previous_x = state.x;
        const double previous_y = state.y;
        state.x = event.x;
        state.y = event.y;
        const bool changed = previous_x != state.x || previous_y != state.y;
        const double travelled =
            distance(state.start_x, state.start_y, state.x, state.y);

        if (!state.suppressed && !state.dragging &&
            travelled >= config_.drag_start_distance) {
            state.dragging = true;
            emit(GestureType::DragStart, event.pointer_id,
                 state.x, state.y);
        }
        if (!state.suppressed && state.dragging && changed) {
            emit(GestureType::DragUpdate, event.pointer_id,
                 state.x, state.y,
                 state.x - previous_x, state.y - previous_y);
        }

        if (event.phase == PointerPhase::Move) {
            return output;
        }

        if (!state.suppressed) {
            if (state.dragging) {
                emit(GestureType::DragEnd, event.pointer_id,
                     state.x, state.y);
            } else if (elapsed(event.timestamp_ms, state.down_time_ms) <=
                           config_.tap_max_duration_ms &&
                       travelled <= config_.tap_max_distance) {
                emit(GestureType::Tap, event.pointer_id,
                     state.x, state.y);
            }
        }
        pointers_.erase(event.pointer_id);
        return output;
    }

    if (event.phase == PointerPhase::Cancel) {
        if (!state.suppressed && state.dragging) {
            emit(GestureType::DragEnd, event.pointer_id,
                 state.x, state.y, 0.0, 0.0, 1.0, true);
        }
        pointers_.erase(event.pointer_id);
    }
    return output;
}

void GestureRecognizer::reset() noexcept {
    pointers_.clear();
    pair_.reset();
    pen_active_ = false;
    pen_id_ = 0;
    pen_x_ = 0.0;
    pen_y_ = 0.0;
}

}  // namespace lumen::touchgest
